/**************************************************************************/
/*  llama_cpp_export_plugin.cpp                                           */
/**************************************************************************/
/*                         This file is part of:                          */
/*                             BLAZIUM ENGINE                             */
/*                          https://blazium.app                           */
/**************************************************************************/

#ifdef TOOLS_ENABLED

#include "llama_cpp_export_plugin.h"

#include "../llama_cpp_api_loader.h"

#include "core/config/project_settings.h"
#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "core/templates/hash_map.h"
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

bool is_apple(const String &p_platform) {
	return p_platform == "macos" || p_platform == "ios";
}

// Finds <stem> for the target platform: <stem>.dll, lib<stem>.dylib / lib<stem>.<ver>.dylib, or lib<stem>.so / lib<stem>.so.<ver>.
String find_target_lib(const String &p_dir, const String &p_stem, const String &p_platform) {
	if (p_platform == "windows") {
		String exact = p_dir.path_join(p_stem + ".dll");
		return FileAccess::exists(exact) ? exact : String();
	}

	const String ext = is_apple(p_platform) ? String(".dylib") : String(".so");
	const String prefix = "lib" + p_stem;
	const String exact = prefix + ext;
	if (FileAccess::exists(p_dir.path_join(exact))) {
		return p_dir.path_join(exact);
	}

	Ref<DirAccess> da = DirAccess::open(p_dir);
	if (da.is_null()) {
		return String();
	}
	String found;
	da->list_dir_begin();
	String f = da->get_next();
	while (!f.is_empty()) {
		if (!da->current_is_dir() && f.begins_with(prefix + ".")) {
			const bool match = is_apple(p_platform) ? f.ends_with(".dylib") : f.find(".so.") != -1;
			if (match) {
				found = f;
				break;
			}
		}
		f = da->get_next();
	}
	da->list_dir_end();
	return found.is_empty() ? String() : p_dir.path_join(found);
}

// Compute backend libraries (ggml-cpu, ggml-cuda, ...) for the target platform. ggml-base is excluded.
Vector<String> find_target_backends(const String &p_dir, const String &p_platform) {
	Vector<String> out;
	Ref<DirAccess> da = DirAccess::open(p_dir);
	if (da.is_null()) {
		return out;
	}
	da->list_dir_begin();
	String f = da->get_next();
	while (!f.is_empty()) {
		if (!da->current_is_dir() && !f.begins_with("ggml-base") && !f.begins_with("libggml-base")) {
			bool is_backend = false;
			if (p_platform == "windows") {
				is_backend = f.begins_with("ggml-") && f.ends_with(".dll");
			} else if (is_apple(p_platform)) {
				is_backend = f.begins_with("libggml-") && f.ends_with(".dylib");
			} else {
				is_backend = f.begins_with("libggml-") && f.find(".so") != -1;
			}
			if (is_backend) {
				out.push_back(p_dir.path_join(f));
			}
		}
		f = da->get_next();
	}
	da->list_dir_end();
	out.sort();
	return out;
}

// Checks each file against the "<sha256>  <name>" manifest. Returns false and appends messages on any mismatch.
bool check_manifest(const String &p_manifest, const Vector<String> &p_files, Vector<String> &r_errors) {
	String content = FileAccess::get_file_as_string(p_manifest);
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
		String fname = p_files[i].get_file();
		if (!expected.has(fname)) {
			r_errors.push_back(vformat("No SHA-256 entry for '%s' in the manifest.", fname));
			all_ok = false;
			continue;
		}
		String actual = FileAccess::get_sha256(p_files[i]).to_lower();
		if (actual != expected[fname]) {
			r_errors.push_back(vformat("SHA-256 mismatch for '%s' (expected %s, got %s).", fname, expected[fname], actual));
			all_ok = false;
		}
	}
	return all_ok;
}

} // namespace

void LlamaCppExportPlugin::_export_begin(const HashSet<String> &p_features, bool p_debug, const String &p_path, int p_flags) {
	(void)p_debug;
	(void)p_flags;
	export_path = p_path;
	export_features = p_features;
}

