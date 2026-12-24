/**************************************************************************/
/*  ai_controller_voice_bridge.h                                          */
/**************************************************************************/
/*                         This file is part of:                          */
/*                             BLAZIUM ENGINE                             */
/*                          https://blazium.app                           */
/**************************************************************************/

#pragma once

#include "core/object/object_id.h"
#include "scene/main/node.h"

// Bridges AIControllerVoiceChannel + AIControllerServer with SherpaOnnxTTS, SherpaOnnxASR,
// and SherpaOnnxVAD (duck-typed via ClassDB so modules/ai_controller builds cleanly even
// when sherpa_onnx is disabled). Supports streaming TTS playback and VAD barge-in cancellation.
class AIControllerVoiceBridge : public Node {
	GDCLASS(AIControllerVoiceBridge, Node);

	ObjectID voice_channel_id;
	ObjectID server_id;
	ObjectID tts_id;
	ObjectID asr_id;
	ObjectID vad_id;

	int64_t target_peer_id = 0;
	bool barge_in_enabled = true;
	bool auto_transcribe_incoming = true;

	void _disconnect_channel();
	void _disconnect_tts();
	void _disconnect_asr();

	void _on_channel_audio_received(const PackedFloat32Array &p_pcm);
	void _on_tts_chunk_ready(int64_t p_request_id, const PackedFloat32Array &p_samples, int p_sample_rate, int p_chunk_index, int p_total_chunks);
	void _on_tts_completed(int64_t p_request_id, const PackedFloat32Array &p_samples, int p_sample_rate);
	void _on_asr_completed(int64_t p_request_id, const Dictionary &p_result);

protected:
	static void _bind_methods();
	void _notification(int p_what);

public:
	void attach_voice_channel(Object *p_channel);
	void attach_server(Object *p_server, int64_t p_peer_id = 0);
	void attach_tts(Object *p_tts);
	void attach_asr(Object *p_asr);
	void attach_vad(Object *p_vad);

	void set_target_peer_id(int64_t p_peer_id) { target_peer_id = p_peer_id; }
	int64_t get_target_peer_id() const { return target_peer_id; }

	void set_barge_in_enabled(bool p_enabled) { barge_in_enabled = p_enabled; }
	bool is_barge_in_enabled() const { return barge_in_enabled; }

	void set_auto_transcribe_incoming(bool p_enabled) { auto_transcribe_incoming = p_enabled; }
	bool get_auto_transcribe_incoming() const { return auto_transcribe_incoming; }

	int64_t speak_text(const String &p_text);
	void cancel_speaking();

	AIControllerVoiceBridge();
	~AIControllerVoiceBridge();
};
