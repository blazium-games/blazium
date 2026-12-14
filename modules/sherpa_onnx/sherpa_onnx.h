/**************************************************************************/
/*  sherpa_onnx.h                                                         */
/**************************************************************************/
/*                         This file is part of:                          */
/*                             BLAZIUM ENGINE                             */
/*                          https://blazium.app                           */
/**************************************************************************/

#pragma once

#include "sherpa_onnx_api_loader.h"

#include "core/object/object.h"
#include "core/variant/dictionary.h"
#include "core/variant/variant.h"
#include "scene/resources/audio/audio_stream_wav.h"

class SherpaOnnx : public Object {
	GDCLASS(SherpaOnnx, Object);

public:
	enum Provider {
		PROVIDER_CPU = 0,
		PROVIDER_CUDA = 1,
		PROVIDER_COREML = 2,
		PROVIDER_DIRECTML = 3,
	};

	enum ModelType {
		MODEL_TTS_KOKORO = 0,
		MODEL_TTS_VITS = 1,
		MODEL_TTS_MATCHA = 2,
		MODEL_TTS_KITTEN = 3,
		MODEL_ASR_OFFLINE_WHISPER = 4,
		MODEL_ASR_OFFLINE_TRANSDUCER = 5,
		MODEL_ASR_OFFLINE_PARAFORMER = 6,
		MODEL_ASR_OFFLINE_SENSE_VOICE = 7,
		MODEL_ASR_OFFLINE_MOONSHINE = 8,
		MODEL_ASR_ONLINE_TRANSDUCER = 9,
		MODEL_ASR_ONLINE_PARAFORMER = 10,
		MODEL_VAD_SILERO = 11,
		MODEL_VAD_TEN = 12,
	};

private:
	static SherpaOnnx *singleton;
	SherpaOnnxAPILoader loader;

protected:
	static void _bind_methods();

public:
	static SherpaOnnx *get_singleton() { return singleton; }
	SherpaOnnxAPILoader &get_loader() { return loader; }
	const SherpaOnnxAPILoader &get_loader() const { return loader; }

	static const char *provider_to_cstr(Provider p_provider);
	static String resolve_filesystem_path(const String &p_path);

	Error load_library(const String &p_path = String());
	Error unload_library();
	bool is_library_loaded() const;
	String get_version() const;
	String get_loaded_library_path() const;
	String get_last_error() const;

	Dictionary validate_runtime(const String &p_dir = String()) const;
	Dictionary validate_model_files(ModelType p_model_type, const Dictionary &p_paths) const;

	// Audio pipeline helpers
	Ref<AudioStreamWAV> pcm_to_audio_stream_wav(const PackedFloat32Array &p_samples, int p_sample_rate) const;
	Dictionary audio_stream_wav_to_pcm(const Ref<AudioStreamWAV> &p_stream) const;
	PackedFloat32Array audio_frames_to_mono_pcm(const PackedVector2Array &p_frames) const;
	PackedFloat32Array resample_pcm(const PackedFloat32Array &p_samples, int p_from_rate, int p_to_rate) const;

	SherpaOnnx();
	~SherpaOnnx();
};

VARIANT_ENUM_CAST(SherpaOnnx::Provider);
VARIANT_ENUM_CAST(SherpaOnnx::ModelType);
