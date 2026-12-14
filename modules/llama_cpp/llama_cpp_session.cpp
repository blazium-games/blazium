/**************************************************************************/
/*  llama_cpp_session.cpp                                                 */
/**************************************************************************/
/*                         This file is part of:                          */
/*                             BLAZIUM ENGINE                             */
/*                          https://blazium.app                           */
/**************************************************************************/

#include "llama_cpp_session.h"

#include "llama_cpp_text_utils.h"

#include "core/io/file_access.h"
#include "core/object/class_db.h"

#include <algorithm>
#include <chrono>
#include <random>
#include <utility>

namespace {

// Frees a sampler chain on every exit path of a generation.
struct SamplerGuard {
	const LlamaCppFunctions &f;
	llama_sampler *sampler;

	~SamplerGuard() {
		if (sampler) {
			f.llama_sampler_free(sampler);
		}
	}
};

} // namespace

LlamaCppSession::LlamaCppSession() {
}

LlamaCppSession::~LlamaCppSession() {
	_shutdown_worker();
	detach_model();
}

void LlamaCppSession::_notification(int p_what) {
	if (p_what == NOTIFICATION_INTERNAL_PROCESS) {
		_drain_events();
	}
}

bool LlamaCppSession::_abort_callback(void *p_user_data) {
	LlamaCppSession *self = static_cast<LlamaCppSession *>(p_user_data);
	return self->generation_epoch.load() != self->active_epoch.load();
}

Dictionary LlamaCppSession::_stats_to_dict(const GenStats &p_stats) {
	Dictionary d;
	d["prompt_tokens"] = p_stats.prompt_tokens;
	d["generated_tokens"] = p_stats.generated_tokens;
	d["reused_tokens"] = p_stats.reused_tokens;
	d["time_ms"] = p_stats.time_ms;
	d["tokens_per_second"] = p_stats.tokens_per_second;
	d["finish_reason"] = p_stats.finish_reason;
	d["context_used"] = p_stats.context_used;
	return d;
}

LlamaCppSession::SamplingParams LlamaCppSession::_snapshot_params() const {
	SamplingParams p;
	p.max_tokens = max_tokens;
	p.temperature = temperature;
	p.top_k = top_k;
	p.top_p = top_p;
	p.min_p = min_p;
	p.repeat_penalty = repeat_penalty;
	p.repeat_last_n = repeat_last_n;
	if (seed < 0) {
		std::random_device rd;
		p.seed = (uint32_t)rd();
	} else {
		p.seed = (uint32_t)seed;
	}
	p.grammar = grammar;
	p.grammar_root = grammar_root.is_empty() ? String("root") : grammar_root;
	for (int i = 0; i < stop_sequences.size(); i++) {
		String s = stop_sequences[i];
		if (!s.is_empty()) {
			CharString cs = s.utf8();
			p.stops.push_back(std::string(cs.get_data(), (size_t)cs.length()));
		}
	}
	p.context_shift = context_shift;
	return p;
}

bool LlamaCppSession::_check_ready(bool p_require_idle) const {
	if (!is_ready()) {
		last_error = "No model is attached. Call attach_model() with a loaded LlamaCppModel first.";
		return false;
	}
	if (p_require_idle && is_generating()) {
		last_error = "A generation is running. Wait for it to finish or call cancel_generation().";
		return false;
	}
	return true;
}

bool LlamaCppSession::_begin_sync() {
	if (!_check_ready(false)) {
		return false;
	}
	std::lock_guard<std::mutex> lock(job_mutex);
	if (pending_jobs > 0 || sync_running) {
		last_error = "A generation is already running. Wait for it or call cancel_generation().";
		return false;
	}
	sync_running = true;
	return true;
}

void LlamaCppSession::_end_sync() {
	{
		std::lock_guard<std::mutex> lock(job_mutex);
		sync_running = false;
	}
	idle_cv.notify_all();
}

void LlamaCppSession::_wait_idle() {
	std::unique_lock<std::mutex> lock(job_mutex);
	idle_cv.wait(lock, [this] { return pending_jobs == 0 && !sync_running; });
}

void LlamaCppSession::_reset_kv() {
	if (ctx) {
		const LlamaCppFunctions &f = LlamaCppAPILoader::get().api();
		f.llama_memory_clear(f.llama_get_memory(ctx), true);
	}
	kv_tokens.clear();
}

void LlamaCppSession::_free_loras() {
	LlamaCppAPILoader &loader = LlamaCppAPILoader::get();
	if (loader.is_loaded()) {
		for (int i = 0; i < loras.size(); i++) {
			if (loras[i].adapter) {
				loader.api().llama_adapter_lora_free(loras[i].adapter);
			}
		}
	}
	loras.clear();
}

Error LlamaCppSession::_apply_loras() {
	if (!ctx) {
		return ERR_UNCONFIGURED;
	}
	const LlamaCppFunctions &f = LlamaCppAPILoader::get().api();
	Vector<llama_adapter_lora *> adapters;
	Vector<float> scales;
	for (int i = 0; i < loras.size(); i++) {
		adapters.push_back(loras[i].adapter);
		scales.push_back(loras[i].scale);
	}
	int32_t ret = f.llama_set_adapters_lora(ctx, adapters.is_empty() ? nullptr : adapters.ptrw(), (size_t)adapters.size(), scales.is_empty() ? nullptr : scales.ptrw());
	if (ret != 0) {
		last_error = vformat("llama_set_adapters_lora failed (code %d).", ret);
		return ERR_CANT_CREATE;
	}
	return OK;
}

