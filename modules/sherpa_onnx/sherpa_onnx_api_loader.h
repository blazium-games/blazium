/**************************************************************************/
/*  sherpa_onnx_api_loader.h                                              */
/**************************************************************************/
/*                         This file is part of:                          */
/*                             BLAZIUM ENGINE                             */
/*                          https://blazium.app                           */
/**************************************************************************/

#pragma once

#include "core/error/error_list.h"
#include "core/string/ustring.h"
#include "core/templates/vector.h"
#include "core/variant/dictionary.h"

#include <thirdparty/sherpa-onnx/include/sherpa-onnx/c-api/c-api.h>

#include <atomic>

class SherpaOnnxAPILoader {
public:
	// Version
	typedef const char *(*GetVersionStrFn)();

	// TTS
	typedef const SherpaOnnxOfflineTts *(*CreateOfflineTtsFn)(const SherpaOnnxOfflineTtsConfig *config);
	typedef void (*DestroyOfflineTtsFn)(const SherpaOnnxOfflineTts *tts);
	typedef int32_t (*OfflineTtsSampleRateFn)(const SherpaOnnxOfflineTts *tts);
	typedef int32_t (*OfflineTtsNumSpeakersFn)(const SherpaOnnxOfflineTts *tts);
	typedef const SherpaOnnxGeneratedAudio *(*OfflineTtsGenerateFn)(const SherpaOnnxOfflineTts *tts, const char *text, int32_t sid, float speed);
	typedef const SherpaOnnxGeneratedAudio *(*OfflineTtsGenerateWithCallbackWithArgFn)(const SherpaOnnxOfflineTts *tts, const char *text, int32_t sid, float speed, SherpaOnnxGeneratedAudioCallbackWithArg callback, void *arg);
	typedef void (*DestroyOfflineTtsGeneratedAudioFn)(const SherpaOnnxGeneratedAudio *p);

	// Offline ASR
	typedef const SherpaOnnxOfflineRecognizer *(*CreateOfflineRecognizerFn)(const SherpaOnnxOfflineRecognizerConfig *config);
	typedef void (*DestroyOfflineRecognizerFn)(const SherpaOnnxOfflineRecognizer *recognizer);
	typedef const SherpaOnnxOfflineStream *(*CreateOfflineStreamFn)(const SherpaOnnxOfflineRecognizer *recognizer);
	typedef void (*DestroyOfflineStreamFn)(const SherpaOnnxOfflineStream *stream);
	typedef void (*AcceptWaveformOfflineFn)(const SherpaOnnxOfflineStream *stream, int32_t sample_rate, const float *samples, int32_t n);
	typedef void (*DecodeOfflineStreamFn)(const SherpaOnnxOfflineRecognizer *recognizer, const SherpaOnnxOfflineStream *stream);
	typedef const SherpaOnnxOfflineRecognizerResult *(*GetOfflineStreamResultFn)(const SherpaOnnxOfflineStream *stream);
	typedef void (*DestroyOfflineRecognizerResultFn)(const SherpaOnnxOfflineRecognizerResult *r);

	// Online ASR
	typedef const SherpaOnnxOnlineRecognizer *(*CreateOnlineRecognizerFn)(const SherpaOnnxOnlineRecognizerConfig *config);
	typedef void (*DestroyOnlineRecognizerFn)(const SherpaOnnxOnlineRecognizer *recognizer);
	typedef const SherpaOnnxOnlineStream *(*CreateOnlineStreamFn)(const SherpaOnnxOnlineRecognizer *recognizer);
	typedef void (*DestroyOnlineStreamFn)(const SherpaOnnxOnlineStream *stream);
	typedef void (*OnlineStreamAcceptWaveformFn)(const SherpaOnnxOnlineStream *stream, int32_t sample_rate, const float *samples, int32_t n);
	typedef int32_t (*IsOnlineStreamReadyFn)(const SherpaOnnxOnlineRecognizer *recognizer, const SherpaOnnxOnlineStream *stream);
	typedef void (*DecodeOnlineStreamFn)(const SherpaOnnxOnlineRecognizer *recognizer, const SherpaOnnxOnlineStream *stream);
	typedef const SherpaOnnxOnlineRecognizerResult *(*GetOnlineStreamResultFn)(const SherpaOnnxOnlineRecognizer *recognizer, const SherpaOnnxOnlineStream *stream);
	typedef void (*DestroyOnlineRecognizerResultFn)(const SherpaOnnxOnlineRecognizerResult *r);
	typedef void (*OnlineStreamResetFn)(const SherpaOnnxOnlineRecognizer *recognizer, const SherpaOnnxOnlineStream *stream);
	typedef void (*OnlineStreamInputFinishedFn)(const SherpaOnnxOnlineStream *stream);
	typedef int32_t (*OnlineStreamIsEndpointFn)(const SherpaOnnxOnlineRecognizer *recognizer, const SherpaOnnxOnlineStream *stream);

	// VAD
	typedef const SherpaOnnxVoiceActivityDetector *(*CreateVoiceActivityDetectorFn)(const SherpaOnnxVadModelConfig *config, float buffer_size_in_seconds);
	typedef void (*DestroyVoiceActivityDetectorFn)(const SherpaOnnxVoiceActivityDetector *p);
	typedef void (*VoiceActivityDetectorAcceptWaveformFn)(const SherpaOnnxVoiceActivityDetector *p, const float *samples, int32_t n);
	typedef int32_t (*VoiceActivityDetectorEmptyFn)(const SherpaOnnxVoiceActivityDetector *p);
	typedef int32_t (*VoiceActivityDetectorDetectedFn)(const SherpaOnnxVoiceActivityDetector *p);
	typedef void (*VoiceActivityDetectorPopFn)(const SherpaOnnxVoiceActivityDetector *p);
	typedef void (*VoiceActivityDetectorClearFn)(const SherpaOnnxVoiceActivityDetector *p);
	typedef const SherpaOnnxSpeechSegment *(*VoiceActivityDetectorFrontFn)(const SherpaOnnxVoiceActivityDetector *p);
	typedef void (*DestroySpeechSegmentFn)(const SherpaOnnxSpeechSegment *p);
	typedef void (*VoiceActivityDetectorResetFn)(const SherpaOnnxVoiceActivityDetector *p);
	typedef void (*VoiceActivityDetectorFlushFn)(const SherpaOnnxVoiceActivityDetector *p);