void LlamaCppExportPlugin::_export_end() {
	if (export_path.is_empty()) {
		return;
	}

	const String target_platform = detect_export_platform(export_features);
	const String dest_dir = export_path.get_base_dir();
	String src_dir = "res://llama_cpp/bin";
	bool require_runtime = false;

	if (ProjectSettings::get_singleton()) {
		if (ProjectSettings::get_singleton()->has_setting("llama_cpp/export/bin_dir")) {
			String cfg = ProjectSettings::get_singleton()->get("llama_cpp/export/bin_dir");
			if (!cfg.is_empty()) {
				src_dir = cfg;
			}
		}
		if (ProjectSettings::get_singleton()->has_setting("llama_cpp/export/require_runtime")) {
			require_runtime = ProjectSettings::get_singleton()->get("llama_cpp/export/require_runtime");
		}
		if (src_dir.begins_with("res://") || src_dir.begins_with("user://")) {
			src_dir = ProjectSettings::get_singleton()->globalize_path(src_dir);
		}
	}

	auto report_msg = [&](bool p_error, const String &p_msg) {
		Ref<EditorExportPlatform> plat = get_export_platform();
		if (plat.is_valid()) {
			plat->add_message(p_error ? EditorExportPlatform::EXPORT_MESSAGE_ERROR : EditorExportPlatform::EXPORT_MESSAGE_WARNING, "llama.cpp", p_msg);
		} else if (p_error) {
			ERR_PRINT("llama.cpp export: " + p_msg);
		} else {
			WARN_PRINT("llama.cpp export: " + p_msg);
		}
	};

	Ref<DirAccess> da = DirAccess::create(DirAccess::ACCESS_FILESYSTEM);
	if (da.is_null() || !DirAccess::exists(src_dir)) {
		// Projects that do not use llama.cpp have no runtime directory; stay silent unless the export requires one.
		if (require_runtime) {
			report_msg(true, vformat("Runtime directory '%s' is missing while llama_cpp/export/require_runtime is enabled.", src_dir));
		}
		export_path = String();
		export_features.clear();
		return;
	}

	Vector<String> to_copy;
	bool any_error = false;

	const char *stems[] = { "llama", "ggml", "ggml-base" };
	for (const char *stem : stems) {
		String path = find_target_lib(src_dir, stem, target_platform);
		if (path.is_empty()) {
			any_error = true;
			report_msg(require_runtime, vformat("Missing '%s' runtime library for target '%s' in '%s'.", stem, target_platform, src_dir));
			continue;
		}
		String header_err;
		if (!LlamaCppAPILoader::validate_binary_header_for_platform(path, target_platform, header_err)) {
			any_error = true;
			report_msg(require_runtime, vformat("Invalid llama runtime binary '%s' for target '%s': %s", path.get_file(), target_platform, header_err));
			continue;
		}
		to_copy.push_back(path);
	}

	Vector<String> backends = find_target_backends(src_dir, target_platform);
	for (int i = 0; i < backends.size(); i++) {
		String header_err;
		if (!LlamaCppAPILoader::validate_binary_header_for_platform(backends[i], target_platform, header_err)) {
			any_error = true;
			report_msg(require_runtime, vformat("Invalid ggml backend '%s' for target '%s': %s", backends[i].get_file(), target_platform, header_err));
			continue;
		}
		to_copy.push_back(backends[i]);
	}

	// Versioned Linux/Apple names (libllama.so.0, libggml.0.dylib) are copied as-is: the loader resolves them.
	const String manifest = src_dir.path_join("llama-cpp.sha256");
	if (FileAccess::exists(manifest)) {
		Vector<String> sha_errors;
		if (!check_manifest(manifest, to_copy, sha_errors)) {
			any_error = true;
			for (int i = 0; i < sha_errors.size(); i++) {
				report_msg(require_runtime, "llama.cpp runtime integrity: " + sha_errors[i]);
			}
		}
		to_copy.push_back(manifest);
	}

	for (int i = 0; i < to_copy.size(); i++) {
		String dest = dest_dir.path_join(to_copy[i].get_file());
		if (da->copy(to_copy[i], dest) != OK) {
			any_error = true;
			report_msg(true, vformat("Failed to copy '%s' to '%s'.", to_copy[i].get_file(), dest_dir));
		}
	}

	if (any_error && !require_runtime) {
		report_msg(false, "llama.cpp runtime was bundled with problems. Set llama_cpp/export/require_runtime to fail the export instead.");
	}

	export_path = String();
	export_features.clear();
}

#endif