bool LlamaCppSession::_chat_should_add_special(const String &p_prompt) const {
	if (!model.is_valid() || !model->is_loaded()) {
		return false;
	}
	const LlamaCppFunctions &f = LlamaCppAPILoader::get().api();
	llama_token bos = f.llama_vocab_bos(f.llama_model_get_vocab(model->get_native()));
	if (bos >= 0) {
		String bos_text = model->token_to_text(bos, true);
		// Chat templates usually spell out BOS themselves; adding it twice degrades output.
		if (!bos_text.is_empty() && p_prompt.begins_with(bos_text)) {
			return false;
		}
	}
	return model->vocab_adds_bos();
}

Error LlamaCppSession::_build_chat_prompt(const Array &p_messages, String &r_prompt) {
	r_prompt = String();
	if (!model.is_valid() || !model->is_loaded()) {
		last_error = "No model is attached. Call attach_model() first.";
		return ERR_UNCONFIGURED;
	}
	Array source;
	if (p_messages.is_empty()) {
		source = history;
	} else {
		source = p_messages;
	}

	Vector<String> roles;
	Vector<String> contents;
	if (!system_prompt.is_empty()) {
		bool first_is_system = false;
		if (source.size() > 0) {
			Dictionary first = source[0];
			first_is_system = String(first.get("role", "")) == "system";
		}
		if (!first_is_system) {
			roles.push_back("system");
			contents.push_back(system_prompt);
		}
	}
	for (int i = 0; i < source.size(); i++) {
		Dictionary m = source[i];
		roles.push_back(String(m.get("role", "user")));
		contents.push_back(String(m.get("content", "")));
	}
	if (roles.is_empty()) {
		last_error = "No chat messages were provided and the session history is empty.";
		return ERR_INVALID_PARAMETER;
	}

	Error err = model->apply_chat_template_internal(roles, contents, true, String(), r_prompt);
	if (err != OK) {
		last_error = model->get_last_error();
	}
	return err;
}

void LlamaCppSession::_start_worker_if_needed() {
	std::lock_guard<std::mutex> lock(job_mutex);
	if (!worker.joinable()) {
		worker_exit = false;
		worker = std::thread(&LlamaCppSession::_worker_loop, this);
	}
}

void LlamaCppSession::_shutdown_worker() {
	{
		std::lock_guard<std::mutex> lock(job_mutex);
		worker_exit = true;
	}
	generation_epoch.fetch_add(1);
	job_cv.notify_all();
	if (worker.joinable()) {
		worker.join();
	}
}

void LlamaCppSession::_push_event(GenEvent &&p_event) {
	std::lock_guard<std::mutex> lock(event_mutex);
	events.push_back(std::move(p_event));
}

int64_t LlamaCppSession::_enqueue(const String &p_prompt, bool p_add_special) {
	if (!_check_ready(false)) {
		return -1;
	}
	SamplingParams params = _snapshot_params();
	_start_worker_if_needed();

	int64_t request_id = -1;
	{
		std::lock_guard<std::mutex> lock(job_mutex);
		if (sync_running) {
			last_error = "A synchronous generation is running. Wait for it to finish before queueing another request.";
			return -1;
		}
		GenJob job;
		job.request_id = next_request_id.fetch_add(1);
		job.epoch = generation_epoch.load();
		job.prompt = p_prompt;
		job.add_special = p_add_special;
		job.params = params;
		request_id = job.request_id;
		jobs.push_back(job);
		pending_jobs++;
	}
	job_cv.notify_one();
	set_process_internal(true);
	return request_id;
}

void LlamaCppSession::_worker_loop() {
	for (;;) {
		GenJob job;
		{
			std::unique_lock<std::mutex> lock(job_mutex);
			job_cv.wait(lock, [this] { return worker_exit || !jobs.empty(); });
			if (jobs.empty()) {
				return;
			}
			job = jobs.front();
			jobs.pop_front();
		}

		_execute_async_job(job);

		{
			std::lock_guard<std::mutex> lock(job_mutex);
			pending_jobs--;
			if (pending_jobs == 0) {
				idle_cv.notify_all();
			}
		}
	}
}

void LlamaCppSession::_execute_async_job(const GenJob &p_job) {
	GenEvent event;
	event.request_id = p_job.request_id;
	event.epoch = p_job.epoch;

	if (p_job.epoch != generation_epoch.load()) {
		event.type = EventType::CANCELLED;
		_push_event(std::move(event));
		return;
	}

	event.type = EventType::STARTED;
	_push_event(std::move(event));

	active_epoch.store(p_job.epoch);
	String text;
	String error;
	GenStats stats;
	GenStatus status = _run_generation(p_job.prompt, p_job.add_special, p_job.params, p_job.epoch, p_job.request_id, true, text, stats, error);

	GenEvent done;
	done.request_id = p_job.request_id;
	done.epoch = p_job.epoch;
	switch (status) {
		case GenStatus::OK:
			done.type = EventType::COMPLETED;
			done.text = text;
			done.stats = stats;
			break;
		case GenStatus::CANCELLED:
			done.type = EventType::CANCELLED;
			break;
		case GenStatus::FAILED:
			done.type = EventType::FAILED;
			done.error = error;
			break;
	}
	_push_event(std::move(done));
}

