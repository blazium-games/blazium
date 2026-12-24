/**************************************************************************/
/*  sherpa_onnx.cpp                                                       */
/**************************************************************************/
/*                         This file is part of:                          */
/*                             BLAZIUM ENGINE                             */
/*                          https://blazium.app                           */
/**************************************************************************/

#include "sherpa_onnx.h"

#include "core/config/project_settings.h"
#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "core/math/math_funcs.h"
#include "core/object/class_db.h"
#include "core/variant/array.h"

SherpaOnnx *SherpaOnnx::singleton = nullptr;

const char *SherpaOnnx::provider_to_cstr(Provider p_provider) {
	switch (p_provider) {
		case PROVIDER_CUDA:
			return "cuda";
		case PROVIDER_COREML:
			return "coreml";
		case PROVIDER_DIRECTML:
			return "directml";
		case PROVIDER_CPU:
		default:
			return "cpu";
	}
}

String SherpaOnnx::resolve_filesystem_path(const String &p_path) {
	if (p_path.is_empty()) {
		return String();
	}
	if ((p_path.begins_with("res://") || p_path.begins_with("user://")) && ProjectSettings::get_singleton()) {
		return ProjectSettings::get_singleton()->globalize_path(p_path);
	}
	return p_path;
}

SherpaOnnx::SherpaOnnx() {
	singleton = this;
}

SherpaOnnx::~SherpaOnnx() {
	loader.unload();
	if (singleton == this) {
		singleton = nullptr;
	}
}

Error SherpaOnnx::load_library(const String &p_path) {
	return loader.load(p_path);
}

Error SherpaOnnx::unload_library() {
	return loader.unload();
}

bool SherpaOnnx::is_library_loaded() const {
	return loader.is_loaded();
}

String SherpaOnnx::get_version() const {
	return loader.get_version();
}

String SherpaOnnx::get_loaded_library_path() const {
	return loader.get_loaded_path();
}

String SherpaOnnx::get_last_error() const {
	return loader.get_last_error();
}

Dictionary SherpaOnnx::validate_runtime(const String &p_dir) const {
	bool verify_sha = false;
	if (ProjectSettings::get_singleton() && ProjectSettings::get_singleton()->has_setting("sherpa_onnx/runtime/verify_sha256")) {
		verify_sha = ProjectSettings::get_singleton()->get("sherpa_onnx/runtime/verify_sha256");
	}
	Dictionary diag = SherpaOnnxAPILoader::validate_runtime_dir(p_dir, verify_sha);
	Dictionary caps;
	SherpaOnnxAPILoader::Capabilities c = loader.get_capabilities();
	caps["tts"] = c.tts;
	caps["offline_asr"] = c.offline_asr;
	caps["online_asr"] = c.online_asr;
	caps["vad"] = c.vad;
	diag["capabilities"] = caps;
	diag["loaded"] = loader.is_loaded();
	return diag;
}

Dictionary SherpaOnnx::validate_model_files(ModelType p_model_type, const Dictionary &p_paths) const {
	Dictionary result;
	Array errors;
	Array warnings;
	Dictionary resolved_paths;

	auto check_file = [&](const String &p_key, bool p_required) {
		String raw = p_paths.has(p_key) ? String(p_paths[p_key]) : String();
		if (raw.is_empty()) {
			if (p_required) {
				errors.push_back(vformat("Missing required model file key '%s'.", p_key));
			}
			return;
		}
		String fs_path = resolve_filesystem_path(raw);
		resolved_paths[p_key] = fs_path;

		Ref<DirAccess> fs_da = DirAccess::create(DirAccess::ACCESS_FILESYSTEM);
		bool exists_on_os = fs_da.is_valid() && fs_da->file_exists(fs_path);
		if (!exists_on_os) {
			if (raw.begins_with("res://") && FileAccess::exists(raw)) {
				errors.push_back(vformat("Model file '%s' (%s) exists only inside an exported .pck archive. Native SherpaOnnx requires files on the OS filesystem (e.g. user:// or next to the game executable).", p_key, raw));
			} else {
				errors.push_back(vformat("Model file '%s' not found on filesystem: %s", p_key, fs_path));
			}
			return;
		}
		Ref<FileAccess> fa = FileAccess::open(fs_path, FileAccess::READ);
		if (fa.is_null()) {
			errors.push_back(vformat("Model file '%s' cannot be opened for reading: %s", p_key, fs_path));
			return;
		}
		if (fa->get_length() == 0) {
			errors.push_back(vformat("Model file '%s' is empty (0 bytes): %s", p_key, fs_path));
		}
	};

	auto check_dir = [&](const String &p_key) {
		String raw = p_paths.has(p_key) ? String(p_paths[p_key]) : String();
		if (raw.is_empty()) {
			return;
		}
		String fs_path = resolve_filesystem_path(raw);
		resolved_paths[p_key] = fs_path;
		if (!DirAccess::exists(fs_path)) {
			errors.push_back(vformat("Model directory '%s' not found on filesystem: %s", p_key, fs_path));
		}
	};

	switch (p_model_type) {
		case MODEL_TTS_KOKORO:
		case MODEL_TTS_KITTEN:
			check_file("model", true);
			check_file("voices", true);
			check_file("tokens", true);
			check_dir("data_dir");
			check_file("lexicon", false);
			check_dir("dict_dir");
			break;
		case MODEL_TTS_VITS:
			check_file("model", true);
			check_file("tokens", true);
			check_dir("data_dir");
			check_file("lexicon", false);
			check_dir("dict_dir");
			break;
		case MODEL_TTS_MATCHA:
			check_file("acoustic_model", true);
			check_file("vocoder", true);
			check_file("tokens", true);
			check_dir("data_dir");
			check_file("lexicon", false);
			check_dir("dict_dir");
			break;
		case MODEL_ASR_OFFLINE_WHISPER:
			check_file("encoder", true);
			check_file("decoder", true);
			check_file("tokens", true);
			break;
		case MODEL_ASR_OFFLINE_TRANSDUCER:
		case MODEL_ASR_ONLINE_TRANSDUCER:
			check_file("encoder", true);
			check_file("decoder", true);
			check_file("joiner", true);
			check_file("tokens", true);
			break;
		case MODEL_ASR_OFFLINE_PARAFORMER:
		case MODEL_ASR_OFFLINE_SENSE_VOICE:
		case MODEL_ASR_OFFLINE_MOONSHINE:
		case MODEL_ASR_ONLINE_PARAFORMER:
			check_file("model", true);
			check_file("tokens", true);
			break;
		case MODEL_VAD_SILERO:
		case MODEL_VAD_TEN:
			check_file("model", true);
			break;
	}

	result["ok"] = errors.is_empty();
	result["errors"] = errors;
	result["warnings"] = warnings;
	result["resolved_paths"] = resolved_paths;
	return result;
}

