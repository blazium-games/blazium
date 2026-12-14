/**************************************************************************/
/*  ai_controller_voice_bridge.cpp                                        */
/**************************************************************************/
/*                         This file is part of:                          */
/*                             BLAZIUM ENGINE                             */
/*                          https://blazium.app                           */
/**************************************************************************/

#include "ai_controller_voice_bridge.h"

#include "ai_controller_server.h"
#include "ai_controller_voice_channel.h"

#include "core/object/callable_mp.h"
#include "core/object/class_db.h"

void AIControllerVoiceBridge::_bind_methods() {
	ClassDB::bind_method(D_METHOD("attach_voice_channel", "channel"), &AIControllerVoiceBridge::attach_voice_channel);
	ClassDB::bind_method(D_METHOD("attach_server", "server", "peer_id"), &AIControllerVoiceBridge::attach_server, DEFVAL(0));
	ClassDB::bind_method(D_METHOD("attach_tts", "tts"), &AIControllerVoiceBridge::attach_tts);
	ClassDB::bind_method(D_METHOD("attach_asr", "asr"), &AIControllerVoiceBridge::attach_asr);
	ClassDB::bind_method(D_METHOD("attach_vad", "vad"), &AIControllerVoiceBridge::attach_vad);

	ClassDB::bind_method(D_METHOD("set_target_peer_id", "peer_id"), &AIControllerVoiceBridge::set_target_peer_id);
	ClassDB::bind_method(D_METHOD("get_target_peer_id"), &AIControllerVoiceBridge::get_target_peer_id);
	ClassDB::bind_method(D_METHOD("set_barge_in_enabled", "enabled"), &AIControllerVoiceBridge::set_barge_in_enabled);
	ClassDB::bind_method(D_METHOD("is_barge_in_enabled"), &AIControllerVoiceBridge::is_barge_in_enabled);
	ClassDB::bind_method(D_METHOD("set_auto_transcribe_incoming", "enabled"), &AIControllerVoiceBridge::set_auto_transcribe_incoming);
	ClassDB::bind_method(D_METHOD("get_auto_transcribe_incoming"), &AIControllerVoiceBridge::get_auto_transcribe_incoming);

	ClassDB::bind_method(D_METHOD("speak_text", "text"), &AIControllerVoiceBridge::speak_text);
	ClassDB::bind_method(D_METHOD("cancel_speaking"), &AIControllerVoiceBridge::cancel_speaking);

	ADD_PROPERTY(PropertyInfo(Variant::INT, "target_peer_id"), "set_target_peer_id", "get_target_peer_id");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "barge_in_enabled"), "set_barge_in_enabled", "is_barge_in_enabled");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "auto_transcribe_incoming"), "set_auto_transcribe_incoming", "get_auto_transcribe_incoming");

	ADD_SIGNAL(MethodInfo("transcript_received", PropertyInfo(Variant::STRING, "text")));
	ADD_SIGNAL(MethodInfo("barge_in_triggered"));
}

void AIControllerVoiceBridge::_notification(int p_what) {
	if (p_what == NOTIFICATION_PREDELETE) {
		_disconnect_channel();
		_disconnect_tts();
		_disconnect_asr();
	}
}

void AIControllerVoiceBridge::_disconnect_channel() {
	if (voice_channel_id.is_null()) {
		return;
	}
	Object *ch = ObjectDB::get_instance(voice_channel_id);
	if (ch) {
		Callable cb = callable_mp(this, &AIControllerVoiceBridge::_on_channel_audio_received);
		if (ch->is_connected("audio_received", cb)) {
			ch->disconnect("audio_received", cb);
		}
	}
	voice_channel_id = ObjectID();
}

