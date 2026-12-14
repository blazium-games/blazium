/**************************************************************************/
/*  sherpa_onnx_api_loader.cpp                                            */
/**************************************************************************/
/*                         This file is part of:                          */
/*                             BLAZIUM ENGINE                             */
/*                          https://blazium.app                           */
/**************************************************************************/

#include "sherpa_onnx_api_loader.h"

#include "core/config/project_settings.h"
#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "core/os/os.h"
#include "core/variant/array.h"

namespace {

uint16_t read_u16_le(const uint8_t *p) {
	return (uint16_t)p[0] | ((uint16_t)p[1] << 8);
}

uint32_t read_u32_le(const uint8_t *p) {
	return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

String host_platform_id() {
#if defined(WINDOWS_ENABLED)
	return "windows";
#elif defined(MACOS_ENABLED)
	return "macos";
#elif defined(ANDROID_ENABLED)
	return "android";
#elif defined(IOS_ENABLED)
	return "ios";
#else
	return "linuxbsd";
#endif
}

bool check_pe_header(const PackedByteArray &p_buf, bool p_check_host_arch, String &r_error) {
	if (p_buf.size() < 64) {
		r_error = "File too small to be a valid PE/DLL binary.";
		return false;
	}
	const uint8_t *d = p_buf.ptr();
	if (d[0] != 'M' || d[1] != 'Z') {
		r_error = "Invalid PE header (missing MZ magic).";
		return false;
	}
	uint32_t pe_offset = read_u32_le(d + 0x3C);
	if ((int64_t)pe_offset + 6 > p_buf.size()) {
		r_error = "Corrupt PE header offset.";
		return false;
	}
	if (d[pe_offset] != 'P' || d[pe_offset + 1] != 'E' || d[pe_offset + 2] != 0 || d[pe_offset + 3] != 0) {
		r_error = "Invalid PE signature.";
		return false;
	}
	uint16_t machine = read_u16_le(d + pe_offset + 4);
	if (machine != 0x8664 && machine != 0xAA64 && machine != 0x014c) {
		r_error = vformat("Unsupported PE machine architecture: 0x%04x.", machine);
		return false;
	}
	if (p_check_host_arch) {
#if defined(__x86_64__) || defined(_M_X64)
		if (machine != 0x8664) {
			r_error = vformat("PE architecture mismatch: expected x86_64 (0x8664), found 0x%04x.", machine);
			return false;
		}
#elif defined(__aarch64__) || defined(_M_ARM64)
		if (machine != 0xAA64) {
			r_error = vformat("PE architecture mismatch: expected arm64 (0xAA64), found 0x%04x.", machine);
			return false;
		}
#elif defined(__i386__) || defined(_M_IX86)
		if (machine != 0x014c) {
			r_error = vformat("PE architecture mismatch: expected x86 (0x014c), found 0x%04x.", machine);
			return false;
		}
#endif
	}
	return true;
}

bool check_elf_header(const PackedByteArray &p_buf, bool p_check_host_arch, String &r_error) {
	if (p_buf.size() < 20) {
		r_error = "File too small to be a valid ELF shared library.";
		return false;
	}
	const uint8_t *d = p_buf.ptr();
	if (d[0] != 0x7F || d[1] != 'E' || d[2] != 'L' || d[3] != 'F') {
		r_error = "Invalid ELF header magic.";
		return false;
	}
	uint8_t elf_class = d[4]; // 1 = 32-bit, 2 = 64-bit
	uint16_t machine = read_u16_le(d + 18);
	if (p_check_host_arch) {
#if defined(__x86_64__) || defined(_M_X64)
		if (elf_class != 2 || machine != 62) {
			r_error = vformat("ELF architecture mismatch: expected 64-bit x86_64, found class=%d machine=%d.", elf_class, machine);
			return false;
		}
#elif defined(__aarch64__) || defined(_M_ARM64)
		if (elf_class != 2 || machine != 183) {
			r_error = vformat("ELF architecture mismatch: expected 64-bit aarch64, found class=%d machine=%d.", elf_class, machine);
			return false;
		}
#elif defined(__arm__)
		if (elf_class != 1 || machine != 40) {
			r_error = vformat("ELF architecture mismatch: expected 32-bit arm, found class=%d machine=%d.", elf_class, machine);
			return false;
		}
#elif defined(__i386__)
		if (elf_class != 1 || machine != 3) {
			r_error = vformat("ELF architecture mismatch: expected 32-bit x86, found class=%d machine=%d.", elf_class, machine);
			return false;
		}
#else
		(void)elf_class;
		(void)machine;
#endif
	}
	return true;
}

bool check_macho_header(const PackedByteArray &p_buf, String &r_error) {
	if (p_buf.size() < 4) {
		r_error = "File too small to be a valid Mach-O dylib.";
		return false;
	}
	const uint8_t *d = p_buf.ptr();
	uint32_t magic = read_u32_le(d);
	// MH_MAGIC_64 (0xfeedfacf), MH_CIGAM_64 (0xcffaedfe), FAT_MAGIC (0xcafebabe), FAT_CIGAM (0xbebafeca), FAT_MAGIC_64 (0xcafebabf), FAT_CIGAM_64 (0xbfbafeca)
	if (magic != 0xfeedfacf && magic != 0xcffaedfe && magic != 0xcafebabe && magic != 0xbebafeca && magic != 0xcafebabf && magic != 0xbfbafeca) {
		r_error = vformat("Invalid Mach-O header magic: 0x%08x.", magic);
		return false;
	}
	return true;
}

} // namespace

String SherpaOnnxAPILoader::_resolve_path(const String &p_path) {
	if (p_path.is_empty()) {
		return String();
	}
	if ((p_path.begins_with("res://") || p_path.begins_with("user://")) && ProjectSettings::get_singleton()) {
		return ProjectSettings::get_singleton()->globalize_path(p_path);
	}
	return p_path;
}

String SherpaOnnxAPILoader::_primary_lib_name() {
#if defined(WINDOWS_ENABLED)
	return "sherpa-onnx-c-api.dll";
#elif defined(MACOS_ENABLED) || defined(IOS_ENABLED)
	return "libsherpa-onnx-c-api.dylib";
#else
	return "libsherpa-onnx-c-api.so";
#endif
}

String SherpaOnnxAPILoader::_find_companion_ort_in_dir(const String &p_dir) {
	if (p_dir.is_empty() || !DirAccess::exists(p_dir)) {
		return String();
	}
#if defined(WINDOWS_ENABLED)
	String exact = p_dir.path_join("onnxruntime.dll");
	return FileAccess::exists(exact) ? exact : String();
#elif defined(MACOS_ENABLED) || defined(IOS_ENABLED)
	String exact = p_dir.path_join("libonnxruntime.dylib");
	if (FileAccess::exists(exact)) {
		return exact;
	}
	Ref<DirAccess> da = DirAccess::open(p_dir);
	if (da.is_valid()) {
		da->list_dir_begin();
		String f = da->get_next();
		while (!f.is_empty()) {
			if (!da->current_is_dir() && f.begins_with("libonnxruntime.") && f.ends_with(".dylib")) {
				da->list_dir_end();
				return p_dir.path_join(f);
			}
			f = da->get_next();
		}
		da->list_dir_end();
	}
	return String();
#else
	String exact = p_dir.path_join("libonnxruntime.so");
	if (FileAccess::exists(exact)) {
		return exact;
	}
	Ref<DirAccess> da = DirAccess::open(p_dir);
	if (da.is_valid()) {
		da->list_dir_begin();
		String f = da->get_next();
		while (!f.is_empty()) {
			if (!da->current_is_dir() && f.begins_with("libonnxruntime.so.")) {
				da->list_dir_end();
				return p_dir.path_join(f);
			}
			f = da->get_next();
		}
		da->list_dir_end();
	}
	return String();
#endif
}

Vector<String> SherpaOnnxAPILoader::get_default_search_dirs() {
	Vector<String> dirs;
	if (OS::get_singleton()) {
		String exe_dir = OS::get_singleton()->get_executable_path().get_base_dir();
		if (!exe_dir.is_empty()) {
			dirs.push_back(exe_dir);
		}
	}
	if (ProjectSettings::get_singleton()) {
		if (ProjectSettings::get_singleton()->has_setting("sherpa_onnx/runtime/bin_dir")) {
			String cfg = ProjectSettings::get_singleton()->get("sherpa_onnx/runtime/bin_dir");
			cfg = _resolve_path(cfg);
			if (!cfg.is_empty() && !dirs.has(cfg)) {
				dirs.push_back(cfg);
			}
		}
		String res_bin = _resolve_path("res://sherpa_onnx/bin");
		if (!res_bin.is_empty() && !dirs.has(res_bin)) {
			dirs.push_back(res_bin);
		}
		String user_bin = _resolve_path("user://sherpa_onnx/bin");
		if (!user_bin.is_empty() && !dirs.has(user_bin)) {
			dirs.push_back(user_bin);
		}
	}
	return dirs;
}

bool SherpaOnnxAPILoader::validate_binary_header_for_platform(const String &p_file_path, const String &p_target_platform, String &r_error) {
	if (!FileAccess::exists(p_file_path)) {
		r_error = vformat("Binary file does not exist: %s", p_file_path);
		return false;
	}
	Ref<FileAccess> fa = FileAccess::open(p_file_path, FileAccess::READ);
	if (fa.is_null()) {
		r_error = vformat("Cannot open binary file for reading: %s", p_file_path);
		return false;
	}
	uint64_t len = fa->get_length();
	if (len == 0) {
		r_error = vformat("Binary file is empty (0 bytes): %s", p_file_path);
		return false;
	}
	int64_t to_read = (int64_t)MIN(len, (uint64_t)4096);
	PackedByteArray buf = fa->get_buffer(to_read);
	const bool check_host = (p_target_platform == host_platform_id());

	if (p_target_platform == "windows") {
		return check_pe_header(buf, check_host, r_error);
	}
	if (p_target_platform == "macos" || p_target_platform == "ios") {
		return check_macho_header(buf, r_error);
	}
	return check_elf_header(buf, check_host, r_error);
}

bool SherpaOnnxAPILoader::validate_binary_header_for_host(const String &p_file_path, String &r_error) {
	return validate_binary_header_for_platform(p_file_path, host_platform_id(), r_error);
}

bool SherpaOnnxAPILoader::verify_sha256_manifest(const String &p_dir, const Vector<String> &p_files, Vector<String> &r_errors) {
	String manifest_path = p_dir.path_join("sherpa-onnx.sha256");
	if (!FileAccess::exists(manifest_path)) {
		r_errors.push_back(vformat("SHA-256 verification enabled but manifest not found: %s", manifest_path));
		return false;
	}
	String content = FileAccess::get_file_as_string(manifest_path);
	if (content.is_empty()) {
		r_errors.push_back(vformat("SHA-256 manifest is empty: %s", manifest_path));
		return false;
	}

	HashMap<String, String> expected;
	Vector<String> lines = content.split("\n");
	for (int i = 0; i < lines.size(); i++) {
		String line = lines[i].strip_edges();
		if (line.is_empty() || line.begins_with("#")) {
			continue;
		}
		int sp = line.find(" ");
		if (sp <= 0) {
			continue;
		}
		String hash = line.substr(0, sp).strip_edges().to_lower();
		String fname = line.substr(sp + 1).strip_edges();
		if (fname.begins_with("*")) {
			fname = fname.substr(1);
		}
		fname = fname.get_file();
		if (hash.length() == 64 && !fname.is_empty()) {
			expected[fname] = hash;
		}
	}

	bool all_ok = true;
	for (int i = 0; i < p_files.size(); i++) {
		String full_path = p_files[i];
		String fname = full_path.get_file();
		if (!expected.has(fname)) {
			r_errors.push_back(vformat("Missing SHA-256 entry in manifest for: %s", fname));
			all_ok = false;
			continue;
		}
		String actual = FileAccess::get_sha256(full_path).to_lower();
		if (actual != expected[fname]) {
			r_errors.push_back(vformat("SHA-256 mismatch for %s (expected %s, got %s).", fname, expected[fname], actual));
			all_ok = false;
		}
	}
	return all_ok;
}

Dictionary SherpaOnnxAPILoader::validate_runtime_dir(const String &p_dir, bool p_check_sha256) {
	Dictionary result;
	Array missing_files;
	Array arch_errors;
	Array warnings;
	Array errors;
	Array companion_libs;

	String resolved_dir = _resolve_path(p_dir);
	if (resolved_dir.is_empty()) {
		Vector<String> candidates = get_default_search_dirs();
		for (int i = 0; i < candidates.size(); i++) {
			if (FileAccess::exists(candidates[i].path_join(_primary_lib_name()))) {
				resolved_dir = candidates[i];
				break;
			}
		}
		if (resolved_dir.is_empty() && !candidates.is_empty()) {
			resolved_dir = candidates[0];
		}
	} else if (FileAccess::exists(resolved_dir) && !DirAccess::exists(resolved_dir)) {
		// Caller passed a file path instead of a directory.
		resolved_dir = resolved_dir.get_base_dir();
	}

	result["resolved_dir"] = resolved_dir;

	String primary_path = resolved_dir.is_empty() ? String() : resolved_dir.path_join(_primary_lib_name());
	result["primary_lib"] = primary_path;

	Vector<String> files_to_hash;

	if (primary_path.is_empty() || !FileAccess::exists(primary_path)) {
		missing_files.push_back(_primary_lib_name());
		errors.push_back(vformat("Primary library '%s' not found in '%s'.", _primary_lib_name(), resolved_dir));
	} else {
		files_to_hash.push_back(primary_path);
		String hdr_err;
		if (!validate_binary_header_for_host(primary_path, hdr_err)) {
			arch_errors.push_back(hdr_err);
			errors.push_back(hdr_err);
		}
	}

	String ort_path = _find_companion_ort_in_dir(resolved_dir);
	if (ort_path.is_empty()) {
#if defined(WINDOWS_ENABLED)
		String ort_name = "onnxruntime.dll";
#elif defined(MACOS_ENABLED) || defined(IOS_ENABLED)
		String ort_name = "libonnxruntime.dylib";
#else
		String ort_name = "libonnxruntime.so";
#endif
		missing_files.push_back(ort_name);
		errors.push_back(vformat("Required companion library '%s' not found next to '%s' in '%s'.", ort_name, _primary_lib_name(), resolved_dir));
	} else {
		companion_libs.push_back(ort_path);
		files_to_hash.push_back(ort_path);
		String hdr_err;
		if (!validate_binary_header_for_host(ort_path, hdr_err)) {
			arch_errors.push_back(hdr_err);
			errors.push_back(hdr_err);
		}
	}

#if defined(WINDOWS_ENABLED)
	const char *optional_win_libs[] = {
		"onnxruntime_providers_shared.dll",
		"onnxruntime_providers_cuda.dll",
		"onnxruntime_providers_dml.dll",
		nullptr,
	};
	for (int i = 0; optional_win_libs[i] != nullptr; i++) {
		String opt_path = resolved_dir.path_join(optional_win_libs[i]);
		if (FileAccess::exists(opt_path)) {
			companion_libs.push_back(opt_path);
		}
	}
#endif

	bool sha_ok = true;
	if (p_check_sha256 && !files_to_hash.is_empty()) {
		Vector<String> sha_errors;
		sha_ok = verify_sha256_manifest(resolved_dir, files_to_hash, sha_errors);
		for (int i = 0; i < sha_errors.size(); i++) {
			errors.push_back(sha_errors[i]);
		}
	}

	result["companion_libs"] = companion_libs;
	result["missing_files"] = missing_files;
	result["arch_errors"] = arch_errors;
	result["sha256_ok"] = sha_ok;
	result["warnings"] = warnings;
	result["errors"] = errors;
	result["ok"] = errors.is_empty();
	return result;
}

void SherpaOnnxAPILoader::_clear_symbols() {
	fn_get_version_str = nullptr;

	fn_create_offline_tts = nullptr;
	fn_destroy_offline_tts = nullptr;
	fn_offline_tts_sample_rate = nullptr;
	fn_offline_tts_num_speakers = nullptr;
	fn_offline_tts_generate = nullptr;
	fn_offline_tts_generate_with_callback_with_arg = nullptr;
	fn_destroy_offline_tts_generated_audio = nullptr;

	fn_create_offline_recognizer = nullptr;
	fn_destroy_offline_recognizer = nullptr;
	fn_create_offline_stream = nullptr;
	fn_destroy_offline_stream = nullptr;
	fn_accept_waveform_offline = nullptr;
	fn_decode_offline_stream = nullptr;
	fn_get_offline_stream_result = nullptr;
	fn_destroy_offline_recognizer_result = nullptr;

	fn_create_online_recognizer = nullptr;
	fn_destroy_online_recognizer = nullptr;
	fn_create_online_stream = nullptr;
	fn_destroy_online_stream = nullptr;
	fn_online_stream_accept_waveform = nullptr;
	fn_is_online_stream_ready = nullptr;
	fn_decode_online_stream = nullptr;
	fn_get_online_stream_result = nullptr;
	fn_destroy_online_recognizer_result = nullptr;
	fn_online_stream_reset = nullptr;
	fn_online_stream_input_finished = nullptr;
	fn_online_stream_is_endpoint = nullptr;

	fn_create_vad = nullptr;
	fn_destroy_vad = nullptr;
	fn_vad_accept_waveform = nullptr;
	fn_vad_empty = nullptr;
	fn_vad_detected = nullptr;
	fn_vad_pop = nullptr;
	fn_vad_clear = nullptr;
	fn_vad_front = nullptr;
	fn_destroy_speech_segment = nullptr;
	fn_vad_reset = nullptr;
	fn_vad_flush = nullptr;

	capabilities = Capabilities();
}

bool SherpaOnnxAPILoader::_load_symbol(const char *p_name, void *&r_symbol, bool p_optional) {
	r_symbol = nullptr;
	if (!primary_handle || !OS::get_singleton()) {
		return false;
	}
	Error err = OS::get_singleton()->get_dynamic_library_symbol_handle(primary_handle, p_name, r_symbol, p_optional);
	return err == OK && r_symbol != nullptr;
}

void SherpaOnnxAPILoader::_resolve_all_symbols() {
#ifdef SHERPA_ONNX_STATIC_LINK
	fn_get_version_str = &SherpaOnnxGetVersionStr;

	fn_create_offline_tts = &SherpaOnnxCreateOfflineTts;
	fn_destroy_offline_tts = &SherpaOnnxDestroyOfflineTts;
	fn_offline_tts_sample_rate = &SherpaOnnxOfflineTtsSampleRate;
	fn_offline_tts_num_speakers = &SherpaOnnxOfflineTtsNumSpeakers;
	fn_offline_tts_generate = &SherpaOnnxOfflineTtsGenerate;
	fn_offline_tts_generate_with_callback_with_arg = &SherpaOnnxOfflineTtsGenerateWithCallbackWithArg;
	fn_destroy_offline_tts_generated_audio = &SherpaOnnxDestroyOfflineTtsGeneratedAudio;

	fn_create_offline_recognizer = &SherpaOnnxCreateOfflineRecognizer;
	fn_destroy_offline_recognizer = &SherpaOnnxDestroyOfflineRecognizer;
	fn_create_offline_stream = &SherpaOnnxCreateOfflineStream;
	fn_destroy_offline_stream = &SherpaOnnxDestroyOfflineStream;
	fn_accept_waveform_offline = &SherpaOnnxAcceptWaveformOffline;
	fn_decode_offline_stream = &SherpaOnnxDecodeOfflineStream;
	fn_get_offline_stream_result = &SherpaOnnxGetOfflineStreamResult;
	fn_destroy_offline_recognizer_result = &SherpaOnnxDestroyOfflineRecognizerResult;

	fn_create_online_recognizer = &SherpaOnnxCreateOnlineRecognizer;
	fn_destroy_online_recognizer = &SherpaOnnxDestroyOnlineRecognizer;
	fn_create_online_stream = &SherpaOnnxCreateOnlineStream;
	fn_destroy_online_stream = &SherpaOnnxDestroyOnlineStream;
	fn_online_stream_accept_waveform = &SherpaOnnxOnlineStreamAcceptWaveform;
	fn_is_online_stream_ready = &SherpaOnnxIsOnlineStreamReady;
	fn_decode_online_stream = &SherpaOnnxDecodeOnlineStream;
	fn_get_online_stream_result = &SherpaOnnxGetOnlineStreamResult;
	fn_destroy_online_recognizer_result = &SherpaOnnxDestroyOnlineRecognizerResult;
	fn_online_stream_reset = &SherpaOnnxOnlineStreamReset;
	fn_online_stream_input_finished = &SherpaOnnxOnlineStreamInputFinished;
	fn_online_stream_is_endpoint = &SherpaOnnxOnlineStreamIsEndpoint;

	fn_create_vad = &SherpaOnnxCreateVoiceActivityDetector;
	fn_destroy_vad = &SherpaOnnxDestroyVoiceActivityDetector;
	fn_vad_accept_waveform = &SherpaOnnxVoiceActivityDetectorAcceptWaveform;
	fn_vad_empty = &SherpaOnnxVoiceActivityDetectorEmpty;
	fn_vad_detected = &SherpaOnnxVoiceActivityDetectorDetected;
	fn_vad_pop = &SherpaOnnxVoiceActivityDetectorPop;
	fn_vad_clear = &SherpaOnnxVoiceActivityDetectorClear;
	fn_vad_front = &SherpaOnnxVoiceActivityDetectorFront;
	fn_destroy_speech_segment = &SherpaOnnxDestroySpeechSegment;
	fn_vad_reset = &SherpaOnnxVoiceActivityDetectorReset;
	fn_vad_flush = &SherpaOnnxVoiceActivityDetectorFlush;
#else
	void *sym = nullptr;
	if (_load_symbol("SherpaOnnxGetVersionStr", sym)) {
		fn_get_version_str = (GetVersionStrFn)sym;
	}

	// TTS
	if (_load_symbol("SherpaOnnxCreateOfflineTts", sym)) {
		fn_create_offline_tts = (CreateOfflineTtsFn)sym;
	}
	if (_load_symbol("SherpaOnnxDestroyOfflineTts", sym)) {
		fn_destroy_offline_tts = (DestroyOfflineTtsFn)sym;
	}
	if (_load_symbol("SherpaOnnxOfflineTtsSampleRate", sym)) {
		fn_offline_tts_sample_rate = (OfflineTtsSampleRateFn)sym;
	}
	if (_load_symbol("SherpaOnnxOfflineTtsNumSpeakers", sym)) {
		fn_offline_tts_num_speakers = (OfflineTtsNumSpeakersFn)sym;
	}
	if (_load_symbol("SherpaOnnxOfflineTtsGenerate", sym)) {
		fn_offline_tts_generate = (OfflineTtsGenerateFn)sym;
	}
	if (_load_symbol("SherpaOnnxOfflineTtsGenerateWithCallbackWithArg", sym)) {
		fn_offline_tts_generate_with_callback_with_arg = (OfflineTtsGenerateWithCallbackWithArgFn)sym;
	}
	if (_load_symbol("SherpaOnnxDestroyOfflineTtsGeneratedAudio", sym)) {
		fn_destroy_offline_tts_generated_audio = (DestroyOfflineTtsGeneratedAudioFn)sym;
	}

	// Offline ASR
	if (_load_symbol("SherpaOnnxCreateOfflineRecognizer", sym)) {
		fn_create_offline_recognizer = (CreateOfflineRecognizerFn)sym;
	}
	if (_load_symbol("SherpaOnnxDestroyOfflineRecognizer", sym)) {
		fn_destroy_offline_recognizer = (DestroyOfflineRecognizerFn)sym;
	}
	if (_load_symbol("SherpaOnnxCreateOfflineStream", sym)) {
		fn_create_offline_stream = (CreateOfflineStreamFn)sym;
	}
	if (_load_symbol("SherpaOnnxDestroyOfflineStream", sym)) {
		fn_destroy_offline_stream = (DestroyOfflineStreamFn)sym;
	}
	if (_load_symbol("SherpaOnnxAcceptWaveformOffline", sym)) {
		fn_accept_waveform_offline = (AcceptWaveformOfflineFn)sym;
	}
	if (_load_symbol("SherpaOnnxDecodeOfflineStream", sym)) {
		fn_decode_offline_stream = (DecodeOfflineStreamFn)sym;
	}
	if (_load_symbol("SherpaOnnxGetOfflineStreamResult", sym)) {
		fn_get_offline_stream_result = (GetOfflineStreamResultFn)sym;
	}
	if (_load_symbol("SherpaOnnxDestroyOfflineRecognizerResult", sym)) {
		fn_destroy_offline_recognizer_result = (DestroyOfflineRecognizerResultFn)sym;
	}

	// Online ASR
	if (_load_symbol("SherpaOnnxCreateOnlineRecognizer", sym)) {
		fn_create_online_recognizer = (CreateOnlineRecognizerFn)sym;
	}
	if (_load_symbol("SherpaOnnxDestroyOnlineRecognizer", sym)) {
		fn_destroy_online_recognizer = (DestroyOnlineRecognizerFn)sym;
	}
	if (_load_symbol("SherpaOnnxCreateOnlineStream", sym)) {
		fn_create_online_stream = (CreateOnlineStreamFn)sym;
	}
	if (_load_symbol("SherpaOnnxDestroyOnlineStream", sym)) {
		fn_destroy_online_stream = (DestroyOnlineStreamFn)sym;
	}
	if (_load_symbol("SherpaOnnxOnlineStreamAcceptWaveform", sym)) {
		fn_online_stream_accept_waveform = (OnlineStreamAcceptWaveformFn)sym;
	}
	if (_load_symbol("SherpaOnnxIsOnlineStreamReady", sym)) {
		fn_is_online_stream_ready = (IsOnlineStreamReadyFn)sym;
	}
	if (_load_symbol("SherpaOnnxDecodeOnlineStream", sym)) {
		fn_decode_online_stream = (DecodeOnlineStreamFn)sym;
	}
	if (_load_symbol("SherpaOnnxGetOnlineStreamResult", sym)) {
		fn_get_online_stream_result = (GetOnlineStreamResultFn)sym;
	}
	if (_load_symbol("SherpaOnnxDestroyOnlineRecognizerResult", sym)) {
		fn_destroy_online_recognizer_result = (DestroyOnlineRecognizerResultFn)sym;
	}
	if (_load_symbol("SherpaOnnxOnlineStreamReset", sym)) {
		fn_online_stream_reset = (OnlineStreamResetFn)sym;
	}
	if (_load_symbol("SherpaOnnxOnlineStreamInputFinished", sym)) {
		fn_online_stream_input_finished = (OnlineStreamInputFinishedFn)sym;
	}
	if (_load_symbol("SherpaOnnxOnlineStreamIsEndpoint", sym)) {
		fn_online_stream_is_endpoint = (OnlineStreamIsEndpointFn)sym;
	}

	// VAD
	if (_load_symbol("SherpaOnnxCreateVoiceActivityDetector", sym)) {
		fn_create_vad = (CreateVoiceActivityDetectorFn)sym;
	}
	if (_load_symbol("SherpaOnnxDestroyVoiceActivityDetector", sym)) {
		fn_destroy_vad = (DestroyVoiceActivityDetectorFn)sym;
	}
	if (_load_symbol("SherpaOnnxVoiceActivityDetectorAcceptWaveform", sym)) {
		fn_vad_accept_waveform = (VoiceActivityDetectorAcceptWaveformFn)sym;
	}
	if (_load_symbol("SherpaOnnxVoiceActivityDetectorEmpty", sym)) {
		fn_vad_empty = (VoiceActivityDetectorEmptyFn)sym;
	}
	if (_load_symbol("SherpaOnnxVoiceActivityDetectorDetected", sym)) {
		fn_vad_detected = (VoiceActivityDetectorDetectedFn)sym;
	}
	if (_load_symbol("SherpaOnnxVoiceActivityDetectorPop", sym)) {
		fn_vad_pop = (VoiceActivityDetectorPopFn)sym;
	}
	if (_load_symbol("SherpaOnnxVoiceActivityDetectorClear", sym)) {
		fn_vad_clear = (VoiceActivityDetectorClearFn)sym;
	}
	if (_load_symbol("SherpaOnnxVoiceActivityDetectorFront", sym)) {
		fn_vad_front = (VoiceActivityDetectorFrontFn)sym;
	}
	if (_load_symbol("SherpaOnnxDestroySpeechSegment", sym)) {
		fn_destroy_speech_segment = (DestroySpeechSegmentFn)sym;
	}
	if (_load_symbol("SherpaOnnxVoiceActivityDetectorReset", sym)) {
		fn_vad_reset = (VoiceActivityDetectorResetFn)sym;
	}
	if (_load_symbol("SherpaOnnxVoiceActivityDetectorFlush", sym)) {
		fn_vad_flush = (VoiceActivityDetectorFlushFn)sym;
	}
#endif

	capabilities.tts = fn_create_offline_tts && fn_destroy_offline_tts && fn_offline_tts_sample_rate && fn_offline_tts_num_speakers && fn_offline_tts_generate && fn_destroy_offline_tts_generated_audio;
	capabilities.offline_asr = fn_create_offline_recognizer && fn_destroy_offline_recognizer && fn_create_offline_stream && fn_destroy_offline_stream && fn_accept_waveform_offline && fn_decode_offline_stream && fn_get_offline_stream_result && fn_destroy_offline_recognizer_result;
	capabilities.online_asr = fn_create_online_recognizer && fn_destroy_online_recognizer && fn_create_online_stream && fn_destroy_online_stream && fn_online_stream_accept_waveform && fn_is_online_stream_ready && fn_decode_online_stream && fn_get_online_stream_result && fn_destroy_online_recognizer_result && fn_online_stream_reset && fn_online_stream_input_finished && fn_online_stream_is_endpoint;
	capabilities.vad = fn_create_vad && fn_destroy_vad && fn_vad_accept_waveform && fn_vad_empty && fn_vad_detected && fn_vad_pop && fn_vad_clear && fn_vad_front && fn_destroy_speech_segment && fn_vad_reset && fn_vad_flush;
}

Error SherpaOnnxAPILoader::load(const String &p_path) {
	if (loaded) {
		return OK;
	}
	last_error = String();

#ifdef SHERPA_ONNX_STATIC_LINK
	_resolve_all_symbols();
	loaded = true;
	loaded_path = "<static>";
	return OK;
#else
	if (!OS::get_singleton()) {
		last_error = "OS singleton is not available.";
		return ERR_UNAVAILABLE;
	}

	bool verify_sha = false;
	if (ProjectSettings::get_singleton() && ProjectSettings::get_singleton()->has_setting("sherpa_onnx/runtime/verify_sha256")) {
		verify_sha = ProjectSettings::get_singleton()->get("sherpa_onnx/runtime/verify_sha256");
	}

	String target_dir;
	String target_file;
	if (!p_path.is_empty()) {
		String resolved = _resolve_path(p_path);
		if (DirAccess::exists(resolved)) {
			target_dir = resolved;
			target_file = resolved.path_join(_primary_lib_name());
		} else {
			target_file = resolved;
			target_dir = resolved.get_base_dir();
		}
	} else {
		Vector<String> dirs = get_default_search_dirs();
		for (int i = 0; i < dirs.size(); i++) {
			String candidate = dirs[i].path_join(_primary_lib_name());
			if (FileAccess::exists(candidate)) {
				target_dir = dirs[i];
				target_file = candidate;
				break;
			}
		}
	}

	if (target_file.is_empty() || !FileAccess::exists(target_file)) {
		last_error = vformat("Could not locate '%s' next to the executable or in configured search directories.", _primary_lib_name());
		return ERR_FILE_NOT_FOUND;
	}

	Dictionary diag = validate_runtime_dir(target_dir, verify_sha);
	if (!bool(diag["ok"])) {
		Array errs = diag["errors"];
		String combined;
		for (int i = 0; i < errs.size(); i++) {
			if (i > 0) {
				combined += " ";
			}
			combined += String(errs[i]);
		}
		last_error = combined;
		return ERR_CANT_OPEN;
	}

	// Pre-open companion onnxruntime so dependent symbol resolution succeeds from any directory.
	String ort_path = _find_companion_ort_in_dir(target_dir);
	if (!ort_path.is_empty()) {
		OS::GDExtensionData ort_data;
		ort_data.also_set_library_path = true;
		Error ort_err = OS::get_singleton()->open_dynamic_library(ort_path, ort_handle, &ort_data);
		if (ort_err != OK) {
			ort_handle = nullptr;
			last_error = vformat("Failed to open companion onnxruntime library '%s' (error %d).", ort_path, (int)ort_err);
			return ERR_CANT_OPEN;
		}
	}

	OS::GDExtensionData data;
	data.also_set_library_path = true;
	String resolved_out;
	data.r_resolved_path = &resolved_out;
	Error err = OS::get_singleton()->open_dynamic_library(target_file, primary_handle, &data);
	if (err != OK || !primary_handle) {
		if (ort_handle) {
			OS::get_singleton()->close_dynamic_library(ort_handle);
			ort_handle = nullptr;
		}
		primary_handle = nullptr;
		last_error = vformat("Failed to open '%s' (error %d).", target_file, (int)err);
		return ERR_CANT_OPEN;
	}

	_resolve_all_symbols();
	if (!capabilities.tts && !capabilities.offline_asr && !capabilities.online_asr && !capabilities.vad) {
		unload();
		last_error = vformat("Loaded '%s' but no expected SherpaOnnx C API symbols were found.", target_file);
		return ERR_INVALID_DATA;
	}

	loaded = true;
	loaded_path = resolved_out.is_empty() ? target_file : resolved_out;
	return OK;
#endif
}

Error SherpaOnnxAPILoader::unload() {
	if (!loaded && !primary_handle && !ort_handle) {
		return OK;
	}
	if (active_instances.load(std::memory_order_relaxed) > 0) {
		last_error = vformat("Cannot unload SherpaOnnx runtime while %d active instance(s) still hold native handles.", active_instances.load(std::memory_order_relaxed));
		return ERR_BUSY;
	}

	_clear_symbols();
#ifndef SHERPA_ONNX_STATIC_LINK
	if (OS::get_singleton()) {
		if (primary_handle) {
			OS::get_singleton()->close_dynamic_library(primary_handle);
			primary_handle = nullptr;
		}
		if (ort_handle) {
			OS::get_singleton()->close_dynamic_library(ort_handle);
			ort_handle = nullptr;
		}
	}
#endif
	loaded = false;
	loaded_path = String();
	return OK;
}

String SherpaOnnxAPILoader::get_version() const {
	if (fn_get_version_str) {
		const char *v = fn_get_version_str();
		if (v) {
			return String::utf8(v);
		}
	}
	return String();
}
