/**************************************************************************/
/*  sherpa_onnx_asr.cpp                                                   */
/**************************************************************************/
/*                         This file is part of:                          */
/*                             BLAZIUM ENGINE                             */
/*                          https://blazium.app                           */
/**************************************************************************/

#include "sherpa_onnx_asr.h"

#include "sherpa_onnx_tts.h"

#include "core/config/project_settings.h"
#include "core/object/class_db.h"
#include "core/variant/array.h"

#include <cstring>

SherpaOnnxASR::SherpaOnnxASR() {
}

SherpaOnnxASR::~SherpaOnnxASR() {
	unload_model();
}

void SherpaOnnxASR::_notification(int p_what) {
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

Error SherpaOnnxASR::_ensure_runtime_ready(bool p_online) {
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
			last_error = "SherpaOnnx runtime library is not loaded.";
			return ERR_UNCONFIGURED;
		}
	}
	const SherpaOnnxAPILoader::Capabilities caps = singleton->get_loader().get_capabilities();
	if (p_online && !caps.online_asr) {
		last_error = "Loaded SherpaOnnx runtime does not export required Online ASR symbols.";
		return ERR_UNAVAILABLE;
	}
	if (!p_online && !caps.offline_asr) {
		last_error = "Loaded SherpaOnnx runtime does not export required Offline ASR symbols.";
		return ERR_UNAVAILABLE;
	}
	return OK;
}

Error SherpaOnnxASR::load_offline_whisper(const String &p_encoder, const String &p_decoder, const String &p_tokens, const String &p_language, const String &p_task) {
	unload_model();

	Error rt_err = _ensure_runtime_ready(false);
	if (rt_err != OK) {
		return rt_err;
	}

	Dictionary paths;
	paths["encoder"] = p_encoder;
	paths["decoder"] = p_decoder;
	paths["tokens"] = p_tokens;
	Dictionary check = SherpaOnnx::get_singleton()->validate_model_files(SherpaOnnx::MODEL_ASR_OFFLINE_WHISPER, paths);
	if (!bool(check["ok"])) {
		Array errs = check["errors"];
		last_error = errs.is_empty() ? "Whisper model validation failed." : String(errs[0]);
		return ERR_FILE_NOT_FOUND;
	}

	Dictionary rp = check["resolved_paths"];
	CharString encoder_cs = String(rp["encoder"]).utf8();
	CharString decoder_cs = String(rp["decoder"]).utf8();
	CharString tokens_cs = String(rp["tokens"]).utf8();
	CharString lang_cs = p_language.utf8();
	CharString task_cs = p_task.utf8();
	CharString dec_method_cs = decoding_method.utf8();

	SherpaOnnxOfflineRecognizerConfig config;
	memset(&config, 0, sizeof(config));
	config.feat_config.sample_rate = sample_rate;
	config.feat_config.feature_dim = 80;
	config.model_config.whisper.encoder = encoder_cs.get_data();
	config.model_config.whisper.decoder = decoder_cs.get_data();
	config.model_config.whisper.language = lang_cs.length() > 0 ? lang_cs.get_data() : "";
	config.model_config.whisper.task = task_cs.length() > 0 ? task_cs.get_data() : "transcribe";
	config.model_config.tokens = tokens_cs.get_data();
	config.model_config.num_threads = num_threads > 0 ? num_threads : SherpaOnnxTTS::get_optimal_thread_count();
	config.model_config.debug = debug_mode ? 1 : 0;
	config.model_config.provider = SherpaOnnx::provider_to_cstr(provider);
	config.decoding_method = dec_method_cs.get_data();

	SherpaOnnxAPILoader &loader = SherpaOnnx::get_singleton()->get_loader();
	offline_recognizer = loader.fn_create_offline_recognizer(&config);
	if (!offline_recognizer) {
		last_error = "SherpaOnnxCreateOfflineRecognizer failed for Whisper model.";
		return ERR_CANT_CREATE;
	}

	loader.retain_instance();
	last_error = String();
	return OK;
}