void AIControllerVoiceBridge::_disconnect_tts() {
	if (tts_id.is_null()) {
		return;
	}
	Object *tts = ObjectDB::get_instance(tts_id);
	if (tts) {
		Callable c1 = callable_mp(this, &AIControllerVoiceBridge::_on_tts_chunk_ready);
		Callable c2 = callable_mp(this, &AIControllerVoiceBridge::_on_tts_completed);
		if (tts->is_connected("chunk_generated", c1)) {
			tts->disconnect("chunk_generated", c1);
		}
		if (tts->is_connected("speech_generated", c2)) {
			tts->disconnect("speech_generated", c2);
		}
	}
	tts_id = ObjectID();
}

void AIControllerVoiceBridge::_disconnect_asr() {
	if (asr_id.is_null()) {
		return;
	}
	Object *asr = ObjectDB::get_instance(asr_id);
	if (asr) {
		Callable cb = callable_mp(this, &AIControllerVoiceBridge::_on_asr_completed);
		if (asr->is_connected("transcription_completed", cb)) {
			asr->disconnect("transcription_completed", cb);
		}
	}
	asr_id = ObjectID();
}

void AIControllerVoiceBridge::attach_voice_channel(Object *p_channel) {
	_disconnect_channel();
	if (!p_channel) {
		return;
	}
	voice_channel_id = p_channel->get_instance_id();
	if (p_channel->has_signal("audio_received")) {
		p_channel->connect("audio_received", callable_mp(this, &AIControllerVoiceBridge::_on_channel_audio_received));
	}
}

void AIControllerVoiceBridge::attach_server(Object *p_server, int64_t p_peer_id) {
	server_id = p_server ? p_server->get_instance_id() : ObjectID();
	if (p_peer_id != 0) {
		target_peer_id = p_peer_id;
	}
}

void AIControllerVoiceBridge::attach_tts(Object *p_tts) {
	_disconnect_tts();
	if (!p_tts) {
		return;
	}
	tts_id = p_tts->get_instance_id();
	if (p_tts->has_signal("chunk_generated")) {
		p_tts->connect("chunk_generated", callable_mp(this, &AIControllerVoiceBridge::_on_tts_chunk_ready));
	}
	if (p_tts->has_signal("speech_generated")) {
		p_tts->connect("speech_generated", callable_mp(this, &AIControllerVoiceBridge::_on_tts_completed));
	}
}

void AIControllerVoiceBridge::attach_asr(Object *p_asr) {
	_disconnect_asr();
	if (!p_asr) {
		return;
	}
	asr_id = p_asr->get_instance_id();
	if (p_asr->has_signal("transcription_completed")) {
		p_asr->connect("transcription_completed", callable_mp(this, &AIControllerVoiceBridge::_on_asr_completed));
	}
}

void AIControllerVoiceBridge::attach_vad(Object *p_vad) {
	vad_id = p_vad ? p_vad->get_instance_id() : ObjectID();
}

int64_t AIControllerVoiceBridge::speak_text(const String &p_text) {
	if (p_text.strip_edges().is_empty() || tts_id.is_null()) {
		return -1;
	}
	Object *tts = ObjectDB::get_instance(tts_id);
	if (!tts) {
		return -1;
	}
	AIControllerVoiceChannel *ch = voice_channel_id.is_null() ? nullptr : Object::cast_to<AIControllerVoiceChannel>(ObjectDB::get_instance(voice_channel_id));
	if (ch) {
		ch->notify_speaking_started();
	}
	if (tts->has_method("speak_streaming")) {
		return int64_t(tts->call("speak_streaming", p_text));
	}
	if (tts->has_method("speak_async")) {
		return int64_t(tts->call("speak_async", p_text));
	}
	return -1;
}

void AIControllerVoiceBridge::cancel_speaking() {
	if (!tts_id.is_null()) {
		Object *tts = ObjectDB::get_instance(tts_id);
		if (tts && tts->has_method("cancel_generation")) {
			tts->call("cancel_generation");
		}
	}
	AIControllerVoiceChannel *ch = voice_channel_id.is_null() ? nullptr : Object::cast_to<AIControllerVoiceChannel>(ObjectDB::get_instance(voice_channel_id));
	if (ch) {
		ch->cancel_speech();
	}
}

