/**************************************************************************/
/*  sherpa_onnx_tts.h                                                     */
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

class SherpaOnnxTTS : public Node {
	GDCLASS(SherpaOnnxTTS, Node);

private:
	struct TTSJob {
		String text;
		int speaker_id = 0;
		float speed = 1.0f;
		int64_t request_id = 0;
		uint64_t epoch = 0;
		int chunk_index = 0;
		int total_chunks = 1;
		bool is_streaming = false;
	};

	struct TTSJobResult {
		PackedFloat32Array samples;
		int sample_rate = 0;
		int64_t request_id = 0;
		uint64_t epoch = 0;
		int chunk_index = 0;
		int total_chunks = 1;
		bool is_streaming = false;
		bool success = false;
		bool cancelled = false;
		String error_message;
	};

	const SherpaOnnxOfflineTts *tts = nullptr;
	bool model_loaded = false;
	String last_error;

	int speaker_id = 0;
	float speed = 1.0f;
	int num_threads = 0;
	SherpaOnnx::Provider provider = SherpaOnnx::PROVIDER_CPU;
	bool debug_mode = false;
	int max_sentences = 2;

	std::thread worker_thread;
	std::atomic<bool> thread_running{ false };
	std::atomic<bool> should_exit{ false };
	std::mutex queue_mutex;
	std::mutex result_mutex;
	std::condition_variable work_condition;
	std::queue<TTSJob> job_queue;
	std::queue<TTSJobResult> result_queue;
	std::atomic<int64_t> next_request_id{ 1 };
	std::atomic<uint64_t> generation_epoch{ 1 };
	std::atomic<int> pending_jobs{ 0 };

	void _start_worker_thread();
	void _stop_worker_thread();
	void _worker_loop();
	void _drain_results();
	PackedFloat32Array _generate_pcm_internal(const String &p_text, int p_sid, float p_speed, uint64_t p_epoch, int &r_sample_rate, bool &r_cancelled);
	Error _ensure_runtime_ready();

protected:
	static void _bind_methods();
	void _notification(int p_what);

public:
	Error load_kokoro_model(const String &p_model, const String &p_voices, const String &p_tokens, const String &p_data_dir = String(), const String &p_lexicon = String(), const String &p_dict_dir = String(), const String &p_lang = String());
	Error load_vits_model(const String &p_model, const String &p_tokens, const String &p_data_dir = String(), const String &p_lexicon = String(), const String &p_dict_dir = String());
	Error load_matcha_model(const String &p_acoustic_model, const String &p_vocoder, const String &p_tokens, const String &p_data_dir = String(), const String &p_lexicon = String(), const String &p_dict_dir = String());
	void unload_model();
	bool is_model_loaded() const { return model_loaded && tts != nullptr; }
	String get_last_error() const { return last_error; }

	Ref<AudioStreamWAV> speak(const String &p_text);
	PackedFloat32Array speak_pcm(const String &p_text);
	int64_t speak_async(const String &p_text);
	int64_t speak_streaming(const String &p_text);
	bool is_generating() const { return pending_jobs.load(std::memory_order_relaxed) > 0; }
	void cancel_generation();

	static PackedStringArray split_into_chunks(const String &p_text);
	static int get_optimal_thread_count();

	void set_speaker_id(int p_id);
	int get_speaker_id() const { return speaker_id; }

	void set_speed(float p_speed);
	float get_speed() const { return speed; }

	void set_num_threads(int p_threads);
	int get_num_threads() const { return num_threads; }

	void set_provider(SherpaOnnx::Provider p_provider);
	SherpaOnnx::Provider get_provider() const { return provider; }

	void set_debug_mode(bool p_enabled) { debug_mode = p_enabled; }
	bool get_debug_mode() const { return debug_mode; }

	void set_max_sentences(int p_count);
	int get_max_sentences() const { return max_sentences; }

	int get_speaker_count() const;
	int get_sample_rate() const;

	SherpaOnnxTTS();
	~SherpaOnnxTTS();
};
