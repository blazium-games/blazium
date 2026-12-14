/**************************************************************************/
/*  sherpa_onnx_tts.cpp                                                   */
/**************************************************************************/
/*                         This file is part of:                          */
/*                             BLAZIUM ENGINE                             */
/*                          https://blazium.app                           */
/**************************************************************************/

#include "sherpa_onnx_tts.h"

#include "core/config/project_settings.h"
#include "core/object/class_db.h"
#include "core/variant/array.h"

#include <cstring>

namespace {

struct CancelCallbackContext {
	const std::atomic<uint64_t> *epoch_ptr = nullptr;
	uint64_t expected_epoch = 0;
	const std::atomic<bool> *exit_ptr = nullptr;
};

int32_t tts_progress_callback(const float *p_samples, int32_t p_n, void *p_arg) {
	(void)p_samples;
	(void)p_n;
	const CancelCallbackContext *ctx = static_cast<const CancelCallbackContext *>(p_arg);
	if (!ctx) {
		return 1;
	}
	if (ctx->exit_ptr && ctx->exit_ptr->load(std::memory_order_relaxed)) {
		return 0;
	}
	if (ctx->epoch_ptr && ctx->epoch_ptr->load(std::memory_order_relaxed) != ctx->expected_epoch) {
		return 0;
	}
	return 1;
}

} // namespace

int SherpaOnnxTTS::get_optimal_thread_count() {
	int cpu_count = (int)std::thread::hardware_concurrency();
	if (cpu_count <= 0) {
		cpu_count = 4;
	}
	if (cpu_count <= 2) {
		return 1;
	}
	if (cpu_count <= 4) {
		return cpu_count - 1;
	}
	if (cpu_count <= 8) {
		return cpu_count - 2;
	}
	return 8;
}

PackedStringArray SherpaOnnxTTS::split_into_chunks(const String &p_text) {
	PackedStringArray chunks;
	String trimmed = p_text.strip_edges();
	if (trimmed.is_empty()) {
		return chunks;
	}

	String current;
	const int len = trimmed.length();
	for (int i = 0; i < len; i++) {
		char32_t c = trimmed[i];
		current += c;
		bool is_boundary = (c == '.' || c == '!' || c == '?' || c == '\n' || c == 0x3002 || c == 0xFF01 || c == 0xFF1F);
		if (is_boundary) {
			String part = current.strip_edges();
			if (!part.is_empty()) {
				chunks.push_back(part);
			}
			current = String();
		}
	}
	String rem = current.strip_edges();
	if (!rem.is_empty()) {
		chunks.push_back(rem);
	}
	return chunks;
}

SherpaOnnxTTS::SherpaOnnxTTS() {
}

SherpaOnnxTTS::~SherpaOnnxTTS() {
	unload_model();
}

void SherpaOnnxTTS::_notification(int p_what) {
	switch (p_what) {
		case NOTIFICATION_INTERNAL_PROCESS: {
			_drain_results();
			if (pending_jobs.load(std::memory_order_relaxed) == 0) {
				std::lock_guard<std::mutex> lock(result_mutex);
				if (result_queue.empty()) {
					set_process_internal(false);
				}
			}
		} break;
		case NOTIFICATION_PREDELETE: {
			unload_model();
		} break;
	}
}

Error SherpaOnnxTTS::_ensure_runtime_ready() {
	SherpaOnnx *singleton = SherpaOnnx::get_singleton();
	if (!singleton) {
		last_error = "SherpaOnnx singleton is not initialized.";
		return ERR_UNAVAILABLE;
	}
	if (!singleton->is_library_loaded()) {
		bool auto_load = true;
		if (ProjectSettings::get_singleton() && ProjectSettings::get_singleton()->has_setting("sherpa_onnx/runtime/auto_load")) {
			auto_load = ProjectSettings::get_singleton()->get("sherpa_onnx/runtime/auto_load");
		}
		if (auto_load) {
			Error err = singleton->load_library();
			if (err != OK) {
				last_error = singleton->get_last_error();
				return err;
			}
		} else {
			last_error = "SherpaOnnx runtime library is not loaded. Call SherpaOnnx.load_library() first.";
			return ERR_UNCONFIGURED;
		}
	}
	if (!singleton->get_loader().get_capabilities().tts) {
		last_error = "Loaded SherpaOnnx runtime does not export required TTS symbols.";
		return ERR_UNAVAILABLE;
	}
	return OK;
}