void LlamaCppSession::_drain_events() {
	std::deque<GenEvent> local;
	{
		std::lock_guard<std::mutex> lock(event_mutex);
		local.swap(events);
	}

	const uint64_t current = generation_epoch.load();
	for (const GenEvent &e : local) {
		switch (e.type) {
			case EventType::STARTED:
				emit_signal("generation_started", e.request_id);
				break;
			case EventType::TOKEN:
				// Tokens from a cancelled generation must never reach scripts.
				if (e.epoch == current) {
					emit_signal("token_generated", e.request_id, e.text);
				}
				break;
			case EventType::COMPLETED:
				emit_signal("generation_completed", e.request_id, e.text, _stats_to_dict(e.stats));
				break;
			case EventType::FAILED:
				last_error = e.error;
				emit_signal("generation_failed", e.request_id, e.error);
				break;
			case EventType::CANCELLED:
				emit_signal("generation_cancelled", e.request_id);
				break;
		}
	}

	// Keep last_stats in sync with the most recent completed async run.
	for (const GenEvent &e : local) {
		if (e.type == EventType::COMPLETED) {
			last_stats = e.stats;
		}
	}

	bool idle = false;
	{
		std::lock_guard<std::mutex> lock(job_mutex);
		idle = pending_jobs == 0 && !sync_running;
	}
	if (idle) {
		std::lock_guard<std::mutex> lock(event_mutex);
		if (events.empty()) {
			set_process_internal(false);
		}
	}
}