Ref<AudioStreamWAV> SherpaOnnx::pcm_to_audio_stream_wav(const PackedFloat32Array &p_samples, int p_sample_rate) const {
	Ref<AudioStreamWAV> wav;
	if (p_samples.is_empty() || p_sample_rate <= 0) {
		return wav;
	}
	wav.instantiate();
	wav->set_format(AudioStreamWAV::FORMAT_16_BITS);
	wav->set_mix_rate(p_sample_rate);
	wav->set_stereo(false);

	const int count = p_samples.size();
	PackedByteArray pcm;
	pcm.resize(count * 2);
	int16_t *dst = reinterpret_cast<int16_t *>(pcm.ptrw());
	const float *src = p_samples.ptr();
	for (int i = 0; i < count; i++) {
		float clamped = CLAMP(src[i], -1.0f, 1.0f);
		dst[i] = (int16_t)Math::round(clamped * 32767.0f);
	}
	wav->set_data(pcm);
	return wav;
}

Dictionary SherpaOnnx::audio_stream_wav_to_pcm(const Ref<AudioStreamWAV> &p_stream) const {
	Dictionary out;
	PackedFloat32Array samples;
	if (p_stream.is_null()) {
		out["samples"] = samples;
		out["sample_rate"] = 0;
		return out;
	}

	const PackedByteArray data = p_stream->get_data();
	const int sample_rate = p_stream->get_mix_rate();
	const bool stereo = p_stream->is_stereo();
	const AudioStreamWAV::Format fmt = p_stream->get_format();

	if (fmt == AudioStreamWAV::FORMAT_16_BITS) {
		const int total_samples = data.size() / 2;
		const int16_t *src = reinterpret_cast<const int16_t *>(data.ptr());
		if (stereo) {
			const int frames = total_samples / 2;
			samples.resize(frames);
			float *dst = samples.ptrw();
			for (int i = 0; i < frames; i++) {
				float l = src[i * 2] / 32768.0f;
				float r = src[i * 2 + 1] / 32768.0f;
				dst[i] = 0.5f * (l + r);
			}
		} else {
			samples.resize(total_samples);
			float *dst = samples.ptrw();
			for (int i = 0; i < total_samples; i++) {
				dst[i] = src[i] / 32768.0f;
			}
		}
	} else if (fmt == AudioStreamWAV::FORMAT_8_BITS) {
		const int total_samples = data.size();
		const int8_t *src = reinterpret_cast<const int8_t *>(data.ptr());
		if (stereo) {
			const int frames = total_samples / 2;
			samples.resize(frames);
			float *dst = samples.ptrw();
			for (int i = 0; i < frames; i++) {
				float l = src[i * 2] / 128.0f;
				float r = src[i * 2 + 1] / 128.0f;
				dst[i] = 0.5f * (l + r);
			}
		} else {
			samples.resize(total_samples);
			float *dst = samples.ptrw();
			for (int i = 0; i < total_samples; i++) {
				dst[i] = src[i] / 128.0f;
			}
		}
	}

	out["samples"] = samples;
	out["sample_rate"] = sample_rate;
	return out;
}

