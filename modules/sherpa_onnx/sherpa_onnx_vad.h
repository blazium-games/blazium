/**************************************************************************/
/*  sherpa_onnx_vad.h                                                     */
/**************************************************************************/
/*                         This file is part of:                          */
/*                             BLAZIUM ENGINE                             */
/*                          https://blazium.app                           */
/**************************************************************************/

#pragma once

#include "sherpa_onnx.h"

#include "core/object/ref_counted.h"

class SherpaOnnxVAD : public RefCounted {
	GDCLASS(SherpaOnnxVAD, RefCounted);

private:
	const SherpaOnnxVoiceActivityDetector *vad = nullptr;
	String last_error;
	int num_threads = 1;
	SherpaOnnx::Provider provider = SherpaOnnx::PROVIDER_CPU;
	bool debug_mode = false;

	Error _ensure_runtime_ready();

protected:
	static void _bind_methods();

public:
	Error load_silero_vad(const String &p_model_path, float p_threshold = 0.5f, float p_min_silence_duration = 0.5f, float p_min_speech_duration = 0.25f, int p_window_size = 512, int p_sample_rate = 16000, float p_buffer_size_in_seconds = 30.0f);
	Error load_ten_vad(const String &p_model_path, float p_threshold = 0.5f, float p_min_silence_duration = 0.5f, float p_min_speech_duration = 0.25f, int p_window_size = 256, int p_sample_rate = 16000, float p_buffer_size_in_seconds = 30.0f);
	void unload_model();
	bool is_model_loaded() const { return vad != nullptr; }
	String get_last_error() const { return last_error; }

	void accept_waveform(const PackedFloat32Array &p_samples);
	bool is_speech_detected() const;
	bool is_empty() const;
	Dictionary pop_segment();
	void flush();
	void reset();
	void clear();

	void set_num_threads(int p_threads);
	int get_num_threads() const { return num_threads; }

	void set_provider(SherpaOnnx::Provider p_provider) { provider = p_provider; }
	SherpaOnnx::Provider get_provider() const { return provider; }

	void set_debug_mode(bool p_enabled) { debug_mode = p_enabled; }
	bool get_debug_mode() const { return debug_mode; }

	SherpaOnnxVAD();
	~SherpaOnnxVAD();
};