LlamaCppSession::GenStatus LlamaCppSession::_run_generation(const String &p_prompt, bool p_add_special, const SamplingParams &p_params, uint64_t p_epoch, int64_t p_request_id, bool p_stream, String &r_text, GenStats &r_stats, String &r_error) {
	const auto started = std::chrono::steady_clock::now();

	llama_context *c = ctx;
	if (!c || !model.is_valid() || !model->is_loaded()) {
		r_error = "No model is attached to this session.";
		return GenStatus::FAILED;
	}

	const LlamaCppFunctions &f = LlamaCppAPILoader::get().api();
	const llama_vocab *vocab = f.llama_model_get_vocab(model->get_native());
	llama_memory_t mem = f.llama_get_memory(c);
	const int32_t n_ctx = (int32_t)f.llama_n_ctx(c);
	const int32_t n_batch = (int32_t)f.llama_n_batch(c);

	CharString prompt_utf8 = p_prompt.utf8();
	Vector<int32_t> prompt_tokens;
	if (model->tokenize_internal(prompt_utf8.get_data(), (int32_t)prompt_utf8.length(), p_add_special, true, prompt_tokens) != OK) {
		r_error = "Prompt tokenization failed.";
		return GenStatus::FAILED;
	}
	if (prompt_tokens.is_empty()) {
		r_error = "Prompt produced no tokens.";
		return GenStatus::FAILED;
	}
	const int32_t total = (int32_t)prompt_tokens.size();
	if (total + 1 > n_ctx) {
		r_error = vformat("Prompt has %d tokens, which does not fit the context size of %d.", total, n_ctx);
		return GenStatus::FAILED;
	}

	// Reuse the longest prefix that is already in the KV cache (system prompt and earlier turns).
	int32_t common = 0;
	const int32_t limit = std::min((int32_t)kv_tokens.size(), total);
	while (common < limit && kv_tokens[common] == prompt_tokens[common]) {
		common++;
	}
	if (common == total) {
		common--; // the last prompt token must be re-evaluated so there are logits to sample from
	}
	if (common < (int32_t)kv_tokens.size()) {
		if (!f.llama_memory_seq_rm(mem, 0, common, -1)) {
			_reset_kv();
			common = 0;
		} else {
			kv_tokens.resize(common);
		}
	}
	const int32_t reused = common;

	// Decode the uncached prompt suffix in chunks of n_batch.
	int32_t pos = common;
	while (pos < total) {
		int32_t count = std::min(n_batch, total - pos);
		llama_batch batch = {};
		batch.n_tokens = count;
		batch.token = prompt_tokens.ptrw() + pos;
		int32_t ret = f.llama_decode(c, batch);
		if (ret != 0) {
			_reset_kv();
			if (ret == 2) {
				return GenStatus::CANCELLED;
			}
			if (ret == 1) {
				r_error = "No free KV cache slot for the prompt. Increase context_size or shorten the prompt.";
			} else {
				r_error = vformat("llama_decode failed while processing the prompt (code %d).", ret);
			}
			return GenStatus::FAILED;
		}
		for (int32_t k = 0; k < count; k++) {
			kv_tokens.push_back(prompt_tokens[pos + k]);
		}
		pos += count;
	}

	// Sampler chain. Grammar goes first so later samplers only choose among grammar-valid tokens.
	llama_sampler *chain = f.llama_sampler_chain_init(f.llama_sampler_chain_default_params());
	if (!chain) {
		r_error = "Failed to create the sampler chain.";
		return GenStatus::FAILED;
	}
	SamplerGuard guard{ f, chain };

	if (!p_params.grammar.is_empty()) {
		CharString grammar_utf8 = p_params.grammar.utf8();
		CharString root_utf8 = p_params.grammar_root.utf8();
		llama_sampler *grammar_sampler = f.llama_sampler_init_grammar(vocab, grammar_utf8.get_data(), root_utf8.get_data());
		if (!grammar_sampler) {
			r_error = "The GBNF grammar could not be parsed. Check grammar and grammar_root.";
			return GenStatus::FAILED;
		}
		f.llama_sampler_chain_add(chain, grammar_sampler);
	}
	const int32_t n_vocab = f.llama_vocab_n_tokens(vocab);
	if (p_params.repeat_penalty != 1.0f && p_params.repeat_last_n > 0) {
		f.llama_sampler_chain_add(chain, f.llama_sampler_init_penalties(n_vocab, p_params.repeat_last_n, p_params.repeat_penalty, 0.0f, 0.0f));
	}
	if (p_params.temperature <= 0.0f) {
		f.llama_sampler_chain_add(chain, f.llama_sampler_init_greedy());
	} else {
		if (p_params.top_k > 0) {
			f.llama_sampler_chain_add(chain, f.llama_sampler_init_top_k(p_params.top_k));
		}
		if (p_params.top_p > 0.0f && p_params.top_p < 1.0f) {
			f.llama_sampler_chain_add(chain, f.llama_sampler_init_top_p(p_params.top_p, 1));
		}
		if (p_params.min_p > 0.0f) {
			f.llama_sampler_chain_add(chain, f.llama_sampler_init_min_p(p_params.min_p, 1));
		}
		f.llama_sampler_chain_add(chain, f.llama_sampler_init_temp(p_params.temperature));
		f.llama_sampler_chain_add(chain, f.llama_sampler_init_dist(p_params.seed));
	}

	// Generation loop. Bytes accumulate in `full`; only complete UTF-8 characters that cannot be the start of a
	// stop sequence are emitted. Everything else is held back until the next token resolves it.
	std::string full;
	size_t emitted = 0;
	const size_t max_stop = LlamaCppText::max_stop_length(p_params.stops);
	const size_t hold = max_stop > 0 ? max_stop - 1 : 0;
	int64_t generated = 0;
	String finish = "length";
	GenStatus status = GenStatus::OK;
	Vector<char> piece_buf;
	piece_buf.resize(256);

	auto advance_emit = [&](size_t p_end) {
		if (p_end <= emitted) {
			return;
		}
		if (p_stream) {
			String chunk = String::utf8(full.data() + emitted, (int)(p_end - emitted));
			if (!chunk.is_empty()) {
				GenEvent e;
				e.type = EventType::TOKEN;
				e.request_id = p_request_id;
				e.epoch = p_epoch;
				e.text = chunk;
				_push_event(std::move(e));
			}
		}
		emitted = p_end;
	};

	while (generated < p_params.max_tokens) {
		if (generation_epoch.load() != p_epoch) {
			status = GenStatus::CANCELLED;
			break;
		}

		llama_token tok = f.llama_sampler_sample(chain, c, -1);
		if (tok < 0) {
			status = GenStatus::FAILED;
			r_error = "Sampling failed.";
			break;
		}
		if (f.llama_vocab_is_eog(vocab, tok)) {
			finish = "eos";
			break;
		}

		int32_t n = f.llama_token_to_piece(vocab, tok, piece_buf.ptrw(), (int32_t)piece_buf.size(), 0, false);
		if (n < 0) {
			piece_buf.resize(-n);
			n = f.llama_token_to_piece(vocab, tok, piece_buf.ptrw(), (int32_t)piece_buf.size(), 0, false);
		}
		if (n < 0) {
			n = 0;
		}
		full.append(piece_buf.ptr(), (size_t)n);

		if (max_stop > 0 && n > 0) {
			size_t new_start = full.size() - (size_t)n;
			size_t from = new_start > hold ? new_start - hold : 0;
			size_t match_len = 0;
			size_t stop_pos = LlamaCppText::find_first_stop(full, p_params.stops, from, match_len);
			if (stop_pos != std::string::npos) {
				full.resize(stop_pos);
				finish = "stop";
				break;
			}
		}

		size_t safe = full.size() > hold ? full.size() - hold : 0;
		safe = std::min(safe, LlamaCppText::utf8_complete_length(full));
		safe = LlamaCppText::utf8_boundary_at_or_before(full, safe);
		advance_emit(safe);

		generated++;

		if ((int32_t)kv_tokens.size() + 1 > n_ctx) {
			if (p_params.context_shift && f.llama_memory_can_shift(mem)) {
				int32_t n_discard = (int32_t)kv_tokens.size() / 2;
				if (n_discard < 1) {
					n_discard = 1;
				}
				f.llama_memory_seq_rm(mem, 0, 0, n_discard);
				f.llama_memory_seq_add(mem, 0, n_discard, -1, -n_discard);
				Vector<int32_t> shifted;
				for (int32_t i = n_discard; i < (int32_t)kv_tokens.size(); i++) {
					shifted.push_back(kv_tokens[i]);
				}
				kv_tokens = shifted;
			} else {
				finish = "context_full";
				break;
			}
		}

		llama_batch step = {};
		step.n_tokens = 1;
		int32_t token_value = tok;
		step.token = &token_value;
		int32_t ret = f.llama_decode(c, step);
		if (ret != 0) {
			_reset_kv();
			if (ret == 2) {
				status = GenStatus::CANCELLED;
			} else {
				status = GenStatus::FAILED;
				r_error = vformat("llama_decode failed during generation (code %d).", ret);
			}
			break;
		}
		kv_tokens.push_back(tok);
	}

	if (status == GenStatus::OK) {
		advance_emit(full.size());
	}
	r_text = String::utf8(full.data(), (int)full.size());

	const auto ended = std::chrono::steady_clock::now();
	const double seconds = std::chrono::duration<double>(ended - started).count();
	r_stats.prompt_tokens = total;
	r_stats.generated_tokens = generated;
	r_stats.reused_tokens = reused;
	r_stats.time_ms = seconds * 1000.0;
	r_stats.tokens_per_second = seconds > 0.0 ? (double)generated / seconds : 0.0;
	if (status == GenStatus::CANCELLED) {
		r_stats.finish_reason = "cancelled";
	} else if (status == GenStatus::FAILED) {
		r_stats.finish_reason = "error";
	} else {
		r_stats.finish_reason = finish;
	}
	r_stats.context_used = (int64_t)kv_tokens.size();
	return status;
}