Error SherpaOnnxTTS::load_kokoro_model(const String &p_model, const String &p_voices, const String &p_tokens, const String &p_data_dir, const String &p_lexicon, const String &p_dict_dir, const String &p_lang) {
	unload_model();

	Error rt_err = _ensure_runtime_ready();
	if (rt_err != OK) {
		return rt_err;
	}

	Dictionary paths;
	paths["model"] = p_model;
	paths["voices"] = p_voices;
	paths["tokens"] = p_tokens;
	if (!p_data_dir.is_empty()) {
		paths["data_dir"] = p_data_dir;
	}
	if (!p_lexicon.is_empty()) {
		paths["lexicon"] = p_lexicon;
	}
	if (!p_dict_dir.is_empty()) {
		paths["dict_dir"] = p_dict_dir;
	}

	Dictionary check = SherpaOnnx::get_singleton()->validate_model_files(SherpaOnnx::MODEL_TTS_KOKORO, paths);
	if (!bool(check["ok"])) {
		Array errs = check["errors"];
		last_error = errs.is_empty() ? "Model validation failed." : String(errs[0]);
		return ERR_FILE_NOT_FOUND;
	}

	Dictionary rp = check["resolved_paths"];
	CharString model_cs = String(rp.get("model", "")).utf8();
	CharString voices_cs = String(rp.get("voices", "")).utf8();
	CharString tokens_cs = String(rp.get("tokens", "")).utf8();
	CharString data_dir_cs = String(rp.get("data_dir", "")).utf8();
	CharString lexicon_cs = String(rp.get("lexicon", "")).utf8();
	CharString dict_dir_cs = String(rp.get("dict_dir", "")).utf8();
	CharString lang_cs = p_lang.utf8();

	SherpaOnnxOfflineTtsConfig config;
	memset(&config, 0, sizeof(config));
	config.model.kokoro.model = model_cs.get_data();
	config.model.kokoro.voices = voices_cs.get_data();
	config.model.kokoro.tokens = tokens_cs.get_data();
	config.model.kokoro.data_dir = data_dir_cs.length() > 0 ? data_dir_cs.get_data() : "";
	config.model.kokoro.lexicon = lexicon_cs.length() > 0 ? lexicon_cs.get_data() : "";
	config.model.kokoro.dict_dir = dict_dir_cs.length() > 0 ? dict_dir_cs.get_data() : "";
	config.model.kokoro.lang = lang_cs.length() > 0 ? lang_cs.get_data() : "";
	config.model.kokoro.length_scale = 1.0f;
	config.model.num_threads = num_threads > 0 ? num_threads : get_optimal_thread_count();
	config.model.debug = debug_mode ? 1 : 0;
	config.model.provider = SherpaOnnx::provider_to_cstr(provider);
	config.max_num_sentences = max_sentences;

	SherpaOnnxAPILoader &loader = SherpaOnnx::get_singleton()->get_loader();
	tts = loader.fn_create_offline_tts(&config);
	if (!tts) {
		last_error = "SherpaOnnxCreateOfflineTts failed for Kokoro model.";
		return ERR_CANT_CREATE;
	}

	loader.retain_instance();
	model_loaded = true;
	last_error = String();
	emit_signal("model_loaded");
	return OK;
}

