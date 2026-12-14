/**************************************************************************/
/*  ai_controller_voice_channel.cpp                                       */
/**************************************************************************/
/*                         This file is part of:                          */
/*                             BLAZIUM ENGINE                             */
/*                          https://blazium.app                           */
/**************************************************************************/

#include "ai_controller_voice_channel.h"

#include "core/config/project_settings.h"
#include "core/io/json.h"
#include "core/math/math_funcs.h"
#include "core/object/class_db.h"

void AIControllerVoiceChannel::_bind_methods() {
	BIND_ENUM_CONSTANT(PCM_INT16);
	BIND_ENUM_CONSTANT(PCM_FLOAT32);

	ClassDB::bind_static_method("AIControllerVoiceChannel", D_METHOD("resample_to_mono", "samples", "src_rate", "src_channels", "dst_rate"), &AIControllerVoiceChannel::resample_to_mono, DEFVAL(48000));
	ClassDB::bind_static_method("AIControllerVoiceChannel", D_METHOD("float_pcm_to_int16_le", "samples"), &AIControllerVoiceChannel::float_pcm_to_int16_le);
	ClassDB::bind_static_method("AIControllerVoiceChannel", D_METHOD("int16_le_to_float_pcm", "bytes"), &AIControllerVoiceChannel::int16_le_to_float_pcm);

	ClassDB::bind_method(D_METHOD("set_target_sample_rate", "rate"), &AIControllerVoiceChannel::set_target_sample_rate);
	ClassDB::bind_method(D_METHOD("get_target_sample_rate"), &AIControllerVoiceChannel::get_target_sample_rate);
	ClassDB::bind_method(D_METHOD("set_pcm_format", "format"), &AIControllerVoiceChannel::set_pcm_format);
	ClassDB::bind_method(D_METHOD("get_pcm_format"), &AIControllerVoiceChannel::get_pcm_format);
	ClassDB::bind_method(D_METHOD("set_max_buffer_seconds", "seconds"), &AIControllerVoiceChannel::set_max_buffer_seconds);
	ClassDB::bind_method(D_METHOD("get_max_buffer_seconds"), &AIControllerVoiceChannel::get_max_buffer_seconds);

	ClassDB::bind_method(D_METHOD("connect_to_voice_server", "url"), &AIControllerVoiceChannel::connect_to_voice_server);
	ClassDB::bind_method(D_METHOD("start_voice_server", "port", "bind_host"), &AIControllerVoiceChannel::start_voice_server, DEFVAL(8001), DEFVAL(String("127.0.0.1")));
	ClassDB::bind_method(D_METHOD("close_voice"), &AIControllerVoiceChannel::close_voice);
	ClassDB::bind_method(D_METHOD("is_voice_ready"), &AIControllerVoiceChannel::is_voice_ready);
	ClassDB::bind_method(D_METHOD("is_agent_speaking"), &AIControllerVoiceChannel::is_agent_speaking);

	ClassDB::bind_method(D_METHOD("pair_direct_channel", "other"), &AIControllerVoiceChannel::pair_direct_channel);
	ClassDB::bind_method(D_METHOD("unpair_direct_channel"), &AIControllerVoiceChannel::unpair_direct_channel);

	ClassDB::bind_method(D_METHOD("register_speaker", "speaker_id", "display_name"), &AIControllerVoiceChannel::register_speaker, DEFVAL(String()));
	ClassDB::bind_method(D_METHOD("unregister_speaker", "speaker_id"), &AIControllerVoiceChannel::unregister_speaker);
	ClassDB::bind_method(D_METHOD("get_registered_speakers"), &AIControllerVoiceChannel::get_registered_speakers);

	ClassDB::bind_method(D_METHOD("send_speaker_audio", "samples", "sample_rate", "channels", "speaker_id"), &AIControllerVoiceChannel::send_speaker_audio, DEFVAL(1), DEFVAL(String()));
	ClassDB::bind_method(D_METHOD("send_agent_audio", "samples", "sample_rate", "channels"), &AIControllerVoiceChannel::send_agent_audio, DEFVAL(1));
	ClassDB::bind_method(D_METHOD("notify_speaking_started"), &AIControllerVoiceChannel::notify_speaking_started);
	ClassDB::bind_method(D_METHOD("notify_speaking_ended"), &AIControllerVoiceChannel::notify_speaking_ended);
	ClassDB::bind_method(D_METHOD("cancel_speech"), &AIControllerVoiceChannel::cancel_speech);

	ClassDB::bind_method(D_METHOD("drain_received_audio", "max_frames"), &AIControllerVoiceChannel::drain_received_audio, DEFVAL(-1));
	ClassDB::bind_method(D_METHOD("get_buffered_sample_count"), &AIControllerVoiceChannel::get_buffered_sample_count);
	ClassDB::bind_method(D_METHOD("push_audio_to_playback", "generator_playback", "max_frames"), &AIControllerVoiceChannel::push_audio_to_playback, DEFVAL(2048));

	ADD_PROPERTY(PropertyInfo(Variant::INT, "target_sample_rate"), "set_target_sample_rate", "get_target_sample_rate");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "pcm_format", PROPERTY_HINT_ENUM, "Int16,Float32"), "set_pcm_format", "get_pcm_format");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "max_buffer_seconds"), "set_max_buffer_seconds", "get_max_buffer_seconds");

	ADD_SIGNAL(MethodInfo("voice_ready"));
	ADD_SIGNAL(MethodInfo("voice_unavailable", PropertyInfo(Variant::STRING, "reason")));
	ADD_SIGNAL(MethodInfo("speaking_started"));
	ADD_SIGNAL(MethodInfo("speaking_ended"));
	ADD_SIGNAL(MethodInfo("speech_cancelled"));
	ADD_SIGNAL(MethodInfo("audio_received", PropertyInfo(Variant::PACKED_FLOAT32_ARRAY, "pcm")));
	ADD_SIGNAL(MethodInfo("speaker_registered", PropertyInfo(Variant::STRING, "speaker_id"), PropertyInfo(Variant::STRING, "display_name")));
	ADD_SIGNAL(MethodInfo("speaker_unregistered", PropertyInfo(Variant::STRING, "speaker_id")));
}