String LlamaCppSession::_generate_sync(const String &p_prompt, bool p_add_special) {
	if (!_begin_sync()) {
		return String();
	}
	SamplingParams params = _snapshot_params();
	const uint64_t epoch = generation_epoch.load();
	active_epoch.store(epoch);

	String text;
	String error;
	GenStats stats;
	GenStatus status = _run_generation(p_prompt, p_add_special, params, epoch, 0, false, text, stats, error);
	_end_sync();

	last_stats = stats;
	if (status == GenStatus::FAILED) {
		last_error = error;
		return String();
	}
	if (status == GenStatus::CANCELLED) {
		last_error = "Generation was cancelled.";
		return String();
	}
	last_error = String();
	return text;
}

Error LlamaCppSession::attach_model(const Ref<LlamaCppModel> &p_model, int p_context_size, int p_batch_size, int p_threads, int p_threads_batch) {
	last_error = String();
	LlamaCppAPILoader &loader = LlamaCppAPILoader::get();
	if (!loader.is_loaded()) {
		last_error = "llama runtime is not loaded. Call LlamaCpp.load_library() first.";
		return ERR_UNAVAILABLE;
	}
	if (p_model.is_null() || !p_model->is_loaded()) {
		last_error = "The model is not loaded.";
		return ERR_INVALID_PARAMETER;
	}
	if (p_context_size < 8) {
		last_error = "context_size must be at least 8 tokens.";
		return ERR_INVALID_PARAMETER;
	}
	if (is_generating()) {
		last_error = "Cannot attach a model while a generation is running.";
		return ERR_BUSY;
	}

	detach_model();

	const LlamaCppFunctions &f = loader.api();
	const int threads = p_threads > 0 ? p_threads : get_optimal_thread_count();
	const int threads_batch = p_threads_batch > 0 ? p_threads_batch : threads;
	const int batch = std::clamp(p_batch_size, 1, p_context_size);

	llama_context_params params = f.llama_context_default_params();
	params.n_ctx = (uint32_t)p_context_size;
	params.n_batch = (uint32_t)batch;
	params.n_ubatch = (uint32_t)batch;
	params.n_seq_max = 1;
	params.n_threads = threads;
	params.n_threads_batch = threads_batch;
	params.abort_callback = &LlamaCppSession::_abort_callback;
	params.abort_callback_data = this;

	ctx = f.llama_init_from_model(p_model->get_native(), params);
	if (!ctx) {
		last_error = "llama failed to create a context (out of memory or unsupported model).";
		return ERR_CANT_CREATE;
	}

	model = p_model;
	model->retain_context();
	loader.retain_instance();
	context_size = (int32_t)f.llama_n_ctx(ctx);
	batch_size = batch;
	kv_tokens.clear();
	return OK;
}

void LlamaCppSession::detach_model() {
	if (is_generating()) {
		cancel_generation();
		_wait_idle();
	}

	LlamaCppAPILoader &loader = LlamaCppAPILoader::get();
	if (ctx) {
		if (loader.is_loaded()) {
			loader.api().llama_free(ctx);
		}
		ctx = nullptr;
		loader.release_instance();
	}
	_free_loras();
	kv_tokens.clear();
	if (model.is_valid()) {
		model->release_context();
		model.unref();
	}
	context_size = 0;
}

bool LlamaCppSession::is_ready() const {
	return ctx != nullptr && model.is_valid() && model->is_loaded();
}

Ref<LlamaCppModel> LlamaCppSession::get_model() const {
	return model;
}

String LlamaCppSession::get_last_error() const {
	return last_error;
}

void LlamaCppSession::clear_context() {
	if (!_check_ready(true)) {
		return;
	}
	_reset_kv();
}

int LlamaCppSession::get_context_used() const {
	return (int)kv_tokens.size();
}

int LlamaCppSession::get_context_size() const {
	return context_size;
}

void LlamaCppSession::add_message(const String &p_role, const String &p_content) {
	Dictionary message;
	message["role"] = p_role;
	message["content"] = p_content;
	history.push_back(message);
}