	struct Capabilities {
		bool tts = false;
		bool offline_asr = false;
		bool online_asr = false;
		bool vad = false;
	};

	Error load(const String &p_path = String());
	Error unload();
	bool is_loaded() const { return loaded; }
	String get_loaded_path() const { return loaded_path; }
	String get_last_error() const { return last_error; }
	String get_version() const;
	Capabilities get_capabilities() const { return capabilities; }

	void retain_instance() { active_instances.fetch_add(1, std::memory_order_relaxed); }
	void release_instance() { active_instances.fetch_sub(1, std::memory_order_relaxed); }
	int get_active_instance_count() const { return active_instances.load(std::memory_order_relaxed); }

	// Static validation helpers (callable without loading the library)
	static Dictionary validate_runtime_dir(const String &p_dir = String(), bool p_check_sha256 = false);
	static bool validate_binary_header_for_host(const String &p_file_path, String &r_error);
	static bool validate_binary_header_for_platform(const String &p_file_path, const String &p_target_platform, String &r_error);
	static bool verify_sha256_manifest(const String &p_dir, const Vector<String> &p_files, Vector<String> &r_errors);
	static Vector<String> get_default_search_dirs();

	// Function pointers (public for direct use by module classes)
	GetVersionStrFn fn_get_version_str = nullptr;

	CreateOfflineTtsFn fn_create_offline_tts = nullptr;
	DestroyOfflineTtsFn fn_destroy_offline_tts = nullptr;
	OfflineTtsSampleRateFn fn_offline_tts_sample_rate = nullptr;
	OfflineTtsNumSpeakersFn fn_offline_tts_num_speakers = nullptr;
	OfflineTtsGenerateFn fn_offline_tts_generate = nullptr;
	OfflineTtsGenerateWithCallbackWithArgFn fn_offline_tts_generate_with_callback_with_arg = nullptr;
	DestroyOfflineTtsGeneratedAudioFn fn_destroy_offline_tts_generated_audio = nullptr;

	CreateOfflineRecognizerFn fn_create_offline_recognizer = nullptr;
	DestroyOfflineRecognizerFn fn_destroy_offline_recognizer = nullptr;
	CreateOfflineStreamFn fn_create_offline_stream = nullptr;
	DestroyOfflineStreamFn fn_destroy_offline_stream = nullptr;
	AcceptWaveformOfflineFn fn_accept_waveform_offline = nullptr;
	DecodeOfflineStreamFn fn_decode_offline_stream = nullptr;
	GetOfflineStreamResultFn fn_get_offline_stream_result = nullptr;
	DestroyOfflineRecognizerResultFn fn_destroy_offline_recognizer_result = nullptr;

	CreateOnlineRecognizerFn fn_create_online_recognizer = nullptr;
	DestroyOnlineRecognizerFn fn_destroy_online_recognizer = nullptr;
	CreateOnlineStreamFn fn_create_online_stream = nullptr;
	DestroyOnlineStreamFn fn_destroy_online_stream = nullptr;
	OnlineStreamAcceptWaveformFn fn_online_stream_accept_waveform = nullptr;
	IsOnlineStreamReadyFn fn_is_online_stream_ready = nullptr;
	DecodeOnlineStreamFn fn_decode_online_stream = nullptr;
	GetOnlineStreamResultFn fn_get_online_stream_result = nullptr;
	DestroyOnlineRecognizerResultFn fn_destroy_online_recognizer_result = nullptr;
	OnlineStreamResetFn fn_online_stream_reset = nullptr;
	OnlineStreamInputFinishedFn fn_online_stream_input_finished = nullptr;
	OnlineStreamIsEndpointFn fn_online_stream_is_endpoint = nullptr;

	CreateVoiceActivityDetectorFn fn_create_vad = nullptr;
	DestroyVoiceActivityDetectorFn fn_destroy_vad = nullptr;
	VoiceActivityDetectorAcceptWaveformFn fn_vad_accept_waveform = nullptr;
	VoiceActivityDetectorEmptyFn fn_vad_empty = nullptr;
	VoiceActivityDetectorDetectedFn fn_vad_detected = nullptr;
	VoiceActivityDetectorPopFn fn_vad_pop = nullptr;
	VoiceActivityDetectorClearFn fn_vad_clear = nullptr;
	VoiceActivityDetectorFrontFn fn_vad_front = nullptr;
	DestroySpeechSegmentFn fn_destroy_speech_segment = nullptr;
	VoiceActivityDetectorResetFn fn_vad_reset = nullptr;
	VoiceActivityDetectorFlushFn fn_vad_flush = nullptr;

private:
	void *primary_handle = nullptr;
	void *ort_handle = nullptr;
	bool loaded = false;
	String loaded_path;
	String last_error;
	Capabilities capabilities;
	std::atomic<int> active_instances{ 0 };

	void _clear_symbols();
	bool _load_symbol(const char *p_name, void *&r_symbol, bool p_optional = true);
	void _resolve_all_symbols();
	static String _resolve_path(const String &p_path);
	static String _primary_lib_name();
	static String _find_companion_ort_in_dir(const String &p_dir);
};
