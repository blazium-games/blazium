/**************************************************************************/
/*  llama_cpp_session.h                                                   */
/**************************************************************************/
/*                         This file is part of:                          */
/*                             BLAZIUM ENGINE                             */
/*                          https://blazium.app                           */
/**************************************************************************/

#pragma once

#include "llama_cpp_model.h"

#include "scene/main/node.h"

#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

// Text and chat generation node. Owns a llama context with a KV cache, a sampler chain, and a worker thread.
// Synchronous calls run on the caller; asynchronous calls run on the worker and report through signals that are
// delivered on the main thread (the node must be inside the scene tree to receive them).
class LlamaCppSession : public Node {
	GDCLASS(LlamaCppSession, Node);

public:
	struct GenStats {
		int64_t prompt_tokens = 0;
		int64_t generated_tokens = 0;
		int64_t reused_tokens = 0;
		double time_ms = 0.0;
		double tokens_per_second = 0.0;
		String finish_reason;
		int64_t context_used = 0;
	};

private:
	struct SamplingParams {
		int64_t max_tokens = 512;
		float temperature = 0.7f;
		int32_t top_k = 40;
		float top_p = 0.9f;
		float min_p = 0.05f;
		float repeat_penalty = 1.1f;
		int32_t repeat_last_n = 64;
		uint32_t seed = 0;
		String grammar;
		String grammar_root;
		std::vector<std::string> stops;
		bool context_shift = false;
	};

	struct GenJob {
		int64_t request_id = 0;
		uint64_t epoch = 0;
		String prompt;
		bool add_special = true;
		SamplingParams params;
	};

	enum class EventType {
		STARTED,
		TOKEN,
		COMPLETED,
		FAILED,
		CANCELLED,
	};

	struct GenEvent {
		EventType type = EventType::STARTED;
		int64_t request_id = 0;
		uint64_t epoch = 0;
		String text;
		String error;
		GenStats stats;
	};

	enum class GenStatus {
		OK,
		CANCELLED,
		FAILED,
	};

	struct LoraEntry {
		llama_adapter_lora *adapter = nullptr;
		float scale = 1.0f;
	};

	// Settings (inspector-editable).
	int64_t max_tokens = 512;
	float temperature = 0.7f;
	int32_t top_k = 40;
	float top_p = 0.9f;
	float min_p = 0.05f;
	float repeat_penalty = 1.1f;
	int32_t repeat_last_n = 64;
	int32_t seed = -1;
	String grammar;
	String grammar_root = "root";
	PackedStringArray stop_sequences;
	String system_prompt;
	bool context_shift = false;

	// Native state. Only touched by one generation at a time (enforced by is_generating checks).
	Ref<LlamaCppModel> model;
	llama_context *ctx = nullptr;
	int32_t context_size = 0;
	int32_t batch_size = 512;
	Vector<int32_t> kv_tokens;
	Vector<LoraEntry> loras;
	Array history;
	mutable String last_error;
	GenStats last_stats;

	// Async machinery.
	mutable std::mutex job_mutex;
	std::condition_variable job_cv;
	std::condition_variable idle_cv;
	std::deque<GenJob> jobs;
	int32_t pending_jobs = 0;
	bool sync_running = false;
	bool worker_exit = false;
	std::thread worker;

	std::mutex event_mutex;
	std::deque<GenEvent> events;

	std::atomic<uint64_t> generation_epoch{ 0 };
	std::atomic<uint64_t> active_epoch{ 0 };
	std::atomic<int64_t> next_request_id{ 1 };

	static bool _abort_callback(void *p_user_data);
	static Dictionary _stats_to_dict(const GenStats &p_stats);

	SamplingParams _snapshot_params() const;
	bool _check_ready(bool p_require_idle) const;
	bool _begin_sync();
	void _end_sync();
	void _wait_idle();
	void _reset_kv();
	void _free_loras();
	Error _apply_loras();
	bool _chat_should_add_special(const String &p_prompt) const;
	Error _build_chat_prompt(const Array &p_messages, String &r_prompt);
	int64_t _enqueue(const String &p_prompt, bool p_add_special);
	String _generate_sync(const String &p_prompt, bool p_add_special);
	GenStatus _run_generation(const String &p_prompt, bool p_add_special, const SamplingParams &p_params, uint64_t p_epoch, int64_t p_request_id, bool p_stream, String &r_text, GenStats &r_stats, String &r_error);
	void _push_event(GenEvent &&p_event);
	void _execute_async_job(const GenJob &p_job);
	void _worker_loop();
	void _start_worker_if_needed();
	void _shutdown_worker();
	void _drain_events();

protected:
	static void _bind_methods();
	void _notification(int p_what);

public:
	Error attach_model(const Ref<LlamaCppModel> &p_model, int p_context_size = 4096, int p_batch_size = 512, int p_threads = 0, int p_threads_batch = 0);
	void detach_model();
	bool is_ready() const;
	Ref<LlamaCppModel> get_model() const;
	String get_last_error() const;

	void clear_context();
	int get_context_used() const;
	int get_context_size() const;

	void add_message(const String &p_role, const String &p_content);
	Array get_messages() const;
	void clear_messages();

	Error save_state_file(const String &p_path);
	Error load_state_file(const String &p_path);

	String generate(const String &p_prompt);
	String chat(const Array &p_messages);
	int64_t generate_async(const String &p_prompt);
	int64_t chat_async(const Array &p_messages);
	bool is_generating() const;
	void cancel_generation();
	Dictionary get_last_stats() const;

	Error load_lora(const String &p_path, float p_scale = 1.0f);
	void clear_loras();

	static int get_optimal_thread_count();

	void set_max_tokens(int64_t p_value);
	int64_t get_max_tokens() const;
	void set_temperature(float p_value);
	float get_temperature() const;
	void set_top_k(int p_value);
	int get_top_k() const;
	void set_top_p(float p_value);
	float get_top_p() const;
	void set_min_p(float p_value);
	float get_min_p() const;
	void set_repeat_penalty(float p_value);
	float get_repeat_penalty() const;
	void set_repeat_last_n(int p_value);
	int get_repeat_last_n() const;
	void set_seed(int p_value);
	int get_seed() const;
	void set_grammar(const String &p_value);
	String get_grammar() const;
	void set_grammar_root(const String &p_value);
	String get_grammar_root() const;
	void set_stop_sequences(const PackedStringArray &p_value);
	PackedStringArray get_stop_sequences() const;
	void set_system_prompt(const String &p_value);
	String get_system_prompt() const;
	void set_context_shift(bool p_value);
	bool get_context_shift() const;

	LlamaCppSession();
	~LlamaCppSession();
};