Array LlamaCppSession::get_messages() const {
	return history.duplicate();
}

void LlamaCppSession::clear_messages() {
	history.clear();
}

Error LlamaCppSession::save_state_file(const String &p_path) {
	if (!_check_ready(true)) {
		return ERR_UNCONFIGURED;
	}
	const LlamaCppFunctions &f = LlamaCppAPILoader::get().api();
	CharString path_utf8 = LlamaCppAPILoader::resolve_path(p_path).utf8();
	bool ok = f.llama_state_save_file(ctx, path_utf8.get_data(), kv_tokens.ptr(), (size_t)kv_tokens.size());
	if (!ok) {
		last_error = "Failed to write the session state file.";
		return ERR_FILE_CANT_WRITE;
	}
	return OK;
}

Error LlamaCppSession::load_state_file(const String &p_path) {
	if (!_check_ready(true)) {
		return ERR_UNCONFIGURED;
	}
	String resolved = LlamaCppAPILoader::resolve_path(p_path);
	if (!FileAccess::exists(resolved)) {
		last_error = "Session state file not found: " + resolved;
		return ERR_FILE_NOT_FOUND;
	}
	const LlamaCppFunctions &f = LlamaCppAPILoader::get().api();
	Vector<int32_t> restored;
	restored.resize(context_size);
	size_t count = 0;
	CharString path_utf8 = resolved.utf8();
	bool ok = f.llama_state_load_file(ctx, path_utf8.get_data(), restored.ptrw(), (size_t)restored.size(), &count);
	if (!ok) {
		_reset_kv();
		last_error = "Failed to restore the session state (file may belong to a different model or context size).";
		return ERR_FILE_CORRUPT;
	}
	kv_tokens.clear();
	for (size_t i = 0; i < count && i < (size_t)restored.size(); i++) {
		kv_tokens.push_back(restored[(int)i]);
	}
	return OK;
}

String LlamaCppSession::generate(const String &p_prompt) {
	return _generate_sync(p_prompt, true);
}

String LlamaCppSession::chat(const Array &p_messages) {
	String prompt;
	if (_build_chat_prompt(p_messages, prompt) != OK) {
		return String();
	}
	return _generate_sync(prompt, _chat_should_add_special(prompt));
}

int64_t LlamaCppSession::generate_async(const String &p_prompt) {
	return _enqueue(p_prompt, true);
}

int64_t LlamaCppSession::chat_async(const Array &p_messages) {
	String prompt;
	if (_build_chat_prompt(p_messages, prompt) != OK) {
		return -1;
	}
	return _enqueue(prompt, _chat_should_add_special(prompt));
}

bool LlamaCppSession::is_generating() const {
	std::lock_guard<std::mutex> lock(job_mutex);
	return pending_jobs > 0 || sync_running;
}

void LlamaCppSession::cancel_generation() {
	generation_epoch.fetch_add(1);
	job_cv.notify_all();
}

Dictionary LlamaCppSession::get_last_stats() const {
	return _stats_to_dict(last_stats);
}

Error LlamaCppSession::load_lora(const String &p_path, float p_scale) {
	if (!_check_ready(true)) {
		return ERR_UNCONFIGURED;
	}
	String resolved = LlamaCppAPILoader::resolve_path(p_path);
	if (!FileAccess::exists(resolved)) {
		last_error = "LoRA file not found: " + resolved;
		return ERR_FILE_NOT_FOUND;
	}
	const LlamaCppFunctions &f = LlamaCppAPILoader::get().api();
	CharString path_utf8 = resolved.utf8();
	llama_adapter_lora *adapter = f.llama_adapter_lora_init(model->get_native(), path_utf8.get_data());
	if (!adapter) {
		last_error = "llama failed to load the LoRA adapter. It may not match the base model architecture.";
		return ERR_CANT_OPEN;
	}
	LoraEntry entry;
	entry.adapter = adapter;
	entry.scale = p_scale;
	loras.push_back(entry);
	Error err = _apply_loras();
	if (err != OK) {
		loras.remove_at(loras.size() - 1);
		f.llama_adapter_lora_free(adapter);
	}
	return err;
}

void LlamaCppSession::clear_loras() {
	if (!_check_ready(true)) {
		return;
	}
	const LlamaCppFunctions &f = LlamaCppAPILoader::get().api();
	Vector<LoraEntry> old = loras;
	loras.clear();
	_apply_loras(); // detach from the context before the adapters are freed
	for (int i = 0; i < old.size(); i++) {
		if (old[i].adapter) {
			f.llama_adapter_lora_free(old[i].adapter);
		}
	}
}

int LlamaCppSession::get_optimal_thread_count() {
	int n = (int)std::thread::hardware_concurrency();
	return n > 0 ? n : 4;
}

void LlamaCppSession::set_max_tokens(int64_t p_value) {
	max_tokens = std::max<int64_t>(1, p_value);
}

int64_t LlamaCppSession::get_max_tokens() const {
	return max_tokens;
}

void LlamaCppSession::set_temperature(float p_value) {
	temperature = std::max(0.0f, p_value);
}

float LlamaCppSession::get_temperature() const {
	return temperature;
}