Error SherpaOnnxTTS::load_vits_model(const String &p_model, const String &p_tokens, const String &p_data_dir, const String &p_lexicon, const String &p_dict_dir) {
	unload_model();

	Error rt_err = _ensure_runtime_ready();
	if (rt_err != OK) {
		return rt_err;
	}

	Dictionary paths;
	paths["model"] = p_model;
	paths["tokens"] = p_tokens;
	if (!p_data_dir.is_empty()) {
		paths["data_dir"] = p_data_dir;
	}
	if (!p_lexicon.is_empty()) {
		paths["lexicon"] = p_lexicon;
	}
	if (!p_dict_dir.is_empty()) {
		paths["dict_dir"] = p_dict_dir;
	}

	Dictionary check = SherpaOnnx::get_singleton()->validate_model_files(SherpaOnnx::MODEL_TTS_VITS, paths);
	if (!bool(check["ok"])) {
		Array errs = check["errors"];
		last_error = errs.is_empty() ? "Model validation failed." : String(errs[0]);
		return ERR_FILE_NOT_FOUND;
	}

	Dictionary rp = check["resolved_paths"];
	CharString model_cs = String(rp.get("model", "")).utf8();
	CharString tokens_cs = String(rp.get("tokens", "")).utf8();
	CharString data_dir_cs = String(rp.get("data_dir", "")).utf8();
	CharString lexicon_cs = String(rp.get("lexicon", "")).utf8();
	CharString dict_dir_cs = String(rp.get("dict_dir", "")).utf8();

	SherpaOnnxOfflineTtsConfig config;
	memset(&config, 0, sizeof(config));
	config.model.vits.model = model_cs.get_data();
	config.model.vits.tokens = tokens_cs.get_data();
	config.model.vits.data_dir = data_dir_cs.length() > 0 ? data_dir_cs.get_data() : "";
	config.model.vits.lexicon = lexicon_cs.length() > 0 ? lexicon_cs.get_data() : "";
	config.model.vits.dict_dir = dict_dir_cs.length() > 0 ? dict_dir_cs.get_data() : "";
	config.model.vits.noise_scale = 0.667f;
	config.model.vits.noise_scale_w = 0.8f;
	config.model.vits.length_scale = 1.0f;
	config.model.num_threads = num_threads > 0 ? num_threads : get_optimal_thread_count();
	config.model.debug = debug_mode ? 1 : 0;
	config.model.provider = SherpaOnnx::provider_to_cstr(provider);
	config.max_num_sentences = max_sentences;

	SherpaOnnxAPILoader &loader = SherpaOnnx::get_singleton()->get_loader();
	tts = loader.fn_create_offline_tts(&config);
	if (!tts) {
		last_error = "SherpaOnnxCreateOfflineTts failed for VITS model.";
		return ERR_CANT_CREATE;
	}

	loader.retain_instance();
	model_loaded = true;
	last_error = String();
	emit_signal("model_loaded");
	return OK;
}