Error SherpaOnnxASR::load_offline_transducer(const String &p_encoder, const String &p_decoder, const String &p_joiner, const String &p_tokens) {
	unload_model();

	Error rt_err = _ensure_runtime_ready(false);
	if (rt_err != OK) {
		return rt_err;
	}

	Dictionary paths;
	paths["encoder"] = p_encoder;
	paths["decoder"] = p_decoder;
	paths["joiner"] = p_joiner;
	paths["tokens"] = p_tokens;
	Dictionary check = SherpaOnnx::get_singleton()->validate_model_files(SherpaOnnx::MODEL_ASR_OFFLINE_TRANSDUCER, paths);
	if (!bool(check["ok"])) {
		Array errs = check["errors"];
		last_error = errs.is_empty() ? "Transducer model validation failed." : String(errs[0]);
		return ERR_FILE_NOT_FOUND;
	}

	Dictionary rp = check["resolved_paths"];
	CharString encoder_cs = String(rp["encoder"]).utf8();
	CharString decoder_cs = String(rp["decoder"]).utf8();
	CharString joiner_cs = String(rp["joiner"]).utf8();
	CharString tokens_cs = String(rp["tokens"]).utf8();
	CharString dec_method_cs = decoding_method.utf8();

	SherpaOnnxOfflineRecognizerConfig config;
	memset(&config, 0, sizeof(config));
	config.feat_config.sample_rate = sample_rate;
	config.feat_config.feature_dim = 80;
	config.model_config.transducer.encoder = encoder_cs.get_data();
	config.model_config.transducer.decoder = decoder_cs.get_data();
	config.model_config.transducer.joiner = joiner_cs.get_data();
	config.model_config.tokens = tokens_cs.get_data();
	config.model_config.num_threads = num_threads > 0 ? num_threads : SherpaOnnxTTS::get_optimal_thread_count();
	config.model_config.debug = debug_mode ? 1 : 0;
	config.model_config.provider = SherpaOnnx::provider_to_cstr(provider);
	config.decoding_method = dec_method_cs.get_data();

	SherpaOnnxAPILoader &loader = SherpaOnnx::get_singleton()->get_loader();
	offline_recognizer = loader.fn_create_offline_recognizer(&config);
	if (!offline_recognizer) {
		last_error = "SherpaOnnxCreateOfflineRecognizer failed for Transducer model.";
		return ERR_CANT_CREATE;
	}

	loader.retain_instance();
	last_error = String();
	return OK;
}

Error SherpaOnnxASR::load_offline_sense_voice(const String &p_model, const String &p_tokens, const String &p_language, bool p_use_itn) {
	unload_model();

	Error rt_err = _ensure_runtime_ready(false);
	if (rt_err != OK) {
		return rt_err;
	}

	Dictionary paths;
	paths["model"] = p_model;
	paths["tokens"] = p_tokens;
	Dictionary check = SherpaOnnx::get_singleton()->validate_model_files(SherpaOnnx::MODEL_ASR_OFFLINE_SENSE_VOICE, paths);
	if (!bool(check["ok"])) {
		Array errs = check["errors"];
		last_error = errs.is_empty() ? "SenseVoice model validation failed." : String(errs[0]);
		return ERR_FILE_NOT_FOUND;
	}

	Dictionary rp = check["resolved_paths"];
	CharString model_cs = String(rp["model"]).utf8();
	CharString tokens_cs = String(rp["tokens"]).utf8();
	CharString lang_cs = p_language.utf8();
	CharString dec_method_cs = decoding_method.utf8();

	SherpaOnnxOfflineRecognizerConfig config;
	memset(&config, 0, sizeof(config));
	config.feat_config.sample_rate = sample_rate;
	config.feat_config.feature_dim = 80;
	config.model_config.sense_voice.model = model_cs.get_data();
	config.model_config.sense_voice.language = lang_cs.length() > 0 ? lang_cs.get_data() : "";
	config.model_config.sense_voice.use_itn = p_use_itn ? 1 : 0;
	config.model_config.tokens = tokens_cs.get_data();
	config.model_config.num_threads = num_threads > 0 ? num_threads : SherpaOnnxTTS::get_optimal_thread_count();
	config.model_config.debug = debug_mode ? 1 : 0;
	config.model_config.provider = SherpaOnnx::provider_to_cstr(provider);
	config.decoding_method = dec_method_cs.get_data();

	SherpaOnnxAPILoader &loader = SherpaOnnx::get_singleton()->get_loader();
	offline_recognizer = loader.fn_create_offline_recognizer(&config);
	if (!offline_recognizer) {
		last_error = "SherpaOnnxCreateOfflineRecognizer failed for SenseVoice model.";
		return ERR_CANT_CREATE;
	}

	loader.retain_instance();
	last_error = String();
	return OK;
}

