/**************************************************************************/
/*  sherpa_onnx_asr.h                                                     */
/**************************************************************************/
/*                         This file is part of:                          */
/*                             BLAZIUM ENGINE                             */
/*                          https://blazium.app                           */
/**************************************************************************/

#pragma once

#include "sherpa_onnx.h"

#include "scene/main/node.h"
#include "scene/resources/audio/audio_stream_wav.h"

#include <atomic>
#include <condition_variable>
#include <mutex>
#include <queue>
#include <thread>

class SherpaOnnxASR : public Node {
	GDCLASS(SherpaOnnxASR, Node);

private:
	struct ASRJob {
		PackedFloat32Array samples;
		int sample_rate = 16000;
		int64_t request_id = 0;
		uint64_t epoch = 0;
	};

	struct ASRJobResult {
		Dictionary result;
		int64_t request_id = 0;
		uint64_t epoch = 0;
		bool success = false;
		String error_message;
	};

	const SherpaOnnxOfflineRecognizer *offline_recognizer = nullptr;
	const SherpaOnnxOnlineRecognizer *online_recognizer = nullptr;
	const SherpaOnnxOnlineStream *online_stream = nullptr;
	String last_error;

	int num_threads = 0;
	SherpaOnnx::Provider provider = SherpaOnnx::PROVIDER_CPU;
	bool debug_mode = false;
	int sample_rate = 16000;
	String decoding_method = "greedy_search";

	std::thread worker_thread;
	std::atomic<bool> thread_running{ false };
	std::atomic<bool> should_exit{ false };
	std::mutex queue_mutex;
	std::mutex result_mutex;
	std::condition_variable work_condition;
	std::queue<ASRJob> job_queue;
	std::queue<ASRJobResult> result_queue;
	std::atomic<int64_t> next_request_id{ 1 };
	std::atomic<uint64_t> asr_epoch{ 1 };
	std::atomic<int> pending_jobs{ 0 };

	Error _ensure_runtime_ready(bool p_online);
	void _start_worker_thread();
	void _stop_worker_thread();
	void _worker_loop();
	void _drain_results();
	Dictionary _transcribe_internal(const PackedFloat32Array &p_samples, int p_sample_rate);

protected:
	static void _bind_methods();
	void _notification(int p_what);

public:
	// Offline ASR
	Error load_offline_whisper(const String &p_encoder, const String &p_decoder, const String &p_tokens, const String &p_language = String(), const String &p_task = "transcribe");
	Error load_offline_transducer(const String &p_encoder, const String &p_decoder, const String &p_joiner, const String &p_tokens);
	Error load_offline_sense_voice(const String &p_model, const String &p_tokens, const String &p_language = String(), bool p_use_itn = true);
	Dictionary transcribe(const PackedFloat32Array &p_samples, int p_sample_rate = 16000);
	Dictionary transcribe_wav(const Ref<AudioStreamWAV> &p_stream);
	int64_t transcribe_async(const PackedFloat32Array &p_samples, int p_sample_rate = 16000);
	bool is_transcribing() const { return pending_jobs.load(std::memory_order_relaxed) > 0; }
	void cancel_transcription();

	// Online / Streaming ASR
	Error load_online_transducer(const String &p_encoder, const String &p_decoder, const String &p_joiner, const String &p_tokens, bool p_enable_endpoint = true);
	Error create_stream();
	void accept_waveform(const PackedFloat32Array &p_samples, int p_sample_rate = 16000);
	void input_finished();
	bool is_ready() const;
	void decode();
	Dictionary get_result() const;
	bool is_endpoint() const;
	void reset_stream();

	void unload_model();
	bool is_offline_loaded() const { return offline_recognizer != nullptr; }
	bool is_online_loaded() const { return online_recognizer != nullptr; }
	String get_last_error() const { return last_error; }

	void set_num_threads(int p_threads);
	int get_num_threads() const { return num_threads; }

	void set_provider(SherpaOnnx::Provider p_provider) { provider = p_provider; }
	SherpaOnnx::Provider get_provider() const { return provider; }

	void set_debug_mode(bool p_enabled) { debug_mode = p_enabled; }
	bool get_debug_mode() const { return debug_mode; }

	void set_sample_rate(int p_rate);
	int get_sample_rate() const { return sample_rate; }

	void set_decoding_method(const String &p_method) { decoding_method = p_method; }
	String get_decoding_method() const { return decoding_method; }

	SherpaOnnxASR();
	~SherpaOnnxASR();
};