Error SherpaOnnxTTS::load_matcha_model(const String &p_acoustic_model, const String &p_vocoder, const String &p_tokens, const String &p_data_dir, const String &p_lexicon, const String &p_dict_dir) {
	unload_model();

	Error rt_err = _ensure_runtime_ready();
	if (rt_err != OK) {
		return rt_err;
	}

	Dictionary paths;
	paths["acoustic_model"] = p_acoustic_model;
	paths["vocoder"] = p_vocoder;
	paths["tokens"] = p_tokens;
	if (!p_data_dir.is_empty()) {
		paths["data_dir"] = p_data_dir;
	}
	if (!p_lexicon.is_empty()) {
		paths["lexicon"] = p_lexicon;
	}
	if (!p_dict_dir.is_empty()) {
		paths["dict_dir"] = p_dict_dir;
	}

	Dictionary check = SherpaOnnx::get_singleton()->validate_model_files(SherpaOnnx::MODEL_TTS_MATCHA, paths);
	if (!bool(check["ok"])) {
		Array errs = check["errors"];
		last_error = errs.is_empty() ? "Model validation failed." : String(errs[0]);
		return ERR_FILE_NOT_FOUND;
	}

	Dictionary rp = check["resolved_paths"];
	CharString acoustic_cs = String(rp.get("acoustic_model", "")).utf8();
	CharString vocoder_cs = String(rp.get("vocoder", "")).utf8();
	CharString tokens_cs = String(rp.get("tokens", "")).utf8();
	CharString data_dir_cs = String(rp.get("data_dir", "")).utf8();
	CharString lexicon_cs = String(rp.get("lexicon", "")).utf8();
	CharString dict_dir_cs = String(rp.get("dict_dir", "")).utf8();

	SherpaOnnxOfflineTtsConfig config;
	memset(&config, 0, sizeof(config));
	config.model.matcha.acoustic_model = acoustic_cs.get_data();
	config.model.matcha.vocoder = vocoder_cs.get_data();
	config.model.matcha.tokens = tokens_cs.get_data();
	config.model.matcha.data_dir = data_dir_cs.length() > 0 ? data_dir_cs.get_data() : "";
	config.model.matcha.lexicon = lexicon_cs.length() > 0 ? lexicon_cs.get_data() : "";
	config.model.matcha.dict_dir = dict_dir_cs.length() > 0 ? dict_dir_cs.get_data() : "";
	config.model.matcha.noise_scale = 0.667f;
	config.model.matcha.length_scale = 1.0f;
	config.model.num_threads = num_threads > 0 ? num_threads : get_optimal_thread_count();
	config.model.debug = debug_mode ? 1 : 0;
	config.model.provider = SherpaOnnx::provider_to_cstr(provider);
	config.max_num_sentences = max_sentences;

	SherpaOnnxAPILoader &loader = SherpaOnnx::get_singleton()->get_loader();
	tts = loader.fn_create_offline_tts(&config);
	if (!tts) {
		last_error = "SherpaOnnxCreateOfflineTts failed for Matcha model.";
		return ERR_CANT_CREATE;
	}

	loader.retain_instance();
	model_loaded = true;
	last_error = String();
	emit_signal("model_loaded");
	return OK;
}

void SherpaOnnxTTS::unload_model() {
	_stop_worker_thread();
	set_process_internal(false);

	if (tts) {
		SherpaOnnx *singleton = SherpaOnnx::get_singleton();
		if (singleton && singleton->get_loader().fn_destroy_offline_tts) {
			singleton->get_loader().fn_destroy_offline_tts(tts);
			singleton->get_loader().release_instance();
		}
		tts = nullptr;
	}
	model_loaded = false;
}

PackedFloat32Array SherpaOnnxTTS::_generate_pcm_internal(const String &p_text, int p_sid, float p_speed, uint64_t p_epoch, int &r_sample_rate, bool &r_cancelled) {
	PackedFloat32Array out;
	r_sample_rate = 0;
	r_cancelled = false;

	if (!tts || p_text.is_empty()) {
		return out;
	}
	SherpaOnnx *singleton = SherpaOnnx::get_singleton();
	if (!singleton) {
		return out;
	}
	SherpaOnnxAPILoader &loader = singleton->get_loader();
	CharString utf8 = p_text.utf8();

	const SherpaOnnxGeneratedAudio *audio = nullptr;
	if (loader.fn_offline_tts_generate_with_callback_with_arg) {
		CancelCallbackContext ctx;
		ctx.epoch_ptr = &generation_epoch;
		ctx.expected_epoch = p_epoch;
		ctx.exit_ptr = &should_exit;
		audio = loader.fn_offline_tts_generate_with_callback_with_arg(tts, utf8.get_data(), p_sid, p_speed, &tts_progress_callback, &ctx);
	} else if (loader.fn_offline_tts_generate) {
		audio = loader.fn_offline_tts_generate(tts, utf8.get_data(), p_sid, p_speed);
	}

	if (generation_epoch.load(std::memory_order_relaxed) != p_epoch || should_exit.load(std::memory_order_relaxed)) {
		r_cancelled = true;
	}

	if (audio) {
		if (!r_cancelled && audio->samples && audio->n > 0) {
			out.resize(audio->n);
			memcpy(out.ptrw(), audio->samples, (size_t)audio->n * sizeof(float));
			r_sample_rate = audio->sample_rate;
		}
		if (loader.fn_destroy_offline_tts_generated_audio) {
			loader.fn_destroy_offline_tts_generated_audio(audio);
		}
	}
	return out;
}