void AIControllerVoiceBridge::_on_channel_audio_received(const PackedFloat32Array &p_pcm) {
	if (p_pcm.is_empty()) {
		return;
	}

	AIControllerVoiceChannel *ch = voice_channel_id.is_null() ? nullptr : Object::cast_to<AIControllerVoiceChannel>(ObjectDB::get_instance(voice_channel_id));
	int src_rate = ch ? ch->get_target_sample_rate() : 48000;
	PackedFloat32Array pcm_16k = AIControllerVoiceChannel::resample_to_mono(p_pcm, src_rate, 1, 16000);

	// Optional VAD check & barge-in cancellation.
	if (!vad_id.is_null()) {
		Object *vad = ObjectDB::get_instance(vad_id);
		if (vad && vad->has_method("accept_waveform")) {
			vad->call("accept_waveform", pcm_16k);
			bool speech_detected = vad->has_method("is_speech_detected") && bool(vad->call("is_speech_detected"));
			if (speech_detected && barge_in_enabled && ch && ch->is_agent_speaking()) {
				cancel_speaking();
				emit_signal("barge_in_triggered");
			}
		}
	}

	if (auto_transcribe_incoming && !asr_id.is_null()) {
		Object *asr = ObjectDB::get_instance(asr_id);
		if (asr && asr->has_method("transcribe_async")) {
			asr->call("transcribe_async", pcm_16k, 16000);
		}
	}
}

void AIControllerVoiceBridge::_on_tts_chunk_ready(int64_t p_request_id, const PackedFloat32Array &p_samples, int p_sample_rate, int p_chunk_index, int p_total_chunks) {
	(void)p_request_id;
	AIControllerVoiceChannel *ch = voice_channel_id.is_null() ? nullptr : Object::cast_to<AIControllerVoiceChannel>(ObjectDB::get_instance(voice_channel_id));
	if (!ch) {
		return;
	}
	ch->send_agent_audio(p_samples, p_sample_rate, 1);
	if (p_chunk_index + 1 >= p_total_chunks) {
		ch->notify_speaking_ended();
	}
}

void AIControllerVoiceBridge::_on_tts_completed(int64_t p_request_id, const PackedFloat32Array &p_samples, int p_sample_rate) {
	(void)p_request_id;
	AIControllerVoiceChannel *ch = voice_channel_id.is_null() ? nullptr : Object::cast_to<AIControllerVoiceChannel>(ObjectDB::get_instance(voice_channel_id));
	if (!ch) {
		return;
	}
	if (!p_samples.is_empty()) {
		ch->send_agent_audio(p_samples, p_sample_rate, 1);
	}
	ch->notify_speaking_ended();
}

void AIControllerVoiceBridge::_on_asr_completed(int64_t p_request_id, const Dictionary &p_result) {
	(void)p_request_id;
	String text = String(p_result.get("text", "")).strip_edges();
	if (text.is_empty()) {
		return;
	}
	emit_signal("transcript_received", text);

	if (!server_id.is_null()) {
		AIControllerServer *srv = Object::cast_to<AIControllerServer>(ObjectDB::get_instance(server_id));
		if (srv) {
			int64_t pid = target_peer_id;
			if (pid == 0) {
				PackedInt64Array peers = srv->get_connected_peer_ids();
				if (!peers.is_empty()) {
					pid = peers[0];
				}
			}
			if (pid != 0) {
				srv->inject_external_context(pid, "[Voice] " + text, false);
			}
		}
	}
}

AIControllerVoiceBridge::AIControllerVoiceBridge() {
	set_process_mode(PROCESS_MODE_ALWAYS);
}

AIControllerVoiceBridge::~AIControllerVoiceBridge() {
	_disconnect_channel();
	_disconnect_tts();
	_disconnect_asr();
}