void LlamaCppSession::set_top_k(int p_value) {
	top_k = std::max(0, p_value);
}

int LlamaCppSession::get_top_k() const {
	return top_k;
}

void LlamaCppSession::set_top_p(float p_value) {
	top_p = std::clamp(p_value, 0.0f, 1.0f);
}

float LlamaCppSession::get_top_p() const {
	return top_p;
}

void LlamaCppSession::set_min_p(float p_value) {
	min_p = std::clamp(p_value, 0.0f, 1.0f);
}

float LlamaCppSession::get_min_p() const {
	return min_p;
}

void LlamaCppSession::set_repeat_penalty(float p_value) {
	repeat_penalty = std::max(0.0f, p_value);
}

float LlamaCppSession::get_repeat_penalty() const {
	return repeat_penalty;
}

void LlamaCppSession::set_repeat_last_n(int p_value) {
	repeat_last_n = std::max(0, p_value);
}

int LlamaCppSession::get_repeat_last_n() const {
	return repeat_last_n;
}

void LlamaCppSession::set_seed(int p_value) {
	seed = p_value;
}

int LlamaCppSession::get_seed() const {
	return seed;
}

void LlamaCppSession::set_grammar(const String &p_value) {
	grammar = p_value;
}

String LlamaCppSession::get_grammar() const {
	return grammar;
}

void LlamaCppSession::set_grammar_root(const String &p_value) {
	grammar_root = p_value;
}

String LlamaCppSession::get_grammar_root() const {
	return grammar_root;
}

void LlamaCppSession::set_stop_sequences(const PackedStringArray &p_value) {
	stop_sequences = p_value;
}

PackedStringArray LlamaCppSession::get_stop_sequences() const {
	return stop_sequences;
}

void LlamaCppSession::set_system_prompt(const String &p_value) {
	system_prompt = p_value;
}

String LlamaCppSession::get_system_prompt() const {
	return system_prompt;
}

void LlamaCppSession::set_context_shift(bool p_value) {
	context_shift = p_value;
}

bool LlamaCppSession::get_context_shift() const {
	return context_shift;
}

