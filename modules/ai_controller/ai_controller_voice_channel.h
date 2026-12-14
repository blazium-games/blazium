/**************************************************************************/
/*  ai_controller_voice_channel.h                                         */
/**************************************************************************/
/*                         This file is part of:                          */
/*                             BLAZIUM ENGINE                             */
/*                          https://blazium.app                           */
/**************************************************************************/

#pragma once

#include "core/io/tcp_server.h"
#include "core/object/object_id.h"
#include "core/templates/hash_map.h"
#include "scene/main/node.h"

#include "modules/modules_enabled.gen.h"
#ifdef MODULE_WEBSOCKET_ENABLED
#include "modules/websocket/websocket_peer.h"
#endif

// Optional voice side-channel supporting both client and server roles over WebSocket or
// direct in-process bridge. Resamples arbitrary input PCM to 48 kHz mono (int16 LE default
// for Neuro compatibility, or float32), manages remote speaker registration, and enforces
// bounded ring buffers so games degrade gracefully when voice is unavailable.
class AIControllerVoiceChannel : public Node {
	GDCLASS(AIControllerVoiceChannel, Node);

public:
	enum PcmFormat {
		PCM_INT16 = 0,
		PCM_FLOAT32 = 1,
	};

private:
	int target_sample_rate = 48000;
	PcmFormat pcm_format = PCM_INT16;
	int max_buffer_seconds = 10;
	String voice_ws_url;
	String bind_host = "127.0.0.1";
	int listen_port = 8001;

	bool is_server_role = false;
	bool voice_available = false;
	bool agent_speaking = false;

	ObjectID direct_peer_id;
#ifdef MODULE_WEBSOCKET_ENABLED
	Ref<WebSocketPeer> ws_peer;
#endif
	Ref<TCPServer> tcp_server;

	HashMap<String, String> registered_speakers; // speaker_id -> display_name
	Vector<float> inbound_ring_buffer;

	void _push_ring_buffer(const PackedFloat32Array &p_samples);
	void _send_control_json(const Dictionary &p_msg);
	void _send_pcm_binary(const PackedFloat32Array &p_mono_48k);
	void _handle_control_json(const Dictionary &p_msg);
	void _handle_pcm_bytes(const uint8_t *p_data, int p_len);
	void _poll_transport();

protected:
	static void _bind_methods();
	void _notification(int p_what);

public:
	static PackedFloat32Array resample_to_mono(const PackedFloat32Array &p_samples, int p_src_rate, int p_src_channels, int p_dst_rate = 48000);
	static PackedByteArray float_pcm_to_int16_le(const PackedFloat32Array &p_samples);
	static PackedFloat32Array int16_le_to_float_pcm(const PackedByteArray &p_bytes);

	void set_target_sample_rate(int p_rate) { target_sample_rate = CLAMP(p_rate, 8000, 192000); }
	int get_target_sample_rate() const { return target_sample_rate; }

	void set_pcm_format(PcmFormat p_fmt) { pcm_format = p_fmt; }
	PcmFormat get_pcm_format() const { return pcm_format; }

	void set_max_buffer_seconds(int p_sec) { max_buffer_seconds = CLAMP(p_sec, 1, 60); }
	int get_max_buffer_seconds() const { return max_buffer_seconds; }

	// Client / Server connection lifecycle
	Error connect_to_voice_server(const String &p_url);
	Error start_voice_server(int p_port = 8001, const String &p_bind_host = "127.0.0.1");
	void close_voice();
	bool is_voice_ready() const { return voice_available; }
	bool is_agent_speaking() const { return agent_speaking; }

	// Direct in-process pairing (for local SherpaOnnx voice bridge / unit tests)
	void pair_direct_channel(AIControllerVoiceChannel *p_other);
	void unpair_direct_channel();
	void _receive_direct_control(const Dictionary &p_msg);
	void _receive_direct_pcm(const PackedFloat32Array &p_mono_48k);

	// Speaker registry & audio I/O
	void register_speaker(const String &p_speaker_id, const String &p_display_name = "");
	void unregister_speaker(const String &p_speaker_id);
	Dictionary get_registered_speakers() const;

	void send_speaker_audio(const PackedFloat32Array &p_samples, int p_sample_rate, int p_channels = 1, const String &p_speaker_id = "");
	void send_agent_audio(const PackedFloat32Array &p_samples, int p_sample_rate, int p_channels = 1);
	void notify_speaking_started();
	void notify_speaking_ended();
	void cancel_speech();

	// Ring-buffer consumption & AudioStreamGeneratorPlayback helper
	PackedFloat32Array drain_received_audio(int p_max_frames = -1);
	int get_buffered_sample_count() const { return inbound_ring_buffer.size(); }
	int push_audio_to_playback(Object *p_generator_playback, int p_max_frames = 2048);

	AIControllerVoiceChannel();
	~AIControllerVoiceChannel();
};

VARIANT_ENUM_CAST(AIControllerVoiceChannel::PcmFormat);
