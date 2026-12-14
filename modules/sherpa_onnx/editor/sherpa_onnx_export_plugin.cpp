/**************************************************************************/
/*  sherpa_onnx_export_plugin.cpp                                         */
/**************************************************************************/
/*                         This file is part of:                          */
/*                             BLAZIUM ENGINE                             */
/*                          https://blazium.app                           */
/**************************************************************************/

#ifdef TOOLS_ENABLED

#include "sherpa_onnx_export_plugin.h"

#include "../sherpa_onnx_api_loader.h"

#include "core/config/project_settings.h"
#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "editor/export/editor_export_platform.h"

namespace {

String detect_export_platform(const HashSet<String> &p_features) {
	if (p_features.has("windows")) {
		return "windows";
	}
	if (p_features.has("macos") || p_features.has("osx")) {
		return "macos";
	}
	if (p_features.has("android")) {
		return "android";
	}
	if (p_features.has("ios")) {
		return "ios";
	}
	if (p_features.has("linux") || p_features.has("linuxbsd") || p_features.has("x11")) {
		return "linuxbsd";
	}
#ifdef WINDOWS_ENABLED
	return "windows";
#elif defined(MACOS_ENABLED)
	return "macos";
#else
	return "linuxbsd";
#endif
}

} // namespace

void SherpaOnnxExportPlugin::_export_begin(const HashSet<String> &p_features, bool p_debug, const String &p_path, int p_flags) {
	(void)p_debug;
	(void)p_flags;
	export_path = p_path;
	export_features = p_features;
}

void SherpaOnnxExportPlugin::_export_end() {
	if (export_path.is_empty()) {
		return;
	}

	const String target_platform = detect_export_platform(export_features);
	const String dest_dir = export_path.get_base_dir();
	String src_dir = "res://sherpa_onnx/bin";
	bool require_runtime = false;

	if (ProjectSettings::get_singleton()) {
		if (ProjectSettings::get_singleton()->has_setting("sherpa_onnx/export/bin_dir")) {
			String cfg = ProjectSettings::get_singleton()->get("sherpa_onnx/export/bin_dir");
			if (!cfg.is_empty()) {
				src_dir = cfg;
			}
		}
		if (ProjectSettings::get_singleton()->has_setting("sherpa_onnx/export/require_runtime")) {
			require_runtime = ProjectSettings::get_singleton()->get("sherpa_onnx/export/require_runtime");
		}
		if (src_dir.begins_with("res://") || src_dir.begins_with("user://")) {
			src_dir = ProjectSettings::get_singleton()->globalize_path(src_dir);
		}
	}

	auto report_msg = [&](bool p_error, const String &p_msg) {
		Ref<EditorExportPlatform> plat = get_export_platform();
		if (plat.is_valid()) {
			plat->add_message(p_error ? EditorExportPlatform::EXPORT_MESSAGE_ERROR : EditorExportPlatform::EXPORT_MESSAGE_WARNING, "SherpaOnnx", p_msg);
		} else if (p_error) {
			ERR_PRINT("SherpaOnnx export: " + p_msg);
		} else {
			WARN_PRINT("SherpaOnnx export: " + p_msg);
		}
	};

	Ref<DirAccess> da = DirAccess::create(DirAccess::ACCESS_FILESYSTEM);
	if (da.is_null() || !DirAccess::exists(src_dir)) {
		if (require_runtime) {
			report_msg(true, vformat("Runtime bin directory '%s' is missing while sherpa_onnx/export/require_runtime is enabled.", src_dir));
		}
		export_path = String();
		export_features.clear();
		return;
	}

	Vector<String> required_names;
	Vector<String> optional_names;
	if (target_platform == "windows") {
		required_names.push_back("sherpa-onnx-c-api.dll");
		required_names.push_back("onnxruntime.dll");
		optional_names.push_back("onnxruntime_providers_shared.dll");
		optional_names.push_back("onnxruntime_providers_cuda.dll");
		optional_names.push_back("onnxruntime_providers_dml.dll");
	} else if (target_platform == "macos" || target_platform == "ios") {
		required_names.push_back("libsherpa-onnx-c-api.dylib");
		optional_names.push_back("libonnxruntime.dylib");
	} else {
		required_names.push_back("libsherpa-onnx-c-api.so");
		optional_names.push_back("libonnxruntime.so");
	}
	optional_names.push_back("sherpa-onnx.sha256");

	bool any_missing = false;
	for (int i = 0; i < required_names.size(); i++) {
		String src = src_dir.path_join(required_names[i]);
		if (!FileAccess::exists(src)) {
			any_missing = true;
			report_msg(require_runtime, vformat("Missing required SherpaOnnx runtime file '%s' in '%s'.", required_names[i], src_dir));
			continue;
		}
		String hdr_err;
		if (!SherpaOnnxAPILoader::validate_binary_header_for_platform(src, target_platform, hdr_err)) {
			report_msg(require_runtime, vformat("Invalid SherpaOnnx runtime binary '%s': %s", src, hdr_err));
			continue;
		}
		da->copy(src, dest_dir.path_join(required_names[i]));
	}

	for (int i = 0; i < optional_names.size(); i++) {
		String src = src_dir.path_join(optional_names[i]);
		if (FileAccess::exists(src)) {
			da->copy(src, dest_dir.path_join(optional_names[i]));
		}
	}

	// Copy versioned libonnxruntime.so.* or libonnxruntime.*.dylib if present.
	if (target_platform != "windows") {
		Ref<DirAccess> scan = DirAccess::open(src_dir);
		if (scan.is_valid()) {
			scan->list_dir_begin();
			String f = scan->get_next();
			while (!f.is_empty()) {
				if (!scan->current_is_dir()) {
					bool is_ver_so = (target_platform == "linuxbsd" || target_platform == "android") && f.begins_with("libonnxruntime.so.");
					bool is_ver_dylib = (target_platform == "macos" || target_platform == "ios") && f.begins_with("libonnxruntime.") && f.ends_with(".dylib");
					if (is_ver_so || is_ver_dylib) {
						da->copy(src_dir.path_join(f), dest_dir.path_join(f));
					}
				}
				f = scan->get_next();
			}
			scan->list_dir_end();
		}
	}

	(void)any_missing;
	export_path = String();
	export_features.clear();
}

#endif