PackedFloat32Array SherpaOnnxTTS::speak_pcm(const String &p_text) {
	if (!is_model_loaded() || p_text.strip_edges().is_empty()) {
		return PackedFloat32Array();
	}
	int sr = 0;
	bool cancelled = false;
	return _generate_pcm_internal(p_text, speaker_id, speed, generation_epoch.load(std::memory_order_relaxed), sr, cancelled);
}

Ref<AudioStreamWAV> SherpaOnnxTTS::speak(const String &p_text) {
	if (!is_model_loaded() || p_text.strip_edges().is_empty()) {
		return Ref<AudioStreamWAV>();
	}
	int sr = 0;
	bool cancelled = false;
	PackedFloat32Array pcm = _generate_pcm_internal(p_text, speaker_id, speed, generation_epoch.load(std::memory_order_relaxed), sr, cancelled);
	if (pcm.is_empty() || sr <= 0) {
		return Ref<AudioStreamWAV>();
	}
	Ref<AudioStreamWAV> wav = SherpaOnnx::get_singleton()->pcm_to_audio_stream_wav(pcm, sr);
	emit_signal("speech_generated", wav);
	return wav;
}

void SherpaOnnxTTS::_start_worker_thread() {
	if (thread_running.load(std::memory_order_relaxed)) {
		return;
	}
	should_exit.store(false, std::memory_order_relaxed);
	worker_thread = std::thread(&SherpaOnnxTTS::_worker_loop, this);
	thread_running.store(true, std::memory_order_relaxed);
}

void SherpaOnnxTTS::_stop_worker_thread() {
	if (!thread_running.load(std::memory_order_relaxed)) {
		return;
	}
	should_exit.store(true, std::memory_order_relaxed);
	generation_epoch.fetch_add(1, std::memory_order_relaxed);
	{
		std::lock_guard<std::mutex> lock(queue_mutex);
		while (!job_queue.empty()) {
			job_queue.pop();
		}
		work_condition.notify_one();
	}
	if (worker_thread.joinable()) {
		worker_thread.join();
	}
	thread_running.store(false, std::memory_order_relaxed);
	pending_jobs.store(0, std::memory_order_relaxed);
	{
		std::lock_guard<std::mutex> lock(result_mutex);
		while (!result_queue.empty()) {
			result_queue.pop();
		}
	}
}

void SherpaOnnxTTS::_worker_loop() {
	while (!should_exit.load(std::memory_order_relaxed)) {
		TTSJob job;
		{
			std::unique_lock<std::mutex> lock(queue_mutex);
			work_condition.wait(lock, [this]() {
				return should_exit.load(std::memory_order_relaxed) || !job_queue.empty();
			});
			if (should_exit.load(std::memory_order_relaxed)) {
				break;
			}
			job = job_queue.front();
			job_queue.pop();
		}

		TTSJobResult res;
		res.request_id = job.request_id;
		res.epoch = job.epoch;
		res.chunk_index = job.chunk_index;
		res.total_chunks = job.total_chunks;
		res.is_streaming = job.is_streaming;

		if (generation_epoch.load(std::memory_order_relaxed) != job.epoch) {
			res.cancelled = true;
		} else {
			res.samples = _generate_pcm_internal(job.text, job.speaker_id, job.speed, job.epoch, res.sample_rate, res.cancelled);
			if (!res.cancelled) {
				res.success = !res.samples.is_empty() && res.sample_rate > 0;
				if (!res.success) {
					res.error_message = "TTS generation produced no audio samples.";
				}
			}
		}

		{
			std::lock_guard<std::mutex> lock(result_mutex);
			result_queue.push(res);
		}
		pending_jobs.fetch_sub(1, std::memory_order_relaxed);
	}
}