Dictionary SherpaOnnxASR::_transcribe_internal(const PackedFloat32Array &p_samples, int p_sample_rate) {
	Dictionary out;
	out["text"] = String();
	if (!offline_recognizer || p_samples.is_empty() || !SherpaOnnx::get_singleton()) {
		return out;
	}

	SherpaOnnxAPILoader &loader = SherpaOnnx::get_singleton()->get_loader();
	const SherpaOnnxOfflineStream *stream = loader.fn_create_offline_stream(offline_recognizer);
	if (!stream) {
		return out;
	}

	loader.fn_accept_waveform_offline(stream, p_sample_rate, p_samples.ptr(), p_samples.size());
	loader.fn_decode_offline_stream(offline_recognizer, stream);
	const SherpaOnnxOfflineRecognizerResult *res = loader.fn_get_offline_stream_result(stream);
	if (res) {
		out["text"] = res->text ? String::utf8(res->text) : String();
		if (res->lang) {
			out["lang"] = String::utf8(res->lang);
		}
		if (res->emotion) {
			out["emotion"] = String::utf8(res->emotion);
		}
		if (res->event) {
			out["event"] = String::utf8(res->event);
		}
		loader.fn_destroy_offline_recognizer_result(res);
	}
	loader.fn_destroy_offline_stream(stream);
	return out;
}

Dictionary SherpaOnnxASR::transcribe(const PackedFloat32Array &p_samples, int p_sample_rate) {
	return _transcribe_internal(p_samples, p_sample_rate > 0 ? p_sample_rate : sample_rate);
}

Dictionary SherpaOnnxASR::transcribe_wav(const Ref<AudioStreamWAV> &p_stream) {
	if (p_stream.is_null() || !SherpaOnnx::get_singleton()) {
		Dictionary out;
		out["text"] = String();
		return out;
	}
	Dictionary pcm = SherpaOnnx::get_singleton()->audio_stream_wav_to_pcm(p_stream);
	PackedFloat32Array samples = pcm["samples"];
	int sr = pcm["sample_rate"];
	return transcribe(samples, sr);
}

void SherpaOnnxASR::_start_worker_thread() {
	if (thread_running.load(std::memory_order_relaxed)) {
		return;
	}
	should_exit.store(false, std::memory_order_relaxed);
	worker_thread = std::thread(&SherpaOnnxASR::_worker_loop, this);
	thread_running.store(true, std::memory_order_relaxed);
}

