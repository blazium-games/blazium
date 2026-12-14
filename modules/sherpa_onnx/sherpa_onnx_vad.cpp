/**************************************************************************/
/*  sherpa_onnx_vad.cpp                                                   */
/**************************************************************************/
/*                         This file is part of:                          */
/*                             BLAZIUM ENGINE                             */
/*                          https://blazium.app                           */
/**************************************************************************/

#include "sherpa_onnx_vad.h"

#include "core/config/project_settings.h"
#include "core/object/class_db.h"
#include "core/variant/array.h"

#include <cstring>

SherpaOnnxVAD::SherpaOnnxVAD() {
}

SherpaOnnxVAD::~SherpaOnnxVAD() {
	unload_model();
}

Error SherpaOnnxVAD::_ensure_runtime_ready() {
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
	if (!singleton->get_loader().get_capabilities().vad) {
		last_error = "Loaded SherpaOnnx runtime does not export required VAD symbols.";
		return ERR_UNAVAILABLE;
	}
	return OK;
}

Error SherpaOnnxVAD::load_silero_vad(const String &p_model_path, float p_threshold, float p_min_silence_duration, float p_min_speech_duration, int p_window_size, int p_sample_rate, float p_buffer_size_in_seconds) {
	unload_model();

	Error rt_err = _ensure_runtime_ready();
	if (rt_err != OK) {
		return rt_err;
	}

	Dictionary paths;
	paths["model"] = p_model_path;
	Dictionary check = SherpaOnnx::get_singleton()->validate_model_files(SherpaOnnx::MODEL_VAD_SILERO, paths);
	if (!bool(check["ok"])) {
		Array errs = check["errors"];
		last_error = errs.is_empty() ? "Silero VAD model validation failed." : String(errs[0]);
		return ERR_FILE_NOT_FOUND;
	}

	Dictionary rp = check["resolved_paths"];
	CharString model_cs = String(rp["model"]).utf8();

	SherpaOnnxVadModelConfig config;
	memset(&config, 0, sizeof(config));
	config.silero_vad.model = model_cs.get_data();
	config.silero_vad.threshold = p_threshold;
	config.silero_vad.min_silence_duration = p_min_silence_duration;
	config.silero_vad.min_speech_duration = p_min_speech_duration;
	config.silero_vad.window_size = p_window_size;
	config.silero_vad.max_speech_duration = 5.0f;
	config.sample_rate = p_sample_rate;
	config.num_threads = MAX(1, num_threads);
	config.provider = SherpaOnnx::provider_to_cstr(provider);
	config.debug = debug_mode ? 1 : 0;

	SherpaOnnxAPILoader &loader = SherpaOnnx::get_singleton()->get_loader();
	vad = loader.fn_create_vad(&config, p_buffer_size_in_seconds);
	if (!vad) {
		last_error = "SherpaOnnxCreateVoiceActivityDetector failed for Silero VAD.";
		return ERR_CANT_CREATE;
	}

	loader.retain_instance();
	last_error = String();
	return OK;
}

Error SherpaOnnxVAD::load_ten_vad(const String &p_model_path, float p_threshold, float p_min_silence_duration, float p_min_speech_duration, int p_window_size, int p_sample_rate, float p_buffer_size_in_seconds) {
	unload_model();

	Error rt_err = _ensure_runtime_ready();
	if (rt_err != OK) {
		return rt_err;
	}

	Dictionary paths;
	paths["model"] = p_model_path;
	Dictionary check = SherpaOnnx::get_singleton()->validate_model_files(SherpaOnnx::MODEL_VAD_TEN, paths);
	if (!bool(check["ok"])) {
		Array errs = check["errors"];
		last_error = errs.is_empty() ? "Ten VAD model validation failed." : String(errs[0]);
		return ERR_FILE_NOT_FOUND;
	}

	Dictionary rp = check["resolved_paths"];
	CharString model_cs = String(rp["model"]).utf8();

	SherpaOnnxVadModelConfig config;
	memset(&config, 0, sizeof(config));
	config.ten_vad.model = model_cs.get_data();
	config.ten_vad.threshold = p_threshold;
	config.ten_vad.min_silence_duration = p_min_silence_duration;
	config.ten_vad.min_speech_duration = p_min_speech_duration;
	config.ten_vad.window_size = p_window_size;
	config.ten_vad.max_speech_duration = 5.0f;
	config.sample_rate = p_sample_rate;
	config.num_threads = MAX(1, num_threads);
	config.provider = SherpaOnnx::provider_to_cstr(provider);
	config.debug = debug_mode ? 1 : 0;

	SherpaOnnxAPILoader &loader = SherpaOnnx::get_singleton()->get_loader();
	vad = loader.fn_create_vad(&config, p_buffer_size_in_seconds);
	if (!vad) {
		last_error = "SherpaOnnxCreateVoiceActivityDetector failed for Ten VAD.";
		return ERR_CANT_CREATE;
	}

	loader.retain_instance();
	last_error = String();
	return OK;
}

void SherpaOnnxVAD::unload_model() {
	if (vad) {
		SherpaOnnx *singleton = SherpaOnnx::get_singleton();
		if (singleton && singleton->get_loader().fn_destroy_vad) {
			singleton->get_loader().fn_destroy_vad(vad);
			singleton->get_loader().release_instance();
		}
		vad = nullptr;
	}
}

void SherpaOnnxVAD::accept_waveform(const PackedFloat32Array &p_samples) {
	if (!vad || p_samples.is_empty() || !SherpaOnnx::get_singleton()) {
		return;
	}
	SherpaOnnx::get_singleton()->get_loader().fn_vad_accept_waveform(vad, p_samples.ptr(), p_samples.size());
}