void SherpaOnnxTTS::_drain_results() {
	std::queue<TTSJobResult> local;
	{
		std::lock_guard<std::mutex> lock(result_mutex);
		std::swap(local, result_queue);
	}

	SherpaOnnx *singleton = SherpaOnnx::get_singleton();
	while (!local.empty()) {
		TTSJobResult r = local.front();
		local.pop();

		if (r.cancelled || r.epoch != generation_epoch.load(std::memory_order_relaxed)) {
			continue;
		}

		if (r.is_streaming) {
			if (r.success && singleton) {
				Ref<AudioStreamWAV> wav = singleton->pcm_to_audio_stream_wav(r.samples, r.sample_rate);
				emit_signal("chunk_ready", r.request_id, r.chunk_index, r.total_chunks, wav);
			} else {
				emit_signal("generation_failed", r.request_id, r.error_message);
			}
			if (r.chunk_index + 1 >= r.total_chunks) {
				emit_signal("stream_completed", r.request_id);
			}
		} else {
			if (r.success && singleton) {
				Ref<AudioStreamWAV> wav = singleton->pcm_to_audio_stream_wav(r.samples, r.sample_rate);
				emit_signal("generation_completed", r.request_id, wav);
			} else {
				emit_signal("generation_failed", r.request_id, r.error_message);
			}
		}
	}
}

int64_t SherpaOnnxTTS::speak_async(const String &p_text) {
	if (!is_model_loaded() || p_text.strip_edges().is_empty()) {
		return -1;
	}
	_start_worker_thread();
	set_process_internal(true);

	int64_t req_id = next_request_id.fetch_add(1, std::memory_order_relaxed);
	TTSJob job;
	job.text = p_text;
	job.speaker_id = speaker_id;
	job.speed = speed;
	job.request_id = req_id;
	job.epoch = generation_epoch.load(std::memory_order_relaxed);
	job.chunk_index = 0;
	job.total_chunks = 1;
	job.is_streaming = false;

	pending_jobs.fetch_add(1, std::memory_order_relaxed);
	{
		std::lock_guard<std::mutex> lock(queue_mutex);
		job_queue.push(job);
	}
	work_condition.notify_one();
	emit_signal("generation_started", req_id);
	return req_id;
}

int64_t SherpaOnnxTTS::speak_streaming(const String &p_text) {
	if (!is_model_loaded() || p_text.strip_edges().is_empty()) {
		return -1;
	}
	PackedStringArray chunks = split_into_chunks(p_text);
	if (chunks.is_empty()) {
		return -1;
	}

	_start_worker_thread();
	set_process_internal(true);

	int64_t req_id = next_request_id.fetch_add(1, std::memory_order_relaxed);
	uint64_t epoch = generation_epoch.load(std::memory_order_relaxed);

	pending_jobs.fetch_add(chunks.size(), std::memory_order_relaxed);
	{
		std::lock_guard<std::mutex> lock(queue_mutex);
		for (int i = 0; i < chunks.size(); i++) {
			TTSJob job;
			job.text = chunks[i];
			job.speaker_id = speaker_id;
			job.speed = speed;
			job.request_id = req_id;
			job.epoch = epoch;
			job.chunk_index = i;
			job.total_chunks = chunks.size();
			job.is_streaming = true;
			job_queue.push(job);
		}
	}
	work_condition.notify_one();
	emit_signal("generation_started", req_id);
	return req_id;
}

void SherpaOnnxTTS::cancel_generation() {
	generation_epoch.fetch_add(1, std::memory_order_relaxed);
	int64_t last_id = next_request_id.load(std::memory_order_relaxed) - 1;
	{
		std::lock_guard<std::mutex> lock(queue_mutex);
		int dropped = (int)job_queue.size();
		while (!job_queue.empty()) {
			job_queue.pop();
		}
		if (dropped > 0) {
			pending_jobs.fetch_sub(dropped, std::memory_order_relaxed);
		}
	}
	{
		std::lock_guard<std::mutex> lock(result_mutex);
		while (!result_queue.empty()) {
			result_queue.pop();
		}
	}
	if (last_id > 0) {
		emit_signal("generation_cancelled", last_id);
	}
}