void SherpaOnnxASR::_stop_worker_thread() {
	if (!thread_running.load(std::memory_order_relaxed)) {
		return;
	}
	should_exit.store(true, std::memory_order_relaxed);
	asr_epoch.fetch_add(1, std::memory_order_relaxed);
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

void SherpaOnnxASR::_worker_loop() {
	while (!should_exit.load(std::memory_order_relaxed)) {
		ASRJob job;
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

		ASRJobResult r;
		r.request_id = job.request_id;
		r.epoch = job.epoch;
		if (asr_epoch.load(std::memory_order_relaxed) == job.epoch) {
			r.result = _transcribe_internal(job.samples, job.sample_rate);
			r.success = true;
		}
		{
			std::lock_guard<std::mutex> lock(result_mutex);
			result_queue.push(r);
		}
		pending_jobs.fetch_sub(1, std::memory_order_relaxed);
	}
}

void SherpaOnnxASR::_drain_results() {
	std::queue<ASRJobResult> local;
	{
		std::lock_guard<std::mutex> lock(result_mutex);
		std::swap(local, result_queue);
	}
	while (!local.empty()) {
		ASRJobResult r = local.front();
		local.pop();
		if (r.epoch != asr_epoch.load(std::memory_order_relaxed)) {
			continue;
		}
		if (r.success) {
			emit_signal("transcription_completed", r.request_id, r.result);
		} else {
			emit_signal("transcription_failed", r.request_id, r.error_message);
		}
	}
}

int64_t SherpaOnnxASR::transcribe_async(const PackedFloat32Array &p_samples, int p_sample_rate) {
	if (!offline_recognizer || p_samples.is_empty()) {
		return -1;
	}
	_start_worker_thread();
	set_process_internal(true);

	int64_t req_id = next_request_id.fetch_add(1, std::memory_order_relaxed);
	ASRJob job;
	job.samples = p_samples;
	job.sample_rate = p_sample_rate > 0 ? p_sample_rate : sample_rate;
	job.request_id = req_id;
	job.epoch = asr_epoch.load(std::memory_order_relaxed);

	pending_jobs.fetch_add(1, std::memory_order_relaxed);
	{
		std::lock_guard<std::mutex> lock(queue_mutex);
		job_queue.push(job);
	}
	work_condition.notify_one();
	return req_id;
}

void SherpaOnnxASR::cancel_transcription() {
	asr_epoch.fetch_add(1, std::memory_order_relaxed);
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
}

Error SherpaOnnxASR::load_online_transducer(const String &p_encoder, const String &p_decoder, const String &p_joiner, const String &p_tokens, bool p_enable_endpoint) {
	unload_model();

	Error rt_err = _ensure_runtime_ready(true);
	if (rt_err != OK) {
		return rt_err;
	}

	Dictionary paths;
	paths["encoder"] = p_encoder;
	paths["decoder"] = p_decoder;
	paths["joiner"] = p_joiner;
	paths["tokens"] = p_tokens;
	Dictionary check = SherpaOnnx::get_singleton()->validate_model_files(SherpaOnnx::MODEL_ASR_ONLINE_TRANSDUCER, paths);
	if (!bool(check["ok"])) {
		Array errs = check["errors"];
		last_error = errs.is_empty() ? "Online transducer model validation failed." : String(errs[0]);
		return ERR_FILE_NOT_FOUND;
	}

	Dictionary rp = check["resolved_paths"];
	CharString encoder_cs = String(rp["encoder"]).utf8();
	CharString decoder_cs = String(rp["decoder"]).utf8();
	CharString joiner_cs = String(rp["joiner"]).utf8();
	CharString tokens_cs = String(rp["tokens"]).utf8();
	CharString dec_method_cs = decoding_method.utf8();

	SherpaOnnxOnlineRecognizerConfig config;
	memset(&config, 0, sizeof(config));
	config.feat_config.sample_rate = sample_rate;
	config.feat_config.feature_dim = 80;
	config.model_config.transducer.encoder = encoder_cs.get_data();
	config.model_config.transducer.decoder = decoder_cs.get_data();
	config.model_config.transducer.joiner = joiner_cs.get_data();
	config.model_config.tokens = tokens_cs.get_data();
	config.model_config.num_threads = num_threads > 0 ? num_threads : SherpaOnnxTTS::get_optimal_thread_count();
	config.model_config.debug = debug_mode ? 1 : 0;
	config.model_config.provider = SherpaOnnx::provider_to_cstr(provider);
	config.decoding_method = dec_method_cs.get_data();
	config.enable_endpoint = p_enable_endpoint ? 1 : 0;
	config.rule1_min_trailing_silence = 2.4f;
	config.rule2_min_trailing_silence = 1.2f;
	config.rule3_min_utterance_length = 20.0f;

	SherpaOnnxAPILoader &loader = SherpaOnnx::get_singleton()->get_loader();
	online_recognizer = loader.fn_create_online_recognizer(&config);
	if (!online_recognizer) {
		last_error = "SherpaOnnxCreateOnlineRecognizer failed.";
		return ERR_CANT_CREATE;
	}

	loader.retain_instance();
	last_error = String();
	return create_stream();
}

Error SherpaOnnxASR::create_stream() {
	if (!online_recognizer || !SherpaOnnx::get_singleton()) {
		return ERR_UNCONFIGURED;
	}
	SherpaOnnxAPILoader &loader = SherpaOnnx::get_singleton()->get_loader();
	if (online_stream) {
		loader.fn_destroy_online_stream(online_stream);
		online_stream = nullptr;
	}
	online_stream = loader.fn_create_online_stream(online_recognizer);
	return online_stream ? OK : ERR_CANT_CREATE;
}

void SherpaOnnxASR::accept_waveform(const PackedFloat32Array &p_samples, int p_sample_rate) {
	if (!online_stream || p_samples.is_empty() || !SherpaOnnx::get_singleton()) {
		return;
	}
	SherpaOnnx::get_singleton()->get_loader().fn_online_stream_accept_waveform(
			online_stream, p_sample_rate > 0 ? p_sample_rate : sample_rate, p_samples.ptr(), p_samples.size());
}

void SherpaOnnxASR::input_finished() {
	if (!online_stream || !SherpaOnnx::get_singleton()) {
		return;
	}
	SherpaOnnx::get_singleton()->get_loader().fn_online_stream_input_finished(online_stream);
}

bool SherpaOnnxASR::is_ready() const {
	if (!online_recognizer || !online_stream || !SherpaOnnx::get_singleton()) {
		return false;
	}
	return SherpaOnnx::get_singleton()->get_loader().fn_is_online_stream_ready(online_recognizer, online_stream) != 0;
}

void SherpaOnnxASR::decode() {
	if (!online_recognizer || !online_stream || !SherpaOnnx::get_singleton()) {
		return;
	}
	SherpaOnnx::get_singleton()->get_loader().fn_decode_online_stream(online_recognizer, online_stream);
}

Dictionary SherpaOnnxASR::get_result() const {
	Dictionary out;
	out["text"] = String();
	if (!online_recognizer || !online_stream || !SherpaOnnx::get_singleton()) {
		return out;
	}
	SherpaOnnxAPILoader &loader = SherpaOnnx::get_singleton()->get_loader();
	const SherpaOnnxOnlineRecognizerResult *res = loader.fn_get_online_stream_result(online_recognizer, online_stream);
	if (res) {
		out["text"] = res->text ? String::utf8(res->text) : String();
		loader.fn_destroy_online_recognizer_result(res);
	}
	return out;
}

bool SherpaOnnxASR::is_endpoint() const {
	if (!online_recognizer || !online_stream || !SherpaOnnx::get_singleton()) {
		return false;
	}
	return SherpaOnnx::get_singleton()->get_loader().fn_online_stream_is_endpoint(online_recognizer, online_stream) != 0;
}

void SherpaOnnxASR::reset_stream() {
	if (!online_recognizer || !online_stream || !SherpaOnnx::get_singleton()) {
		return;
	}
	SherpaOnnx::get_singleton()->get_loader().fn_online_stream_reset(online_recognizer, online_stream);
}

void SherpaOnnxASR::unload_model() {
	_stop_worker_thread();
	set_process_internal(false);

	SherpaOnnx *singleton = SherpaOnnx::get_singleton();
	if (online_stream) {
		if (singleton && singleton->get_loader().fn_destroy_online_stream) {
			singleton->get_loader().fn_destroy_online_stream(online_stream);
		}
		online_stream = nullptr;
	}
	if (online_recognizer) {
		if (singleton && singleton->get_loader().fn_destroy_online_recognizer) {
			singleton->get_loader().fn_destroy_online_recognizer(online_recognizer);
			singleton->get_loader().release_instance();
		}
		online_recognizer = nullptr;
	}
	if (offline_recognizer) {
		if (singleton && singleton->get_loader().fn_destroy_offline_recognizer) {
			singleton->get_loader().fn_destroy_offline_recognizer(offline_recognizer);
			singleton->get_loader().release_instance();
		}
		offline_recognizer = nullptr;
	}
}

void SherpaOnnxASR::set_num_threads(int p_threads) {
	num_threads = MAX(0, p_threads);
}

void SherpaOnnxASR::set_sample_rate(int p_rate) {
	sample_rate = CLAMP(p_rate, 8000, 48000);
}

void SherpaOnnxASR::_bind_methods() {
	ClassDB::bind_method(D_METHOD("load_offline_whisper", "encoder", "decoder", "tokens", "language", "task"),
			&SherpaOnnxASR::load_offline_whisper, DEFVAL(String()), DEFVAL("transcribe"));
	ClassDB::bind_method(D_METHOD("load_offline_transducer", "encoder", "decoder", "joiner", "tokens"),
			&SherpaOnnxASR::load_offline_transducer);
	ClassDB::bind_method(D_METHOD("load_offline_sense_voice", "model", "tokens", "language", "use_itn"),
			&SherpaOnnxASR::load_offline_sense_voice, DEFVAL(String()), DEFVAL(true));
	ClassDB::bind_method(D_METHOD("transcribe", "samples", "sample_rate"), &SherpaOnnxASR::transcribe, DEFVAL(16000));
	ClassDB::bind_method(D_METHOD("transcribe_wav", "stream"), &SherpaOnnxASR::transcribe_wav);
	ClassDB::bind_method(D_METHOD("transcribe_async", "samples", "sample_rate"), &SherpaOnnxASR::transcribe_async, DEFVAL(16000));
	ClassDB::bind_method(D_METHOD("is_transcribing"), &SherpaOnnxASR::is_transcribing);
	ClassDB::bind_method(D_METHOD("cancel_transcription"), &SherpaOnnxASR::cancel_transcription);

	ClassDB::bind_method(D_METHOD("load_online_transducer", "encoder", "decoder", "joiner", "tokens", "enable_endpoint"),
			&SherpaOnnxASR::load_online_transducer, DEFVAL(true));
	ClassDB::bind_method(D_METHOD("create_stream"), &SherpaOnnxASR::create_stream);
	ClassDB::bind_method(D_METHOD("accept_waveform", "samples", "sample_rate"), &SherpaOnnxASR::accept_waveform, DEFVAL(16000));
	ClassDB::bind_method(D_METHOD("input_finished"), &SherpaOnnxASR::input_finished);
	ClassDB::bind_method(D_METHOD("is_ready"), &SherpaOnnxASR::is_ready);
	ClassDB::bind_method(D_METHOD("decode"), &SherpaOnnxASR::decode);
	ClassDB::bind_method(D_METHOD("get_result"), &SherpaOnnxASR::get_result);
	ClassDB::bind_method(D_METHOD("is_endpoint"), &SherpaOnnxASR::is_endpoint);
	ClassDB::bind_method(D_METHOD("reset_stream"), &SherpaOnnxASR::reset_stream);

	ClassDB::bind_method(D_METHOD("unload_model"), &SherpaOnnxASR::unload_model);
	ClassDB::bind_method(D_METHOD("is_offline_loaded"), &SherpaOnnxASR::is_offline_loaded);
	ClassDB::bind_method(D_METHOD("is_online_loaded"), &SherpaOnnxASR::is_online_loaded);
	ClassDB::bind_method(D_METHOD("get_last_error"), &SherpaOnnxASR::get_last_error);

	ClassDB::bind_method(D_METHOD("set_num_threads", "threads"), &SherpaOnnxASR::set_num_threads);
	ClassDB::bind_method(D_METHOD("get_num_threads"), &SherpaOnnxASR::get_num_threads);
	ClassDB::bind_method(D_METHOD("set_provider", "provider"), &SherpaOnnxASR::set_provider);
	ClassDB::bind_method(D_METHOD("get_provider"), &SherpaOnnxASR::get_provider);
	ClassDB::bind_method(D_METHOD("set_debug_mode", "enabled"), &SherpaOnnxASR::set_debug_mode);
	ClassDB::bind_method(D_METHOD("get_debug_mode"), &SherpaOnnxASR::get_debug_mode);
	ClassDB::bind_method(D_METHOD("set_sample_rate", "rate"), &SherpaOnnxASR::set_sample_rate);
	ClassDB::bind_method(D_METHOD("get_sample_rate"), &SherpaOnnxASR::get_sample_rate);
	ClassDB::bind_method(D_METHOD("set_decoding_method", "method"), &SherpaOnnxASR::set_decoding_method);
	ClassDB::bind_method(D_METHOD("get_decoding_method"), &SherpaOnnxASR::get_decoding_method);

	ADD_PROPERTY(PropertyInfo(Variant::INT, "num_threads", PROPERTY_HINT_RANGE, "0,32,1"), "set_num_threads", "get_num_threads");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "provider", PROPERTY_HINT_ENUM, "CPU,CUDA,CoreML,DirectML"), "set_provider", "get_provider");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "debug_mode"), "set_debug_mode", "get_debug_mode");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "sample_rate", PROPERTY_HINT_RANGE, "8000,48000,1000"), "set_sample_rate", "get_sample_rate");
	ADD_PROPERTY(PropertyInfo(Variant::STRING, "decoding_method"), "set_decoding_method", "get_decoding_method");

	ADD_SIGNAL(MethodInfo("transcription_completed", PropertyInfo(Variant::INT, "request_id"), PropertyInfo(Variant::DICTIONARY, "result")));
	ADD_SIGNAL(MethodInfo("transcription_failed", PropertyInfo(Variant::INT, "request_id"), PropertyInfo(Variant::STRING, "error")));
}