PackedFloat32Array AIControllerVoiceChannel::resample_to_mono(const PackedFloat32Array &p_samples, int p_src_rate, int p_src_channels, int p_dst_rate) {
	PackedFloat32Array out;
	if (p_samples.is_empty() || p_src_rate <= 0 || p_dst_rate <= 0 || p_src_channels <= 0) {
		return out;
	}

	int src_frames = p_samples.size() / p_src_channels;
	if (src_frames <= 0) {
		return out;
	}

	// Step 1: downmix to mono.
	Vector<float> mono;
	mono.resize(src_frames);
	float *mono_w = mono.ptrw();
	const float *src_r = p_samples.ptr();
	if (p_src_channels == 1) {
		memcpy(mono_w, src_r, sizeof(float) * src_frames);
	} else {
		float inv_ch = 1.0f / static_cast<float>(p_src_channels);
		for (int i = 0; i < src_frames; i++) {
			float sum = 0.0f;
			for (int c = 0; c < p_src_channels; c++) {
				sum += src_r[i * p_src_channels + c];
			}
			mono_w[i] = sum * inv_ch;
		}
	}

	// Step 2: linear interpolation to target rate.
	if (p_src_rate == p_dst_rate) {
		out.resize(src_frames);
		memcpy(out.ptrw(), mono.ptr(), sizeof(float) * src_frames);
		return out;
	}

	double ratio = static_cast<double>(p_dst_rate) / static_cast<double>(p_src_rate);
	int dst_frames = MAX(1, static_cast<int>(Math::round(static_cast<double>(src_frames) * ratio)));
	out.resize(dst_frames);
	float *dst_w = out.ptrw();
	const float *mono_r = mono.ptr();

	for (int i = 0; i < dst_frames; i++) {
		double src_pos = static_cast<double>(i) / ratio;
		int idx0 = static_cast<int>(Math::floor(src_pos));
		int idx1 = MIN(idx0 + 1, src_frames - 1);
		float frac = static_cast<float>(src_pos - static_cast<double>(idx0));
		idx0 = CLAMP(idx0, 0, src_frames - 1);
		dst_w[i] = mono_r[idx0] * (1.0f - frac) + mono_r[idx1] * frac;
	}
	return out;
}