void LlamaCppSession::_bind_methods() {
	ClassDB::bind_method(D_METHOD("attach_model", "model", "context_size", "batch_size", "threads", "threads_batch"), &LlamaCppSession::attach_model, DEFVAL(4096), DEFVAL(512), DEFVAL(0), DEFVAL(0));
	ClassDB::bind_method(D_METHOD("detach_model"), &LlamaCppSession::detach_model);
	ClassDB::bind_method(D_METHOD("is_ready"), &LlamaCppSession::is_ready);
	ClassDB::bind_method(D_METHOD("get_model"), &LlamaCppSession::get_model);
	ClassDB::bind_method(D_METHOD("get_last_error"), &LlamaCppSession::get_last_error);

	ClassDB::bind_method(D_METHOD("clear_context"), &LlamaCppSession::clear_context);
	ClassDB::bind_method(D_METHOD("get_context_used"), &LlamaCppSession::get_context_used);
	ClassDB::bind_method(D_METHOD("get_context_size"), &LlamaCppSession::get_context_size);

	ClassDB::bind_method(D_METHOD("add_message", "role", "content"), &LlamaCppSession::add_message);
	ClassDB::bind_method(D_METHOD("get_messages"), &LlamaCppSession::get_messages);
	ClassDB::bind_method(D_METHOD("clear_messages"), &LlamaCppSession::clear_messages);

	ClassDB::bind_method(D_METHOD("save_state_file", "path"), &LlamaCppSession::save_state_file);
	ClassDB::bind_method(D_METHOD("load_state_file", "path"), &LlamaCppSession::load_state_file);

	ClassDB::bind_method(D_METHOD("generate", "prompt"), &LlamaCppSession::generate);
	ClassDB::bind_method(D_METHOD("chat", "messages"), &LlamaCppSession::chat);
	ClassDB::bind_method(D_METHOD("generate_async", "prompt"), &LlamaCppSession::generate_async);
	ClassDB::bind_method(D_METHOD("chat_async", "messages"), &LlamaCppSession::chat_async);
	ClassDB::bind_method(D_METHOD("is_generating"), &LlamaCppSession::is_generating);
	ClassDB::bind_method(D_METHOD("cancel_generation"), &LlamaCppSession::cancel_generation);
	ClassDB::bind_method(D_METHOD("get_last_stats"), &LlamaCppSession::get_last_stats);

	ClassDB::bind_method(D_METHOD("load_lora", "path", "scale"), &LlamaCppSession::load_lora, DEFVAL(1.0f));
	ClassDB::bind_method(D_METHOD("clear_loras"), &LlamaCppSession::clear_loras);
	ClassDB::bind_static_method("LlamaCppSession", D_METHOD("get_optimal_thread_count"), &LlamaCppSession::get_optimal_thread_count);

	ClassDB::bind_method(D_METHOD("set_max_tokens", "value"), &LlamaCppSession::set_max_tokens);
	ClassDB::bind_method(D_METHOD("get_max_tokens"), &LlamaCppSession::get_max_tokens);
	ClassDB::bind_method(D_METHOD("set_temperature", "value"), &LlamaCppSession::set_temperature);
	ClassDB::bind_method(D_METHOD("get_temperature"), &LlamaCppSession::get_temperature);
	ClassDB::bind_method(D_METHOD("set_top_k", "value"), &LlamaCppSession::set_top_k);
	ClassDB::bind_method(D_METHOD("get_top_k"), &LlamaCppSession::get_top_k);
	ClassDB::bind_method(D_METHOD("set_top_p", "value"), &LlamaCppSession::set_top_p);
	ClassDB::bind_method(D_METHOD("get_top_p"), &LlamaCppSession::get_top_p);
	ClassDB::bind_method(D_METHOD("set_min_p", "value"), &LlamaCppSession::set_min_p);
	ClassDB::bind_method(D_METHOD("get_min_p"), &LlamaCppSession::get_min_p);
	ClassDB::bind_method(D_METHOD("set_repeat_penalty", "value"), &LlamaCppSession::set_repeat_penalty);
	ClassDB::bind_method(D_METHOD("get_repeat_penalty"), &LlamaCppSession::get_repeat_penalty);
	ClassDB::bind_method(D_METHOD("set_repeat_last_n", "value"), &LlamaCppSession::set_repeat_last_n);
	ClassDB::bind_method(D_METHOD("get_repeat_last_n"), &LlamaCppSession::get_repeat_last_n);
	ClassDB::bind_method(D_METHOD("set_seed", "value"), &LlamaCppSession::set_seed);
	ClassDB::bind_method(D_METHOD("get_seed"), &LlamaCppSession::get_seed);
	ClassDB::bind_method(D_METHOD("set_grammar", "value"), &LlamaCppSession::set_grammar);
	ClassDB::bind_method(D_METHOD("get_grammar"), &LlamaCppSession::get_grammar);
	ClassDB::bind_method(D_METHOD("set_grammar_root", "value"), &LlamaCppSession::set_grammar_root);
	ClassDB::bind_method(D_METHOD("get_grammar_root"), &LlamaCppSession::get_grammar_root);
	ClassDB::bind_method(D_METHOD("set_stop_sequences", "value"), &LlamaCppSession::set_stop_sequences);
	ClassDB::bind_method(D_METHOD("get_stop_sequences"), &LlamaCppSession::get_stop_sequences);
	ClassDB::bind_method(D_METHOD("set_system_prompt", "value"), &LlamaCppSession::set_system_prompt);
	ClassDB::bind_method(D_METHOD("get_system_prompt"), &LlamaCppSession::get_system_prompt);
	ClassDB::bind_method(D_METHOD("set_context_shift", "value"), &LlamaCppSession::set_context_shift);
	ClassDB::bind_method(D_METHOD("get_context_shift"), &LlamaCppSession::get_context_shift);

	ADD_PROPERTY(PropertyInfo(Variant::INT, "max_tokens", PROPERTY_HINT_RANGE, "1,8192,1"), "set_max_tokens", "get_max_tokens");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "temperature", PROPERTY_HINT_RANGE, "0.0,2.0,0.01"), "set_temperature", "get_temperature");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "top_k", PROPERTY_HINT_RANGE, "0,200,1"), "set_top_k", "get_top_k");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "top_p", PROPERTY_HINT_RANGE, "0.0,1.0,0.01"), "set_top_p", "get_top_p");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "min_p", PROPERTY_HINT_RANGE, "0.0,1.0,0.01"), "set_min_p", "get_min_p");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "repeat_penalty", PROPERTY_HINT_RANGE, "0.0,2.0,0.01"), "set_repeat_penalty", "get_repeat_penalty");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "repeat_last_n", PROPERTY_HINT_RANGE, "0,4096,1"), "set_repeat_last_n", "get_repeat_last_n");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "seed", PROPERTY_HINT_RANGE, "-1,2147483647,1"), "set_seed", "get_seed");
	ADD_PROPERTY(PropertyInfo(Variant::STRING, "grammar", PROPERTY_HINT_MULTILINE_TEXT), "set_grammar", "get_grammar");
	ADD_PROPERTY(PropertyInfo(Variant::STRING, "grammar_root"), "set_grammar_root", "get_grammar_root");
	ADD_PROPERTY(PropertyInfo(Variant::PACKED_STRING_ARRAY, "stop_sequences"), "set_stop_sequences", "get_stop_sequences");
	ADD_PROPERTY(PropertyInfo(Variant::STRING, "system_prompt", PROPERTY_HINT_MULTILINE_TEXT), "set_system_prompt", "get_system_prompt");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "context_shift"), "set_context_shift", "get_context_shift");

	ADD_SIGNAL(MethodInfo("generation_started", PropertyInfo(Variant::INT, "request_id")));
	ADD_SIGNAL(MethodInfo("token_generated", PropertyInfo(Variant::INT, "request_id"), PropertyInfo(Variant::STRING, "token_text")));
	ADD_SIGNAL(MethodInfo("generation_completed", PropertyInfo(Variant::INT, "request_id"), PropertyInfo(Variant::STRING, "full_text"), PropertyInfo(Variant::DICTIONARY, "stats")));
	ADD_SIGNAL(MethodInfo("generation_failed", PropertyInfo(Variant::INT, "request_id"), PropertyInfo(Variant::STRING, "error")));
	ADD_SIGNAL(MethodInfo("generation_cancelled", PropertyInfo(Variant::INT, "request_id")));
}