void SherpaOnnxTTS::set_speaker_id(int p_id) {
	speaker_id = MAX(0, p_id);
}

void SherpaOnnxTTS::set_speed(float p_speed) {
	speed = CLAMP(p_speed, 0.1f, 3.0f);
}

void SherpaOnnxTTS::set_num_threads(int p_threads) {
	num_threads = MAX(0, p_threads);
}

void SherpaOnnxTTS::set_provider(SherpaOnnx::Provider p_provider) {
	provider = p_provider;
}

void SherpaOnnxTTS::set_max_sentences(int p_count) {
	max_sentences = CLAMP(p_count, 1, 16);
}

int SherpaOnnxTTS::get_speaker_count() const {
	if (!is_model_loaded() || !SherpaOnnx::get_singleton()) {
		return 0;
	}
	return SherpaOnnx::get_singleton()->get_loader().fn_offline_tts_num_speakers(tts);
}

int SherpaOnnxTTS::get_sample_rate() const {
	if (!is_model_loaded() || !SherpaOnnx::get_singleton()) {
		return 0;
	}
	return SherpaOnnx::get_singleton()->get_loader().fn_offline_tts_sample_rate(tts);
}

void SherpaOnnxTTS::_bind_methods() {
	ClassDB::bind_method(D_METHOD("load_kokoro_model", "model", "voices", "tokens", "data_dir", "lexicon", "dict_dir", "lang"),
			&SherpaOnnxTTS::load_kokoro_model, DEFVAL(String()), DEFVAL(String()), DEFVAL(String()), DEFVAL(String()));
	ClassDB::bind_method(D_METHOD("load_vits_model", "model", "tokens", "data_dir", "lexicon", "dict_dir"),
			&SherpaOnnxTTS::load_vits_model, DEFVAL(String()), DEFVAL(String()), DEFVAL(String()));
	ClassDB::bind_method(D_METHOD("load_matcha_model", "acoustic_model", "vocoder", "tokens", "data_dir", "lexicon", "dict_dir"),
			&SherpaOnnxTTS::load_matcha_model, DEFVAL(String()), DEFVAL(String()), DEFVAL(String()));
	ClassDB::bind_method(D_METHOD("unload_model"), &SherpaOnnxTTS::unload_model);
	ClassDB::bind_method(D_METHOD("is_model_loaded"), &SherpaOnnxTTS::is_model_loaded);
	ClassDB::bind_method(D_METHOD("get_last_error"), &SherpaOnnxTTS::get_last_error);

	ClassDB::bind_method(D_METHOD("speak", "text"), &SherpaOnnxTTS::speak);
	ClassDB::bind_method(D_METHOD("speak_pcm", "text"), &SherpaOnnxTTS::speak_pcm);
	ClassDB::bind_method(D_METHOD("speak_async", "text"), &SherpaOnnxTTS::speak_async);
	ClassDB::bind_method(D_METHOD("speak_streaming", "text"), &SherpaOnnxTTS::speak_streaming);
	ClassDB::bind_method(D_METHOD("is_generating"), &SherpaOnnxTTS::is_generating);
	ClassDB::bind_method(D_METHOD("cancel_generation"), &SherpaOnnxTTS::cancel_generation);

	ClassDB::bind_static_method("SherpaOnnxTTS", D_METHOD("split_into_chunks", "text"), &SherpaOnnxTTS::split_into_chunks);
	ClassDB::bind_static_method("SherpaOnnxTTS", D_METHOD("get_optimal_thread_count"), &SherpaOnnxTTS::get_optimal_thread_count);

	ClassDB::bind_method(D_METHOD("get_speaker_count"), &SherpaOnnxTTS::get_speaker_count);
	ClassDB::bind_method(D_METHOD("get_sample_rate"), &SherpaOnnxTTS::get_sample_rate);

	ClassDB::bind_method(D_METHOD("set_speaker_id", "id"), &SherpaOnnxTTS::set_speaker_id);
	ClassDB::bind_method(D_METHOD("get_speaker_id"), &SherpaOnnxTTS::get_speaker_id);
	ClassDB::bind_method(D_METHOD("set_speed", "speed"), &SherpaOnnxTTS::set_speed);
	ClassDB::bind_method(D_METHOD("get_speed"), &SherpaOnnxTTS::get_speed);
	ClassDB::bind_method(D_METHOD("set_num_threads", "threads"), &SherpaOnnxTTS::set_num_threads);
	ClassDB::bind_method(D_METHOD("get_num_threads"), &SherpaOnnxTTS::get_num_threads);
	ClassDB::bind_method(D_METHOD("set_provider", "provider"), &SherpaOnnxTTS::set_provider);
	ClassDB::bind_method(D_METHOD("get_provider"), &SherpaOnnxTTS::get_provider);
	ClassDB::bind_method(D_METHOD("set_debug_mode", "enabled"), &SherpaOnnxTTS::set_debug_mode);
	ClassDB::bind_method(D_METHOD("get_debug_mode"), &SherpaOnnxTTS::get_debug_mode);
	ClassDB::bind_method(D_METHOD("set_max_sentences", "count"), &SherpaOnnxTTS::set_max_sentences);
	ClassDB::bind_method(D_METHOD("get_max_sentences"), &SherpaOnnxTTS::get_max_sentences);

	ADD_PROPERTY(PropertyInfo(Variant::INT, "speaker_id", PROPERTY_HINT_RANGE, "0,1024,1"), "set_speaker_id", "get_speaker_id");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "speed", PROPERTY_HINT_RANGE, "0.1,3.0,0.05"), "set_speed", "get_speed");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "num_threads", PROPERTY_HINT_RANGE, "0,32,1"), "set_num_threads", "get_num_threads");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "provider", PROPERTY_HINT_ENUM, "CPU,CUDA,CoreML,DirectML"), "set_provider", "get_provider");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "debug_mode"), "set_debug_mode", "get_debug_mode");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "max_sentences", PROPERTY_HINT_RANGE, "1,16,1"), "set_max_sentences", "get_max_sentences");

	ADD_SIGNAL(MethodInfo("model_loaded"));
	ADD_SIGNAL(MethodInfo("speech_generated", PropertyInfo(Variant::OBJECT, "audio", PROPERTY_HINT_RESOURCE_TYPE, "AudioStreamWAV")));
	ADD_SIGNAL(MethodInfo("generation_started", PropertyInfo(Variant::INT, "request_id")));
	ADD_SIGNAL(MethodInfo("generation_completed", PropertyInfo(Variant::INT, "request_id"), PropertyInfo(Variant::OBJECT, "audio", PROPERTY_HINT_RESOURCE_TYPE, "AudioStreamWAV")));
	ADD_SIGNAL(MethodInfo("generation_failed", PropertyInfo(Variant::INT, "request_id"), PropertyInfo(Variant::STRING, "error")));
	ADD_SIGNAL(MethodInfo("generation_cancelled", PropertyInfo(Variant::INT, "request_id")));
	ADD_SIGNAL(MethodInfo("chunk_ready",
			PropertyInfo(Variant::INT, "request_id"),
			PropertyInfo(Variant::INT, "chunk_index"),
			PropertyInfo(Variant::INT, "total_chunks"),
			PropertyInfo(Variant::OBJECT, "audio", PROPERTY_HINT_RESOURCE_TYPE, "AudioStreamWAV")));
	ADD_SIGNAL(MethodInfo("stream_completed", PropertyInfo(Variant::INT, "request_id")));
}