PackedByteArray AIControllerVoiceChannel::float_pcm_to_int16_le(const PackedFloat32Array &p_samples) {
	PackedByteArray out;
	int n = p_samples.size();
	if (n <= 0) {
		return out;
	}
	out.resize(n * 2);
	uint8_t *w = out.ptrw();
	const float *r = p_samples.ptr();
	for (int i = 0; i < n; i++) {
		float clamped = CLAMP(r[i], -1.0f, 1.0f);
		int16_t s = static_cast<int16_t>(Math::round(clamped * 32767.0f));
		w[i * 2] = static_cast<uint8_t>(s & 0xFF);
		w[i * 2 + 1] = static_cast<uint8_t>((s >> 8) & 0xFF);
	}
	return out;
}

PackedFloat32Array AIControllerVoiceChannel::int16_le_to_float_pcm(const PackedByteArray &p_bytes) {
	PackedFloat32Array out;
	int n = p_bytes.size() / 2;
	if (n <= 0) {
		return out;
	}
	out.resize(n);
	float *w = out.ptrw();
	const uint8_t *r = p_bytes.ptr();
	for (int i = 0; i < n; i++) {
		int16_t s = static_cast<int16_t>(static_cast<uint16_t>(r[i * 2]) | (static_cast<uint16_t>(r[i * 2 + 1]) << 8));
		w[i] = static_cast<float>(s) / 32768.0f;
	}
	return out;
}

void AIControllerVoiceChannel::_notification(int p_what) {
	switch (p_what) {
		case NOTIFICATION_READY: {
			set_process(true);
		} break;
		case NOTIFICATION_PROCESS: {
			_poll_transport();
		} break;
		case NOTIFICATION_PREDELETE: {
			close_voice();
		} break;
	}
}

void AIControllerVoiceChannel::_push_ring_buffer(const PackedFloat32Array &p_samples) {
	if (p_samples.is_empty()) {
		return;
	}
	int cap = MAX(1, target_sample_rate * max_buffer_seconds);
	int incoming = p_samples.size();
	if (incoming >= cap) {
		inbound_ring_buffer.resize(cap);
		memcpy(inbound_ring_buffer.ptrw(), p_samples.ptr() + (incoming - cap), sizeof(float) * cap);
		return;
	}

	int cur = inbound_ring_buffer.size();
	int overflow = (cur + incoming) - cap;
	if (overflow > 0) {
		int keep = cur - overflow;
		if (keep > 0) {
			memmove(inbound_ring_buffer.ptrw(), inbound_ring_buffer.ptr() + overflow, sizeof(float) * keep);
			inbound_ring_buffer.resize(keep);
		} else {
			inbound_ring_buffer.clear();
		}
	}

	int start = inbound_ring_buffer.size();
	inbound_ring_buffer.resize(start + incoming);
	memcpy(inbound_ring_buffer.ptrw() + start, p_samples.ptr(), sizeof(float) * incoming);
}

void AIControllerVoiceChannel::_send_control_json(const Dictionary &p_msg) {
	if (!direct_peer_id.is_null()) {
		AIControllerVoiceChannel *other = Object::cast_to<AIControllerVoiceChannel>(ObjectDB::get_instance(direct_peer_id));
		if (other) {
			other->_receive_direct_control(p_msg);
		}
		return;
	}
#ifdef MODULE_WEBSOCKET_ENABLED
	if (ws_peer.is_valid() && ws_peer->get_ready_state() == WebSocketPeer::STATE_OPEN) {
		String s = JSON::stringify(p_msg);
		CharString utf8 = s.utf8();
		ws_peer->send(reinterpret_cast<const uint8_t *>(utf8.get_data()), utf8.length(), WebSocketPeer::WRITE_MODE_TEXT);
	}
#endif
}