bool SherpaOnnxVAD::is_speech_detected() const {
	if (!vad || !SherpaOnnx::get_singleton()) {
		return false;
	}
	return SherpaOnnx::get_singleton()->get_loader().fn_vad_detected(vad) != 0;
}

bool SherpaOnnxVAD::is_empty() const {
	if (!vad || !SherpaOnnx::get_singleton()) {
		return true;
	}
	return SherpaOnnx::get_singleton()->get_loader().fn_vad_empty(vad) != 0;
}

Dictionary SherpaOnnxVAD::pop_segment() {
	Dictionary out;
	if (!vad || !SherpaOnnx::get_singleton()) {
		return out;
	}
	SherpaOnnxAPILoader &loader = SherpaOnnx::get_singleton()->get_loader();
	if (loader.fn_vad_empty(vad) != 0) {
		return out;
	}
	const SherpaOnnxSpeechSegment *seg = loader.fn_vad_front(vad);
	if (seg) {
		out["start"] = (int64_t)seg->start;
		PackedFloat32Array samples;
		if (seg->samples && seg->n > 0) {
			samples.resize(seg->n);
			memcpy(samples.ptrw(), seg->samples, (size_t)seg->n * sizeof(float));
		}
		out["samples"] = samples;
		loader.fn_destroy_speech_segment(seg);
	}
	loader.fn_vad_pop(vad);
	return out;
}

void SherpaOnnxVAD::flush() {
	if (!vad || !SherpaOnnx::get_singleton()) {
		return;
	}
	SherpaOnnx::get_singleton()->get_loader().fn_vad_flush(vad);
}

void SherpaOnnxVAD::reset() {
	if (!vad || !SherpaOnnx::get_singleton()) {
		return;
	}
	SherpaOnnx::get_singleton()->get_loader().fn_vad_reset(vad);
}

void SherpaOnnxVAD::clear() {
	if (!vad || !SherpaOnnx::get_singleton()) {
		return;
	}
	SherpaOnnx::get_singleton()->get_loader().fn_vad_clear(vad);
}

void SherpaOnnxVAD::set_num_threads(int p_threads) {
	num_threads = MAX(1, p_threads);
}

void SherpaOnnxVAD::_bind_methods() {
	ClassDB::bind_method(D_METHOD("load_silero_vad", "model_path", "threshold", "min_silence_duration", "min_speech_duration", "window_size", "sample_rate", "buffer_size_in_seconds"),
			&SherpaOnnxVAD::load_silero_vad, DEFVAL(0.5f), DEFVAL(0.5f), DEFVAL(0.25f), DEFVAL(512), DEFVAL(16000), DEFVAL(30.0f));
	ClassDB::bind_method(D_METHOD("load_ten_vad", "model_path", "threshold", "min_silence_duration", "min_speech_duration", "window_size", "sample_rate", "buffer_size_in_seconds"),
			&SherpaOnnxVAD::load_ten_vad, DEFVAL(0.5f), DEFVAL(0.5f), DEFVAL(0.25f), DEFVAL(256), DEFVAL(16000), DEFVAL(30.0f));
	ClassDB::bind_method(D_METHOD("unload_model"), &SherpaOnnxVAD::unload_model);
	ClassDB::bind_method(D_METHOD("is_model_loaded"), &SherpaOnnxVAD::is_model_loaded);
	ClassDB::bind_method(D_METHOD("get_last_error"), &SherpaOnnxVAD::get_last_error);

	ClassDB::bind_method(D_METHOD("accept_waveform", "samples"), &SherpaOnnxVAD::accept_waveform);
	ClassDB::bind_method(D_METHOD("is_speech_detected"), &SherpaOnnxVAD::is_speech_detected);
	ClassDB::bind_method(D_METHOD("is_empty"), &SherpaOnnxVAD::is_empty);
	ClassDB::bind_method(D_METHOD("pop_segment"), &SherpaOnnxVAD::pop_segment);
	ClassDB::bind_method(D_METHOD("flush"), &SherpaOnnxVAD::flush);
	ClassDB::bind_method(D_METHOD("reset"), &SherpaOnnxVAD::reset);
	ClassDB::bind_method(D_METHOD("clear"), &SherpaOnnxVAD::clear);

	ClassDB::bind_method(D_METHOD("set_num_threads", "threads"), &SherpaOnnxVAD::set_num_threads);
	ClassDB::bind_method(D_METHOD("get_num_threads"), &SherpaOnnxVAD::get_num_threads);
	ClassDB::bind_method(D_METHOD("set_provider", "provider"), &SherpaOnnxVAD::set_provider);
	ClassDB::bind_method(D_METHOD("get_provider"), &SherpaOnnxVAD::get_provider);
	ClassDB::bind_method(D_METHOD("set_debug_mode", "enabled"), &SherpaOnnxVAD::set_debug_mode);
	ClassDB::bind_method(D_METHOD("get_debug_mode"), &SherpaOnnxVAD::get_debug_mode);

	ADD_PROPERTY(PropertyInfo(Variant::INT, "num_threads", PROPERTY_HINT_RANGE, "1,16,1"), "set_num_threads", "get_num_threads");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "provider", PROPERTY_HINT_ENUM, "CPU,CUDA,CoreML,DirectML"), "set_provider", "get_provider");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "debug_mode"), "set_debug_mode", "get_debug_mode");
}