PackedFloat32Array SherpaOnnx::audio_frames_to_mono_pcm(const PackedVector2Array &p_frames) const {
	PackedFloat32Array out;
	const int n = p_frames.size();
	out.resize(n);
	const Vector2 *src = p_frames.ptr();
	float *dst = out.ptrw();
	for (int i = 0; i < n; i++) {
		dst[i] = 0.5f * (src[i].x + src[i].y);
	}
	return out;
}

PackedFloat32Array SherpaOnnx::resample_pcm(const PackedFloat32Array &p_samples, int p_from_rate, int p_to_rate) const {
	if (p_samples.is_empty() || p_from_rate <= 0 || p_to_rate <= 0) {
		return PackedFloat32Array();
	}
	if (p_from_rate == p_to_rate) {
		return p_samples;
	}

	const int src_len = p_samples.size();
	const double ratio = (double)p_to_rate / (double)p_from_rate;
	const int dst_len = MAX(1, (int)Math::round(src_len * ratio));
	PackedFloat32Array out;
	out.resize(dst_len);
	const float *src = p_samples.ptr();
	float *dst = out.ptrw();

	for (int i = 0; i < dst_len; i++) {
		double src_pos = (double)i / ratio;
		int idx0 = (int)Math::floor(src_pos);
		int idx1 = MIN(idx0 + 1, src_len - 1);
		float frac = (float)(src_pos - idx0);
		if (idx0 >= src_len) {
			idx0 = src_len - 1;
		}
		dst[i] = src[idx0] * (1.0f - frac) + src[idx1] * frac;
	}
	return out;
}

void SherpaOnnx::_bind_methods() {
	ClassDB::bind_method(D_METHOD("load_library", "path"), &SherpaOnnx::load_library, DEFVAL(String()));
	ClassDB::bind_method(D_METHOD("unload_library"), &SherpaOnnx::unload_library);
	ClassDB::bind_method(D_METHOD("is_library_loaded"), &SherpaOnnx::is_library_loaded);
	ClassDB::bind_method(D_METHOD("get_version"), &SherpaOnnx::get_version);
	ClassDB::bind_method(D_METHOD("get_loaded_library_path"), &SherpaOnnx::get_loaded_library_path);
	ClassDB::bind_method(D_METHOD("get_last_error"), &SherpaOnnx::get_last_error);

	ClassDB::bind_method(D_METHOD("validate_runtime", "dir"), &SherpaOnnx::validate_runtime, DEFVAL(String()));
	ClassDB::bind_method(D_METHOD("validate_model_files", "model_type", "paths"), &SherpaOnnx::validate_model_files);

	ClassDB::bind_method(D_METHOD("pcm_to_audio_stream_wav", "samples", "sample_rate"), &SherpaOnnx::pcm_to_audio_stream_wav);
	ClassDB::bind_method(D_METHOD("audio_stream_wav_to_pcm", "stream"), &SherpaOnnx::audio_stream_wav_to_pcm);
	ClassDB::bind_method(D_METHOD("audio_frames_to_mono_pcm", "frames"), &SherpaOnnx::audio_frames_to_mono_pcm);
	ClassDB::bind_method(D_METHOD("resample_pcm", "samples", "from_rate", "to_rate"), &SherpaOnnx::resample_pcm);

	BIND_ENUM_CONSTANT(PROVIDER_CPU);
	BIND_ENUM_CONSTANT(PROVIDER_CUDA);
	BIND_ENUM_CONSTANT(PROVIDER_COREML);
	BIND_ENUM_CONSTANT(PROVIDER_DIRECTML);

	BIND_ENUM_CONSTANT(MODEL_TTS_KOKORO);
	BIND_ENUM_CONSTANT(MODEL_TTS_VITS);
	BIND_ENUM_CONSTANT(MODEL_TTS_MATCHA);
	BIND_ENUM_CONSTANT(MODEL_TTS_KITTEN);
	BIND_ENUM_CONSTANT(MODEL_ASR_OFFLINE_WHISPER);
	BIND_ENUM_CONSTANT(MODEL_ASR_OFFLINE_TRANSDUCER);
	BIND_ENUM_CONSTANT(MODEL_ASR_OFFLINE_PARAFORMER);
	BIND_ENUM_CONSTANT(MODEL_ASR_OFFLINE_SENSE_VOICE);
	BIND_ENUM_CONSTANT(MODEL_ASR_OFFLINE_MOONSHINE);
	BIND_ENUM_CONSTANT(MODEL_ASR_ONLINE_TRANSDUCER);
	BIND_ENUM_CONSTANT(MODEL_ASR_ONLINE_PARAFORMER);
	BIND_ENUM_CONSTANT(MODEL_VAD_SILERO);
	BIND_ENUM_CONSTANT(MODEL_VAD_TEN);
}