void AIControllerVoiceChannel::_send_pcm_binary(const PackedFloat32Array &p_mono_48k) {
	if (p_mono_48k.is_empty()) {
		return;
	}
	if (!direct_peer_id.is_null()) {
		AIControllerVoiceChannel *other = Object::cast_to<AIControllerVoiceChannel>(ObjectDB::get_instance(direct_peer_id));
		if (other) {
			other->_receive_direct_pcm(p_mono_48k);
		}
		return;
	}
#ifdef MODULE_WEBSOCKET_ENABLED
	if (ws_peer.is_valid() && ws_peer->get_ready_state() == WebSocketPeer::STATE_OPEN) {
		if (pcm_format == PCM_INT16) {
			PackedByteArray bytes = float_pcm_to_int16_le(p_mono_48k);
			ws_peer->send(bytes.ptr(), bytes.size(), WebSocketPeer::WRITE_MODE_BINARY);
		} else {
			ws_peer->send(reinterpret_cast<const uint8_t *>(p_mono_48k.ptr()), p_mono_48k.size() * static_cast<int>(sizeof(float)), WebSocketPeer::WRITE_MODE_BINARY);
		}
	}
#endif
}

void AIControllerVoiceChannel::_handle_control_json(const Dictionary &p_msg) {
	String type = p_msg.get("type", "");
	if (type == "speaking_started") {
		agent_speaking = true;
		emit_signal("speaking_started");
	} else if (type == "speaking_ended") {
		agent_speaking = false;
		emit_signal("speaking_ended");
	} else if (type == "cancel_speech") {
		agent_speaking = false;
		inbound_ring_buffer.clear();
		emit_signal("speech_cancelled");
	} else if (type == "register_speaker") {
		String sid = p_msg.get("speaker_id", "");
		String name = p_msg.get("display_name", "");
		if (!sid.is_empty()) {
			registered_speakers[sid] = name;
			emit_signal("speaker_registered", sid, name);
		}
	} else if (type == "unregister_speaker") {
		String sid = p_msg.get("speaker_id", "");
		if (!sid.is_empty()) {
			registered_speakers.erase(sid);
			emit_signal("speaker_unregistered", sid);
		}
	}
}

void AIControllerVoiceChannel::_handle_pcm_bytes(const uint8_t *p_data, int p_len) {
	if (!p_data || p_len <= 0) {
		return;
	}
	PackedFloat32Array pcm;
	if (pcm_format == PCM_INT16) {
		PackedByteArray bytes;
		bytes.resize(p_len);
		memcpy(bytes.ptrw(), p_data, p_len);
		pcm = int16_le_to_float_pcm(bytes);
	} else {
		int n = p_len / static_cast<int>(sizeof(float));
		pcm.resize(n);
		memcpy(pcm.ptrw(), p_data, n * sizeof(float));
	}
	_push_ring_buffer(pcm);
	emit_signal("audio_received", pcm);
}

void AIControllerVoiceChannel::_poll_transport() {
#if !defined(WEB_ENABLED) && defined(MODULE_WEBSOCKET_ENABLED)
	if (is_server_role && tcp_server.is_valid() && tcp_server->is_connection_available()) {
		Ref<StreamPeerTCP> tcp = tcp_server->take_connection();
		if (tcp.is_valid()) {
			Ref<WebSocketPeer> peer = Ref<WebSocketPeer>(WebSocketPeer::create());
			if (peer.is_valid() && peer->accept_stream(tcp) == OK) {
				ws_peer = peer;
			}
		}
	}
#endif
#ifdef MODULE_WEBSOCKET_ENABLED
	if (ws_peer.is_valid()) {
		ws_peer->poll();
		WebSocketPeer::State st = ws_peer->get_ready_state();
		if (st == WebSocketPeer::STATE_OPEN) {
			if (!voice_available) {
				voice_available = true;
				emit_signal("voice_ready");
			}
			while (ws_peer->get_available_packet_count() > 0) {
				const uint8_t *pkt = nullptr;
				int len = 0;
				Error err = ws_peer->get_packet(&pkt, len);
				if (err != OK || !pkt || len <= 0) {
					continue;
				}
				if (ws_peer->was_string_packet()) {
					String text = String::utf8(reinterpret_cast<const char *>(pkt), len);
					Ref<JSON> json;
					json.instantiate();
					if (json->parse(text) == OK && json->get_data().get_type() == Variant::DICTIONARY) {
						_handle_control_json(json->get_data());
					}
				} else {
					_handle_pcm_bytes(pkt, len);
				}
			}
		} else if (st == WebSocketPeer::STATE_CLOSED) {
			String reason = ws_peer->get_close_reason();
			ws_peer.unref();
			if (voice_available) {
				voice_available = false;
				emit_signal("voice_unavailable", reason.is_empty() ? String("Voice socket closed.") : reason);
			}
		}
	}
#endif
}

Error AIControllerVoiceChannel::connect_to_voice_server(const String &p_url) {
	close_voice();
	is_server_role = false;
	voice_ws_url = p_url;

#ifdef MODULE_WEBSOCKET_ENABLED
	ws_peer = Ref<WebSocketPeer>(WebSocketPeer::create());
	if (ws_peer.is_null()) {
		emit_signal("voice_unavailable", "WebSocketPeer unavailable.");
		return ERR_UNAVAILABLE;
	}
	Error err = ws_peer->connect_to_url(p_url);
	if (err != OK) {
		ws_peer.unref();
		emit_signal("voice_unavailable", vformat("Voice connect failed (%d).", err));
		return err;
	}
	return OK;
#else
	emit_signal("voice_unavailable", "WebSocket module disabled.");
	return ERR_UNAVAILABLE;
#endif
}

Error AIControllerVoiceChannel::start_voice_server(int p_port, const String &p_bind_host) {
#if defined(WEB_ENABLED) || !defined(MODULE_WEBSOCKET_ENABLED)
	(void)p_port;
	(void)p_bind_host;
	emit_signal("voice_unavailable", "Voice TCP server unavailable on this platform.");
	return ERR_UNAVAILABLE;
#else
	close_voice();
	is_server_role = true;
	listen_port = CLAMP(p_port, 1, 65535);
	bind_host = p_bind_host.is_empty() ? String("127.0.0.1") : p_bind_host;

	tcp_server.instantiate();
	Error err = tcp_server->listen(static_cast<uint16_t>(listen_port), IPAddress(bind_host));
	if (err != OK) {
		tcp_server.unref();
		emit_signal("voice_unavailable", vformat("Voice server listen failed (%d).", err));
		return err;
	}
	return OK;
#endif
}

void AIControllerVoiceChannel::close_voice() {
	unpair_direct_channel();
	if (tcp_server.is_valid()) {
		tcp_server->stop();
		tcp_server.unref();
	}
#ifdef MODULE_WEBSOCKET_ENABLED
	if (ws_peer.is_valid()) {
		ws_peer->close(1000, "closed");
		ws_peer.unref();
	}
#endif
	voice_available = false;
	agent_speaking = false;
}

void AIControllerVoiceChannel::pair_direct_channel(AIControllerVoiceChannel *p_other) {
	ERR_FAIL_NULL(p_other);
	ERR_FAIL_COND(p_other == this);
	direct_peer_id = p_other->get_instance_id();
	p_other->direct_peer_id = get_instance_id();
	voice_available = true;
	p_other->voice_available = true;
	emit_signal("voice_ready");
	p_other->emit_signal("voice_ready");
}

void AIControllerVoiceChannel::unpair_direct_channel() {
	if (!direct_peer_id.is_null()) {
		AIControllerVoiceChannel *other = Object::cast_to<AIControllerVoiceChannel>(ObjectDB::get_instance(direct_peer_id));
		direct_peer_id = ObjectID();
		if (other && other->direct_peer_id == get_instance_id()) {
			other->direct_peer_id = ObjectID();
			other->voice_available = false;
		}
		voice_available = false;
	}
}

void AIControllerVoiceChannel::_receive_direct_control(const Dictionary &p_msg) {
	_handle_control_json(p_msg);
}

void AIControllerVoiceChannel::_receive_direct_pcm(const PackedFloat32Array &p_mono_48k) {
	_push_ring_buffer(p_mono_48k);
	emit_signal("audio_received", p_mono_48k);
}

void AIControllerVoiceChannel::register_speaker(const String &p_speaker_id, const String &p_display_name) {
	ERR_FAIL_COND(p_speaker_id.is_empty());
	registered_speakers[p_speaker_id] = p_display_name;
	Dictionary msg;
	msg["type"] = "register_speaker";
	msg["speaker_id"] = p_speaker_id;
	msg["display_name"] = p_display_name;
	_send_control_json(msg);
}

void AIControllerVoiceChannel::unregister_speaker(const String &p_speaker_id) {
	registered_speakers.erase(p_speaker_id);
	Dictionary msg;
	msg["type"] = "unregister_speaker";
	msg["speaker_id"] = p_speaker_id;
	_send_control_json(msg);
}

Dictionary AIControllerVoiceChannel::get_registered_speakers() const {
	Dictionary out;
	for (const KeyValue<String, String> &E : registered_speakers) {
		out[E.key] = E.value;
	}
	return out;
}

void AIControllerVoiceChannel::send_speaker_audio(const PackedFloat32Array &p_samples, int p_sample_rate, int p_channels, const String &p_speaker_id) {
	(void)p_speaker_id;
	PackedFloat32Array mono = resample_to_mono(p_samples, p_sample_rate, p_channels, target_sample_rate);
	_send_pcm_binary(mono);
}

void AIControllerVoiceChannel::send_agent_audio(const PackedFloat32Array &p_samples, int p_sample_rate, int p_channels) {
	PackedFloat32Array mono = resample_to_mono(p_samples, p_sample_rate, p_channels, target_sample_rate);
	_send_pcm_binary(mono);
}

void AIControllerVoiceChannel::notify_speaking_started() {
	agent_speaking = true;
	Dictionary msg;
	msg["type"] = "speaking_started";
	_send_control_json(msg);
}

void AIControllerVoiceChannel::notify_speaking_ended() {
	agent_speaking = false;
	Dictionary msg;
	msg["type"] = "speaking_ended";
	_send_control_json(msg);
}

void AIControllerVoiceChannel::cancel_speech() {
	agent_speaking = false;
	inbound_ring_buffer.clear();
	Dictionary msg;
	msg["type"] = "cancel_speech";
	_send_control_json(msg);
}

PackedFloat32Array AIControllerVoiceChannel::drain_received_audio(int p_max_frames) {
	PackedFloat32Array out;
	int avail = inbound_ring_buffer.size();
	if (avail <= 0) {
		return out;
	}
	int take = (p_max_frames < 0 || p_max_frames >= avail) ? avail : p_max_frames;
	out.resize(take);
	memcpy(out.ptrw(), inbound_ring_buffer.ptr(), sizeof(float) * take);

	int rem = avail - take;
	if (rem > 0) {
		memmove(inbound_ring_buffer.ptrw(), inbound_ring_buffer.ptr() + take, sizeof(float) * rem);
		inbound_ring_buffer.resize(rem);
	} else {
		inbound_ring_buffer.clear();
	}
	return out;
}

int AIControllerVoiceChannel::push_audio_to_playback(Object *p_generator_playback, int p_max_frames) {
	if (!p_generator_playback || !p_generator_playback->has_method("get_frames_available") || !p_generator_playback->has_method("push_buffer")) {
		return 0;
	}
	int avail = int(p_generator_playback->call("get_frames_available"));
	int to_push = MIN(MIN(avail, p_max_frames), inbound_ring_buffer.size());
	if (to_push <= 0) {
		return 0;
	}
	PackedFloat32Array mono = drain_received_audio(to_push);
	PackedVector2Array stereo;
	stereo.resize(mono.size());
	Vector2 *w = stereo.ptrw();
	const float *r = mono.ptr();
	for (int i = 0; i < mono.size(); i++) {
		w[i] = Vector2(r[i], r[i]);
	}
	p_generator_playback->call("push_buffer", stereo);
	return mono.size();
}

AIControllerVoiceChannel::AIControllerVoiceChannel() {
	set_process_mode(PROCESS_MODE_ALWAYS);
	if (ProjectSettings::get_singleton() && ProjectSettings::get_singleton()->has_setting("ai_controller/voice/sample_rate")) {
		target_sample_rate = CLAMP(int(GLOBAL_GET("ai_controller/voice/sample_rate")), 8000, 192000);
	}
}

AIControllerVoiceChannel::~AIControllerVoiceChannel() {
	close_voice();
}
