/**************************************************************************/
/*  analytics_editor_export_plugin.cpp                                    */
/**************************************************************************/
/*                         This file is part of:                          */
/*                             BLAZIUM ENGINE                             */
/*                          https://blazium.app                           */
/**************************************************************************/
/* Copyright (c) 2024-present Blazium Engine contributors.                */
/*                                                                        */
/* Permission is hereby granted, free of charge, to any person obtaining  */
/* a copy of this software and associated documentation files (the        */
/* "Software"), to deal in the Software without restriction, including    */
/* without limitation the rights to use, copy, modify, merge, publish,    */
/* distribute, sublicense, and/or sell copies of the Software, and to     */
/* permit persons to whom the Software is furnished to do so, subject to  */
/* the following conditions:                                              */
/*                                                                        */
/* The above copyright notice and this permission notice shall be         */
/* included in all copies or substantial portions of the Software.        */
/*                                                                        */
/* THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND,        */
/* EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF     */
/* MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. */
/* IN NO EVENT SHALL THE AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY   */
/* CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER IN AN ACTION OF CONTRACT,   */
/* TORT OR OTHERWISE, ARISING FROM, OUT OF OR IN CONNECTION WITH THE      */
/* SOFTWARE OR THE USE OR OTHER DEALINGS IN THE SOFTWARE.                 */
/**************************************************************************/

#ifdef TOOLS_ENABLED

#include "analytics_editor_export_plugin.h"

#include "analytics.h"

#include "core/config/app_identity.h"
#include "core/config/project_settings.h"
#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "core/io/json.h"
#include "core/io/zip_io.h"
#include "core/object/callable_mp.h"
#include "core/os/os.h"
#include "core/string/char_utils.h"
#include "core/version.h"
#include "editor/export/editor_export.h"
#include "editor/export/editor_export_platform.h"
#include "editor/export/editor_export_platform_pc.h"
#include "editor/export/editor_export_preset.h"
#include "editor/file_system/editor_paths.h"
#include "editor/themes/editor_scale.h"
#include "scene/gui/box_container.h"
#include "scene/gui/dialogs.h"
#include "scene/gui/label.h"
#include "scene/gui/option_button.h"
#include "scene/main/http_request.h"

#include <cstring>

namespace AnalyticsBuild {
constexpr int MIN_REPORTER_MAJOR = 0;
constexpr int MIN_REPORTER_MINOR = 1;
constexpr int MIN_REPORTER_PATCH = 13;

bool valid_app(const String &p_app) {
	if (p_app.length() != 36) {
		return false;
	}
	for (int i = 0; i < 36; i++) {
		if (i == 8 || i == 13 || i == 18 || i == 23) {
			if (p_app[i] != '-') {
				return false;
			}
		} else if (!is_hex_digit(p_app[i])) {
			return false;
		}
	}
	return p_app != "00000000-0000-0000-0000-000000000000";
}

bool valid_field(const String &p_value, int p_limit) {
	if (p_value.is_empty() || p_value.length() > p_limit || !is_ascii_alphanumeric_char(p_value[0])) {
		return false;
	}
	for (int i = 1; i < p_value.length(); i++) {
		const char32_t c = p_value[i];
		if (!is_ascii_alphanumeric_char(c) && c != '-' && c != '_' && c != '.' && c != '+') {
			return false;
		}
	}
	return true;
}

bool valid_sha256(const String &p_sha) {
	if (p_sha.length() != 64) {
		return false;
	}
	for (int i = 0; i < 64; i++) {
		if (!is_hex_digit(p_sha[i])) {
			return false;
		}
	}
	return true;
}

static bool _parse_nonneg_int(const String &p_part, int &r_out) {
	if (p_part.is_empty()) {
		return false;
	}
	int val = 0;
	for (int i = 0; i < p_part.length(); i++) {
		const char32_t c = p_part[i];
		if (c < '0' || c > '9') {
			if (i == 0) {
				return false;
			}
			break; // Ignore prerelease / build suffixes like 13-rc1 or 13+meta.
		}
		if (val > 1000000) {
			return false;
		}
		val = val * 10 + int(c - '0');
	}
	r_out = val;
	return true;
}

bool version_at_least(const String &p_version, int p_major, int p_minor, int p_patch) {
	String v = p_version.strip_edges();
	if (v.begins_with("v") || v.begins_with("V")) {
		v = v.substr(1);
	}
	const Vector<String> parts = v.split(".");
	if (parts.size() < 2) {
		return false;
	}
	int maj = 0;
	int min = 0;
	int pat = 0;
	if (!_parse_nonneg_int(parts[0], maj) || !_parse_nonneg_int(parts[1], min)) {
		return false;
	}
	if (parts.size() >= 3 && !_parse_nonneg_int(parts[2], pat)) {
		return false;
	}
	if (maj != p_major) {
		return maj > p_major;
	}
	if (min != p_minor) {
		return min > p_minor;
	}
	return pat >= p_patch;
}

String parse_sha256_sidecar(const String &p_text) {
	const String trimmed = p_text.strip_edges();
	if (trimmed.is_empty()) {
		return String();
	}
	int end = 0;
	while (end < trimmed.length() && trimmed[end] != ' ' && trimmed[end] != '\t' && trimmed[end] != '\r' && trimmed[end] != '\n') {
		end++;
	}
	const String token = trimmed.left(end).to_lower();
	return valid_sha256(token) ? token : String();
}

static String _normalize_os(const String &p_os) {
	const String lower = p_os.strip_edges().to_lower();
	if (lower == "linuxbsd" || lower == "linux/x11") {
		return "linux";
	}
	return lower;
}

static String _normalize_arch(const String &p_arch) {
	const String lower = p_arch.strip_edges().to_lower();
	if (lower == "x86") {
		return "x86_32";
	}
	return lower;
}

static String setting(const String &p_key, const String &p_default = String()) {
	if (!ProjectSettings::get_singleton()) {
		return p_default;
	}
	return String(ProjectSettings::get_singleton()->get_setting(p_key, p_default)).strip_edges();
}

String endpoint_warning() {
	ProjectSettings *ps = ProjectSettings::get_singleton();
	if (!ps || !bool(ps->get_setting("application/analytics/enabled", false)) || bool(ps->get_setting("application/analytics/school_project", false))) {
		return String();
	}
	if (!AppIdentity::resolve_endpoint(String(), "application/analytics/endpoint").is_empty()) {
		return String();
	}
	return TTR("Analytics is on, but application/analytics/endpoint is empty. The game keeps its events on the device and sends nothing. For Blazium Games, enter https://api.blazium.online/api/v1/public/events. Ignore this if your own export template contains an address.");
}

String reporter_dest_filename(const String &p_os) {
	const String os = _normalize_os(p_os);
	String name;
	if (os == "windows") {
		name = setting("application/crash_reporter/reporter_filename.windows");
	}
	if (name.is_empty()) {
		name = setting("application/crash_reporter/reporter_filename");
	}
	name = name.get_file().strip_edges();
	if (name.is_empty() || name == "." || name == "..") {
		return os == "windows" ? String("crash_reporter.exe") : String("crash_reporter");
	}
	if (os == "windows" && !name.to_lower().ends_with(".exe")) {
		name += ".exe";
	}
	return name;
}

static uint16_t _read_u16_le(const uint8_t *p_buf) {
	return uint16_t(p_buf[0]) | (uint16_t(p_buf[1]) << 8);
}

static uint32_t _read_u32_le(const uint8_t *p_buf) {
	return uint32_t(p_buf[0]) | (uint32_t(p_buf[1]) << 8) | (uint32_t(p_buf[2]) << 16) | (uint32_t(p_buf[3]) << 24);
}

bool verify_crash_reporter_binary(const String &p_path, const String &p_os, const String &p_arch, const String &p_expected_sha256, String *r_error, String *r_sha256) {
	auto fail = [&](const String &p_msg) {
		if (r_error) {
			*r_error = p_msg;
		}
		return false;
	};
	const String os = _normalize_os(p_os);
	const String arch = _normalize_arch(p_arch);
	if (os != "windows" && os != "linux") {
		return fail(TTR("The standalone crash reporter is only available for Windows and Linux exports."));
	}
	if (p_path.is_empty() || !FileAccess::exists(p_path)) {
		return fail(vformat(TTR("Crash reporter binary not found at %s."), p_path));
	}
	Ref<FileAccess> file = FileAccess::open(p_path, FileAccess::READ);
	if (file.is_null()) {
		return fail(vformat(TTR("Could not open crash reporter binary at %s."), p_path));
	}
	const uint64_t length = file->get_length();
	if (length < 64) {
		return fail(vformat(TTR("Crash reporter binary at %s is truncated or invalid."), p_path));
	}
	uint8_t header[64];
	if (file->get_buffer(header, sizeof(header)) != sizeof(header)) {
		return fail(vformat(TTR("Could not read crash reporter header from %s."), p_path));
	}
	if (os == "windows") {
		if (header[0] != 'M' || header[1] != 'Z') {
			return fail(vformat(TTR("Crash reporter at %s is not a Windows executable."), p_path));
		}
		const uint32_t pe_offset = _read_u32_le(header + 60);
		if (uint64_t(pe_offset) + 6 > length) {
			return fail(vformat(TTR("Crash reporter at %s has an invalid PE header."), p_path));
		}
		file->seek(pe_offset);
		uint8_t pe[6];
		if (file->get_buffer(pe, sizeof(pe)) != sizeof(pe) || pe[0] != 'P' || pe[1] != 'E' || pe[2] != 0 || pe[3] != 0) {
			return fail(vformat(TTR("Crash reporter at %s is missing a valid PE signature."), p_path));
		}
		const uint16_t machine = _read_u16_le(pe + 4);
		uint16_t want = 0;
		if (arch == "x86_64") {
			want = 0x8664;
		} else if (arch == "x86_32") {
			want = 0x014c;
		} else if (arch == "arm64") {
			want = 0xaa64;
		}
		if (want == 0 || machine != want) {
			return fail(vformat(TTR("Crash reporter at %s does not match Windows %s."), p_path, arch));
		}
	} else {
		if (header[0] != 0x7f || header[1] != 'E' || header[2] != 'L' || header[3] != 'F') {
			return fail(vformat(TTR("Crash reporter at %s is not a Linux ELF executable."), p_path));
		}
		if (header[5] != 1) {
			return fail(vformat(TTR("Crash reporter at %s has an unsupported ELF byte order."), p_path));
		}
		const uint16_t machine = _read_u16_le(header + 18);
		uint16_t want = 0;
		if (arch == "x86_64") {
			want = 62;
		} else if (arch == "x86_32") {
			want = 3;
		} else if (arch == "arm64") {
			want = 183;
		}
		if (want == 0 || machine != want) {
			return fail(vformat(TTR("Crash reporter at %s does not match Linux %s."), p_path, arch));
		}
	}
	file.unref();

	String version_file = p_path + ".version";
	if (!FileAccess::exists(version_file) && p_path.get_file().to_lower().begins_with("crash_reporter")) {
		const String shared_version = p_path.get_base_dir().path_join("crash_reporter.version");
		if (FileAccess::exists(shared_version)) {
			version_file = shared_version;
		}
	}
	if (FileAccess::exists(version_file)) {
		const String ver = FileAccess::get_file_as_string(version_file).strip_edges();
		if (!ver.is_empty() && !version_at_least(ver, MIN_REPORTER_MAJOR, MIN_REPORTER_MINOR, MIN_REPORTER_PATCH)) {
			return fail(vformat(TTR("Crash reporter version %s is older than 0.1.13 and may close on launch. Update to 0.1.13 or later."), ver));
		}
	}

	String expected = p_expected_sha256.strip_edges().to_lower();
	if (expected.is_empty()) {
		const String sha_sidecar = p_path + ".sha256";
		if (FileAccess::exists(sha_sidecar)) {
			expected = parse_sha256_sidecar(FileAccess::get_file_as_string(sha_sidecar));
			if (expected.is_empty()) {
				return fail(vformat(TTR("Invalid SHA-256 sidecar at %s."), sha_sidecar));
			}
		}
	} else if (!valid_sha256(expected)) {
		return fail(TTR("Crash reporter SHA-256 must be a 64-character hexadecimal digest."));
	}

	const String actual = FileAccess::get_sha256(p_path).to_lower();
	if (!valid_sha256(actual)) {
		return fail(vformat(TTR("Could not compute SHA-256 for crash reporter at %s."), p_path));
	}
	if (!expected.is_empty() && actual != expected) {
		return fail(vformat(TTR("Crash reporter SHA-256 mismatch for %s."), p_path));
	}
	if (r_sha256) {
		*r_sha256 = actual;
	}
	return true;
}

constexpr const char *MANIFEST_HEADER = "# Generated by Blazium Engine. Copy before editing.\n";
constexpr const char *EXPORT_SHA_PREFIX = "# export_sha256: ";

String manifest(const String &p_title, const String &p_version, const String &p_build, const String &p_os, const String &p_arch, const String &p_channel, const String &p_export_sha256) {
	if (!valid_field(p_version, 32) || !valid_field(p_build, 64) || !valid_field(p_os, 32) || !valid_field(p_arch, 32) || !valid_field(p_channel, 32)) {
		return String();
	}
	// JSON strings are quoted YAML scalars. A project title cannot add keys.
	const String title = p_title.strip_edges().is_empty() ? String("Game") : p_title.strip_edges().left(200);
	String yaml = String(MANIFEST_HEADER);
	const String sha = p_export_sha256.strip_edges().to_lower();
	if (valid_sha256(sha)) {
		yaml += String(EXPORT_SHA_PREFIX) + sha + "\n";
	}
	yaml += "version: v1\nspec: build\nasset:\n";
	yaml += "  title: " + JSON::stringify(title + " " + p_version) + "\n  type: game\n";
	yaml += "  description: " + JSON::stringify(title + " " + p_version) + "\n";
	yaml += "  version: " + JSON::stringify(p_version) + "\n  external_id: " + JSON::stringify(p_build) + "\n";
	yaml += "  platforms:\n    - os: " + JSON::stringify(p_os) + "\n      arch: " + JSON::stringify(p_arch) + "\n      channel: " + JSON::stringify(p_channel) + "\n";
	return yaml;
}

ManifestInfo inspect_manifest_text(const String &p_text) {
	ManifestInfo info;
	const Vector<String> lines = p_text.replace("\r\n", "\n").split("\n");
	if (lines.is_empty()) {
		return info;
	}
	info.generated = lines[0].strip_edges() == String(MANIFEST_HEADER).strip_edges();
	for (const String &raw : lines) {
		const String line = raw.strip_edges();
		if (line.begins_with(EXPORT_SHA_PREFIX)) {
			const String cand = line.substr(String(EXPORT_SHA_PREFIX).length()).strip_edges().to_lower();
			if (valid_sha256(cand)) {
				info.export_sha256 = cand;
			}
		} else if (line.begins_with("external_id:")) {
			String val = line.substr(String("external_id:").length()).strip_edges();
			if (val.length() >= 2 && val.begins_with("\"") && val.ends_with("\"")) {
				val = val.substr(1, val.length() - 2);
			}
			info.external_id = val;
		}
	}
	return info;
}

bool same_version_different_build(const ManifestInfo &p_prev, const String &p_external_id, const String &p_export_sha256) {
	const String sha = p_export_sha256.strip_edges().to_lower();
	return p_prev.generated && !p_prev.external_id.is_empty() && p_prev.external_id == p_external_id && valid_sha256(p_prev.export_sha256) && valid_sha256(sha) && p_prev.export_sha256 != sha;
}

struct Target {
	String app = AppIdentity::resolve_app_id(String(), setting("blazium/game/game_uid")).to_lower();
	String version = setting("application/config/version");
	String build = AppIdentity::resolve_build_id(String(), version);
	String os;
	String arch;
	String channel;
	bool analytics = ProjectSettings::get_singleton() && bool(ProjectSettings::get_singleton()->get_setting("application/analytics/enabled", false));
	int mode = ProjectSettings::get_singleton() ? int(ProjectSettings::get_singleton()->get_setting("application/crash_reporter/upload_mode", 0)) : 0;
	bool crashes = mode != 0 && ProjectSettings::get_singleton() && bool(ProjectSettings::get_singleton()->get_setting("application/crash_reporter/enabled", false));

	explicit Target(const Ref<EditorExportPreset> &p_preset) {
		os = _normalize_os(p_preset->get_platform()->get_os_name());
		if (os == "web") {
			arch = "wasm32";
		} else if (p_preset->has("binary_format/architecture")) {
			arch = p_preset->get("binary_format/architecture");
		} else if (os == "macos") {
			arch = "universal";
		}
		channel = setting(crashes ? "application/crash_reporter/build_channel" : "application/analytics/build_channel", "release");
		if (channel == "release") {
			channel = "stable";
		} else if (channel == "prerelease") {
			channel = "beta";
		}
	}

	bool is_desktop() const {
		return os == "windows" || os == "linux";
	}

	bool valid() const {
		return valid_app(app) && valid_field(build, 64) && valid_field(arch, 32) && valid_field(channel, 32) && (os == "windows" || os == "linux" || os == "web" || os == "macos" || os == "android" || os == "ios");
	}
};

// Goes to the engine in a template that holds several files.
static bool _find_engine(unzFile p_archive, const String &p_os, const String &p_type) {
	for (int next = unzGoToFirstFile(p_archive); next == UNZ_OK; next = unzGoToNextFile(p_archive)) {
		char name[1024];
		unz_file_info info;
		if (unzGetCurrentFileInfo(p_archive, &info, name, sizeof(name), nullptr, 0, nullptr, 0) != UNZ_OK) {
			return false;
		}
		name[sizeof(name) - 1] = 0;
		const String file = String::utf8(name);
		if ((p_os == "android" && file.ends_with("/libgodot_android.so")) ||
				(p_os == "macos" && file.contains("Contents/MacOS/blazium_macos_" + p_type + ".")) ||
				(p_os == "ios" && file.begins_with("libgodot.ios." + p_type + ".xcframework/") && file.ends_with("/libgodot.a"))) {
			return true;
		}
	}
	return false;
}

// Inspect immutable project-setting keys in the actual template, including
// custom templates. Never run an export binary or unpack it onto disk.
TemplateModules read_template(const String &p_path, const String &p_os, const String &p_type) {
	const bool web = p_os == "web";
	Ref<FileAccess> file;
	unzFile archive = nullptr;
	if (web || p_os == "macos" || p_os == "android" || p_os == "ios") {
		zlib_filefunc_def io = zipio_create_io(&file);
		archive = unzOpen2(p_path.utf8().get_data(), &io);
		if (!archive) {
			return {};
		}
		const bool found = web ? unzLocateFile(archive, "godot.side.wasm", 1) == UNZ_OK || unzLocateFile(archive, "godot.wasm", 1) == UNZ_OK : _find_engine(archive, p_os, p_type);
		if (!found || unzOpenCurrentFile(archive) != UNZ_OK) {
			unzClose(archive);
			return {};
		}
	} else {
		file = FileAccess::open(p_path, FileAccess::READ);
		if (file.is_null()) {
			return {};
		}
	}
	TemplateModules result;
	result.modified = FileAccess::get_modified_time(p_path);
	constexpr int chunk = 512 * 1024;
	constexpr int overlap = 64;
	Vector<uint8_t> bytes;
	bytes.resize(chunk + overlap);
	uint8_t *data = bytes.ptrw();
	int tail = 0;
	// Bound work even for a malformed, highly compressed Web file.
	for (int i = 0; i < 1024; i++) {
		const int count = archive ? unzReadCurrentFile(archive, data + tail, chunk) : int(file->get_buffer(data + tail, chunk));
		if (count <= 0) {
			result.read = count == 0;
			break;
		}
		const int length = tail + count;
		auto contains = [&](const char *p_key) {
			const int size = int(strlen(p_key));
			const uint8_t *start = data;
			while (data + length - start >= size) {
				const uint8_t *match = static_cast<const uint8_t *>(memchr(start, p_key[0], data + length - start - size + 1));
				if (!match) {
					break;
				}
				if (memcmp(match, p_key, size) == 0) {
					return true;
				}
				start = match + 1;
			}
			return false;
		};
		result.analytics = result.analytics || contains("application/analytics/require_user_consent");
		result.crashes = result.crashes || contains("application/crash_reporter/upload_mode");
		if (result.analytics && (web || result.crashes)) {
			result.read = true;
			break;
		}
		tail = MIN(length, overlap);
		memmove(data, data + length - tail, tail);
	}
	if (archive) {
		unzCloseCurrentFile(archive);
		unzClose(archive);
	}
	return result;
}

} // namespace AnalyticsBuild

AnalyticsBuild::TemplateModules AnalyticsEditorExportPlugin::_get_template_modules(const String &p_path, const String &p_os, const String &p_type) const {
	const String key = p_path + ":" + p_type; // The templates for macOS and iOS hold both types.
	const AnalyticsBuild::TemplateModules *cached = cache.getptr(key);
	if (cached && cached->modified == FileAccess::get_modified_time(p_path)) {
		return *cached;
	}
	const AnalyticsBuild::TemplateModules modules = AnalyticsBuild::read_template(p_path, p_os, p_type);
	cache[key] = modules;
	return modules;
}

bool AnalyticsEditorExportPlugin::_find_crash_reporter(const Ref<EditorExportPreset> &p_preset, const String &p_os, const String &p_arch, String *r_path, String *r_error, String *r_sha256) const {
	const String os = AnalyticsBuild::_normalize_os(p_os);
	const String arch = AnalyticsBuild::_normalize_arch(p_arch);
	const String ext = os == "windows" ? String(".exe") : String();

	String expected_sha;
	if (p_preset.is_valid() && p_preset->has("blazium/crash_reporter_sha256")) {
		expected_sha = String(p_preset->get("blazium/crash_reporter_sha256")).strip_edges();
	}
	if (expected_sha.is_empty()) {
		expected_sha = AnalyticsBuild::setting("application/crash_reporter/reporter_sha256");
	}

	String explicit_path;
	if (p_preset.is_valid() && p_preset->has("blazium/crash_reporter_source_path")) {
		explicit_path = String(p_preset->get("blazium/crash_reporter_source_path")).strip_edges();
	}
	if (!explicit_path.is_empty()) {
		String err;
		String sha;
		if (AnalyticsBuild::verify_crash_reporter_binary(explicit_path, os, arch, expected_sha, &err, &sha)) {
			if (r_path) {
				*r_path = explicit_path;
			}
			if (r_sha256) {
				*r_sha256 = sha;
			}
			return true;
		}
		if (r_error) {
			*r_error = err;
		}
		return false;
	}

	Vector<String> candidates;
	auto add_candidate = [&](const String &p_cand) {
		if (!p_cand.is_empty() && !candidates.has(p_cand)) {
			candidates.push_back(p_cand);
		}
	};
	auto add_dir_candidates = [&](const String &p_dir) {
		if (p_dir.is_empty()) {
			return;
		}
		if (!arch.is_empty()) {
			add_candidate(p_dir.path_join(vformat("crash_reporter_%s_%s%s", os, arch, ext)));
		}
		add_candidate(p_dir.path_join("crash_reporter" + ext));
	};

	const String configured = AnalyticsBuild::setting("application/crash_reporter/reporter_path");
	if (configured.is_absolute_path()) {
		add_candidate(configured);
	}
	if (p_preset.is_valid()) {
		for (const String &type : { String("release"), String("debug") }) {
			const String custom = String(p_preset->get("custom_template/" + type)).strip_edges();
			if (!custom.is_empty()) {
				add_dir_candidates(custom.get_base_dir());
			}
		}
	}
	if (EditorPaths::get_singleton()) {
		const String tpl_dir = EditorPaths::get_singleton()->get_export_templates_dir().path_join(EXTERNAL_VERSION_FULL_CONFIG);
		add_dir_candidates(tpl_dir);
		// The folder of all versions up to 0.9.141, as in EditorExportPlatform::find_export_template().
		add_dir_candidates(EditorPaths::get_singleton()->get_export_templates_dir().path_join(GODOT_VERSION_FULL_CONFIG));
	}
	if (OS::get_singleton()) {
		const String exe_dir = OS::get_singleton()->get_executable_path().get_base_dir();
		add_dir_candidates(exe_dir);
		const String parent_dir = exe_dir.get_base_dir();
		if (parent_dir != exe_dir) {
			add_dir_candidates(parent_dir);
		}
	}

	String first_verify_error;
	for (const String &cand : candidates) {
		if (!FileAccess::exists(cand)) {
			continue;
		}
		String err;
		String sha;
		if (AnalyticsBuild::verify_crash_reporter_binary(cand, os, arch, expected_sha, &err, &sha)) {
			if (r_path) {
				*r_path = cand;
			}
			if (r_sha256) {
				*r_sha256 = sha;
			}
			return true;
		}
		if (first_verify_error.is_empty()) {
			first_verify_error = err;
		}
	}
	if (r_error) {
		*r_error = first_verify_error.is_empty()
				? TTR("No verified crash reporter (0.1.13+) was found to bundle. Install updated export templates or set blazium/crash_reporter_source_path.")
				: first_verify_error;
	}
	return false;
}

bool AnalyticsEditorExportPlugin::evaluate_export_success(const Ref<EditorExportPlatform> &p_platform, int p_start_message_count, const String &p_export_platform, const String &p_export_file, bool p_embed_pck, int &r_error_count, String &r_status) {
	r_error_count = 0;
	if (p_platform.is_valid()) {
		const int total = p_platform->get_message_count();
		for (int i = MAX(0, p_start_message_count); i < total; i++) {
			const EditorExportPlatform::ExportMessage msg = p_platform->get_message(i);
			if (msg.msg_type == EditorExportPlatform::EXPORT_MESSAGE_ERROR) {
				r_error_count++;
			}
		}
	}
	if (r_error_count > 0) {
		r_status = "failed";
		return false;
	}
	if (!p_export_file.is_empty()) {
		bool output_exists = FileAccess::exists(p_export_file) || DirAccess::dir_exists_absolute(p_export_file);
		if (!output_exists && p_export_platform == "Windows" && p_export_file.ends_with(".tmp") && p_embed_pck) {
			output_exists = FileAccess::exists(p_export_file.get_basename() + ".exe");
		}
		if (!output_exists) {
			r_status = "failed";
			return false;
		}
	}
	r_status = "succeeded";
	return true;
}

bool AnalyticsEditorExportPlugin::supports_platform(const Ref<EditorExportPlatform> &p_platform) const {
	return p_platform.is_valid();
}

void AnalyticsEditorExportPlugin::_get_export_options(const Ref<EditorExportPlatform> &p_platform, List<EditorExportPlatform::ExportOption> *r_options) const {
	r_options->push_back(EditorExportPlatform::ExportOption(PropertyInfo(Variant::INT, "blazium/export_build_manifest", PROPERTY_HINT_ENUM, "Use Hub setting,Enabled,Disabled"), 0, true));
	if (p_platform.is_valid()) {
		const String os = AnalyticsBuild::_normalize_os(p_platform->get_os_name());
		if (os == "windows" || os == "linux") {
			r_options->push_back(EditorExportPlatform::ExportOption(PropertyInfo(Variant::INT, "blazium/bundle_crash_reporter", PROPERTY_HINT_ENUM, "Use project setting,Enabled,Disabled"), 0, true));
			r_options->push_back(EditorExportPlatform::ExportOption(PropertyInfo(Variant::STRING, "blazium/crash_reporter_source_path", PROPERTY_HINT_GLOBAL_FILE), String(), true));
			r_options->push_back(EditorExportPlatform::ExportOption(PropertyInfo(Variant::STRING, "blazium/crash_reporter_sha256"), String(), true));
		}
	}
}

String AnalyticsEditorExportPlugin::_get_export_option_warning(const Ref<EditorExportPlatform> &p_platform, const String &p_option_name) const {
	const Ref<EditorExportPreset> preset = get_export_preset();
	if (preset.is_null()) {
		return String();
	}
	const AnalyticsBuild::Target target(preset);

	if (p_option_name == "blazium/bundle_crash_reporter") {
		if (!target.is_desktop()) {
			return String();
		}
		const int bundle_opt = preset->has("blazium/bundle_crash_reporter") ? int(preset->get("blazium/bundle_crash_reporter")) : 0;
		const bool sidecar = target.crashes && (target.mode == 2 || target.mode == 3);
		const bool want_bundle = bundle_opt == 1 || (bundle_opt == 0 && sidecar);
		if (!want_bundle && !sidecar) {
			return String();
		}
		const String dest_name = AnalyticsBuild::reporter_dest_filename(target.os);
		const String export_path = preset->get_export_path();
		const String beside_path = export_path.is_empty() ? String() : export_path.get_base_dir().path_join(dest_name);
		String expected_sha = preset->has("blazium/crash_reporter_sha256") ? String(preset->get("blazium/crash_reporter_sha256")).strip_edges() : String();
		if (expected_sha.is_empty()) {
			expected_sha = AnalyticsBuild::setting("application/crash_reporter/reporter_sha256");
		}
		if (bundle_opt == 2) {
			String err;
			if (beside_path.is_empty() || !AnalyticsBuild::verify_crash_reporter_binary(beside_path, target.os, target.arch, expected_sha, &err)) {
				if (!beside_path.is_empty() && FileAccess::exists(beside_path) && !err.is_empty()) {
					return err;
				}
				return TTR("Place a verified crash reporter (0.1.13+) beside the exported game or enable blazium/bundle_crash_reporter.");
			}
			return String();
		}
		String found;
		String err;
		if (_find_crash_reporter(preset, target.os, target.arch, &found, &err, nullptr)) {
			return String();
		}
		if (!beside_path.is_empty() && AnalyticsBuild::verify_crash_reporter_binary(beside_path, target.os, target.arch, expected_sha, nullptr)) {
			return String();
		}
		return err;
	}

	if (p_option_name != "blazium/export_build_manifest") {
		return String();
	}
	if (!target.analytics && !target.crashes) {
		return String();
	}
	String warnings;
	if (!AnalyticsBuild::valid_app(AppIdentity::resolve_app_id(String(), String()))) {
		warnings += TTR("Reporting needs a game ID. Link this project to Blazium Games in the Hub.") + "\n";
	}
	if (!AnalyticsBuild::valid_field(target.build, 64) || !AnalyticsBuild::valid_field(target.version, 32)) {
		warnings += TTR("Set a project version such as 1.0.0 for the registered build ID.") + "\n";
	}
	const String no_endpoint = AnalyticsBuild::endpoint_warning();
	if (!no_endpoint.is_empty()) {
		warnings += no_endpoint + "\n";
	}
	const bool web = target.os == "web";
	const bool packaged_platform = web || target.os == "macos" || target.os == "android" || target.os == "ios";
	Ref<EditorExportPlatformPC> pc = p_platform;
	if (!packaged_platform && (pc.is_null() || !target.is_desktop())) {
		return (warnings + TTR("Reporting is unavailable in official templates for this platform.")).strip_edges();
	}
	if (web && target.crashes) {
		warnings += TTR("Crash reports are not available for web exports. Analytics still works.") + "\n";
	}
	// A Gradle build takes the engine from its own project.
	const bool look_for_crashes = !web && !target.is_desktop() && target.crashes && !(target.os == "android" && bool(preset->get("gradle_build/use_gradle_build")));
	if (web || target.is_desktop() || look_for_crashes) {
		for (const String &type : { String("release"), String("debug") }) {
			String path = String(preset->get("custom_template/" + type)).strip_edges();
			if (path.is_empty()) {
				String filename;
				if (web) {
					filename = "web";
					if (bool(preset->get("variant/extensions_support"))) {
						filename += "_dlink";
					}
					if (!bool(preset->get("variant/thread_support"))) {
						filename += "_nothreads";
					}
					filename += "_" + type + ".zip";
				} else if (target.os == "android") {
					filename = "android_" + type + ".apk";
				} else if (!target.is_desktop()) {
					filename = target.os + ".zip";
				} else {
					filename = pc->get_template_file_name(type, target.arch);
				}
				path = EditorPaths::get_singleton()->get_export_templates_dir().path_join(EXTERNAL_VERSION_FULL_CONFIG).path_join(filename);
			}
			if (!FileAccess::exists(path)) {
				continue; // The platform reports missing template files separately.
			}
			const AnalyticsBuild::TemplateModules support = _get_template_modules(path, target.os, type);
			if (look_for_crashes) {
				if (support.read && !support.crashes) {
					warnings += vformat(TTR("The %s template lacks crash reporting. Choose a template built with crash_reporter=yes."), type) + "\n";
				}
				continue;
			}
			if (target.analytics && !support.analytics) {
				warnings += vformat(TTR("The %s template lacks analytics. Choose a template built with analytics=yes."), type) + "\n";
			}
			if (target.crashes && !web && !support.crashes) {
				warnings += vformat(TTR("The %s template lacks crash reporting. Choose a template built with crash_reporter=yes."), type) + "\n";
			}
		}
	}
	return warnings.strip_edges();
}

void AnalyticsEditorExportPlugin::_export_begin(const HashSet<String> &p_features, bool p_debug, const String &p_path, int p_flags) {
	(void)p_features;
	(void)p_flags;
	export_file = p_path;
	manifest_enabled = false;
	manifest_title.clear();
	manifest_version.clear();
	manifest_build.clear();
	manifest_os.clear();
	manifest_arch.clear();
	manifest_channel.clear();
	bundled_reporter_src.clear();
	bundled_reporter_staged.clear();
	bundled_reporter_dest_name.clear();
	bundled_reporter_sha256.clear();
	bundled_reporter_os.clear();

	const Ref<EditorExportPreset> preset = get_export_preset();
	if (preset.is_valid()) {
		const AnalyticsBuild::Target target(preset);
		const int manifest_opt = preset->has("blazium/export_build_manifest") ? int(preset->get("blazium/export_build_manifest")) : 0;
		const bool from_hub = ProjectSettings::get_singleton() && bool(ProjectSettings::get_singleton()->get_setting("blazium/game/export_build_manifest", false));
		if ((manifest_opt == 1 || (manifest_opt == 0 && from_hub)) && target.valid()) {
			manifest_enabled = true;
			manifest_title = AnalyticsBuild::setting("application/config/name");
			manifest_version = target.version;
			manifest_build = target.build;
			manifest_os = target.os;
			manifest_arch = target.arch;
			manifest_channel = target.channel;
		}

		if (target.is_desktop() && !p_path.ends_with(".pck")) {
			const int bundle_opt = preset->has("blazium/bundle_crash_reporter") ? int(preset->get("blazium/bundle_crash_reporter")) : 0;
			const bool sidecar = target.crashes && (target.mode == 2 || target.mode == 3);
			if (bundle_opt == 1 || (bundle_opt == 0 && sidecar)) {
				String src;
				String err;
				String sha;
				if (_find_crash_reporter(preset, target.os, target.arch, &src, &err, &sha)) {
					const String dest_name = AnalyticsBuild::reporter_dest_filename(target.os);
					String shared_path = src;
					if (src.get_file() != dest_name && EditorPaths::get_singleton()) {
						const String stage_dir = EditorPaths::get_singleton()->get_temp_dir().path_join("blazium_crash_reporter");
						DirAccess::make_dir_recursive_absolute(stage_dir);
						const String staged = stage_dir.path_join(dest_name);
						const int chmod_flags = target.os == "linux" ? 0755 : -1;
						if (DirAccess::copy_absolute(src, staged, chmod_flags) == OK && FileAccess::get_sha256(staged).to_lower() == sha) {
							if (target.os == "linux") {
								FileAccess::set_unix_permissions(staged, FileAccess::UNIX_READ_OWNER | FileAccess::UNIX_WRITE_OWNER | FileAccess::UNIX_EXECUTE_OWNER | FileAccess::UNIX_READ_GROUP | FileAccess::UNIX_EXECUTE_GROUP | FileAccess::UNIX_READ_OTHER | FileAccess::UNIX_EXECUTE_OTHER);
							}
							bundled_reporter_staged = staged;
							shared_path = staged;
						} else {
							WARN_PRINT(vformat(TTR("Could not stage verified crash reporter %s for export."), src));
							shared_path.clear();
						}
					}
					if (!shared_path.is_empty()) {
						add_shared_object(shared_path, Vector<String>(), String());
						bundled_reporter_src = src;
						bundled_reporter_dest_name = dest_name;
						bundled_reporter_sha256 = sha;
						bundled_reporter_os = target.os;
					}
				} else {
					WARN_PRINT(vformat(TTR("Blazium crash reporter was not bundled: %s"), err));
				}
			}
		}
	}

	export_debug = p_debug;
	export_start_msec = OS::get_singleton() ? OS::get_singleton()->get_ticks_msec() : 0;
	export_platform = String();
	const Ref<EditorExportPlatform> platform = get_export_platform();
	export_start_message_count = platform.is_valid() ? platform->get_message_count() : 0;
	if (platform.is_valid()) {
		export_platform = platform->get_os_name();
	}
	if (ProjectSettings::get_singleton() &&
			bool(GLOBAL_GET("application/analytics/enabled")) &&
			!bool(GLOBAL_GET("application/analytics/require_user_consent"))) {
		WARN_PRINT("Analytics: application/analytics/require_user_consent is false in this project. Enable it before release so telemetry is not stored or sent before the player chooses.");
	}
	const String no_endpoint = AnalyticsBuild::endpoint_warning();
	if (!no_endpoint.is_empty()) {
		WARN_PRINT(no_endpoint);
	}
	if (!Analytics::get_singleton()) {
		return;
	}
	Dictionary props;
	props["export_platform"] = export_platform;
	props["export_debug"] = export_debug;
	Analytics::get_singleton()->track("editor_export_started", props);
}

void AnalyticsEditorExportPlugin::_export_end() {
	if (!bundled_reporter_staged.is_empty()) {
		DirAccess::remove_absolute(bundled_reporter_staged);
		bundled_reporter_staged.clear();
	}

	if (!bundled_reporter_src.is_empty() && !export_file.ends_with(".pck") && !export_file.to_lower().ends_with(".zip")) {
		const String dest = export_file.get_base_dir().path_join(bundled_reporter_dest_name);
		const bool already_ok = FileAccess::exists(dest) && FileAccess::get_sha256(dest).to_lower() == bundled_reporter_sha256;
		if (!already_ok) {
			const int chmod_flags = bundled_reporter_os == "linux" ? 0755 : -1;
			if (DirAccess::copy_absolute(bundled_reporter_src, dest, chmod_flags) != OK || FileAccess::get_sha256(dest).to_lower() != bundled_reporter_sha256) {
				WARN_PRINT(vformat(TTR("Could not copy verified crash reporter to %s."), dest));
			} else if (bundled_reporter_os == "linux") {
				FileAccess::set_unix_permissions(dest, FileAccess::UNIX_READ_OWNER | FileAccess::UNIX_WRITE_OWNER | FileAccess::UNIX_EXECUTE_OWNER | FileAccess::UNIX_READ_GROUP | FileAccess::UNIX_EXECUTE_GROUP | FileAccess::UNIX_READ_OTHER | FileAccess::UNIX_EXECUTE_OTHER);
			}
		} else if (bundled_reporter_os == "linux") {
			FileAccess::set_unix_permissions(dest, FileAccess::UNIX_READ_OWNER | FileAccess::UNIX_WRITE_OWNER | FileAccess::UNIX_EXECUTE_OWNER | FileAccess::UNIX_READ_GROUP | FileAccess::UNIX_EXECUTE_GROUP | FileAccess::UNIX_READ_OTHER | FileAccess::UNIX_EXECUTE_OTHER);
		}
	}
	bundled_reporter_src.clear();
	bundled_reporter_dest_name.clear();
	bundled_reporter_sha256.clear();
	bundled_reporter_os.clear();

	const Ref<EditorExportPlatform> platform = get_export_platform();
	const bool embed_pck = get_export_preset().is_valid() && bool(get_export_preset()->get("binary_format/embed_pck"));
	int error_count = 0;
	String export_status;
	const bool export_success = evaluate_export_success(platform, export_start_message_count, export_platform, export_file, embed_pck, error_count, export_status);

	if (export_success && manifest_enabled && FileAccess::exists(export_file) && !export_file.ends_with(".pck")) {
		// The Windows exporter embeds the pack and signs a temporary file
		// before renaming it. ZIP exports keep this manifest beside the archive.
		const bool temporary = export_platform == "Windows" && export_file.ends_with(".tmp") && embed_pck;
		const String path = (temporary ? export_file.get_basename() + ".exe" : export_file) + ".blazium-build.yml";
		const String export_sha = FileAccess::get_sha256(export_file).to_lower();
		const String yaml = AnalyticsBuild::manifest(manifest_title, manifest_version, manifest_build, manifest_os, manifest_arch, manifest_channel, export_sha);
		if (!yaml.is_empty()) {
			bool generated = !FileAccess::exists(path);
			if (!generated) {
				const AnalyticsBuild::ManifestInfo prev = AnalyticsBuild::inspect_manifest_text(FileAccess::get_file_as_string(path));
				generated = prev.generated;
				if (AnalyticsBuild::same_version_different_build(prev, manifest_build, export_sha)) {
					WARN_PRINT(vformat(TTR("Exported files changed while version/external_id '%s' stayed the same. Blazium Games groups exports with the same version and target into one build; bump application/config/version or set a unique build_id before publishing."), manifest_build));
				}
			}
			if (generated) {
				Ref<FileAccess> file = FileAccess::open(path, FileAccess::WRITE);
				if (file.is_valid()) {
					file->store_string(yaml);
				}
				if (file.is_null() || file->get_error() != OK) {
					WARN_PRINT(vformat(TTR("Could not save the Blazium build manifest to %s."), path));
				}
			} else {
				WARN_PRINT(vformat(TTR("Kept the existing build manifest at %s. Check its external ID before publishing."), path));
			}
		}
	}
	manifest_enabled = false;
	if (!Analytics::get_singleton()) {
		return;
	}
	Dictionary props;
	props["export_platform"] = export_platform;
	props["export_debug"] = export_debug;
	props["success"] = export_success;
	props["status"] = export_status;
	props["error_count"] = error_count;
	const uint64_t now = OS::get_singleton() ? OS::get_singleton()->get_ticks_msec() : export_start_msec;
	props["export_sec"] = (double)(now - export_start_msec) / 1000.0;
	Analytics::get_singleton()->track("editor_export_finished", props);
}

void AnalyticsToolsPlugin::_notification(int p_what) {
	if (p_what == NOTIFICATION_ENTER_TREE) {
		exporter.instantiate();
		add_export_plugin(exporter);
		debugger_plugin.instantiate();
		add_debugger_plugin(debugger_plugin);
		add_tool_menu_item(TTR("Send test report..."), callable_mp(this, &AnalyticsToolsPlugin::_open));
	}
	if (p_what == NOTIFICATION_EXIT_TREE) {
		remove_tool_menu_item(TTR("Send test report..."));
		remove_debugger_plugin(debugger_plugin);
		debugger_plugin.unref();
		remove_export_plugin(exporter);
		exporter.unref();
	}
}

void AnalyticsToolsPlugin::_open() {
	if (!dialog) {
		dialog = memnew(ConfirmationDialog);
		add_child(dialog);
		dialog->set_title(TTR("Test game crash reporting"));
		dialog->set_hide_on_ok(false);
		dialog->set_ok_button_text(TTR("Send test report"));
		dialog->connect("confirmed", callable_mp(this, &AnalyticsToolsPlugin::_send));
		dialog->connect("visibility_changed", callable_mp(this, &AnalyticsToolsPlugin::_cancel));
		VBoxContainer *box = memnew(VBoxContainer);
		dialog->add_child(box);
		box->set_size(Size2(500, 240) * EDSCALE);
		box->add_theme_constant_override("separation", 10 * EDSCALE);
		presets = memnew(OptionButton);
		presets->set_fit_to_longest_item(false);
		box->add_child(presets);
		presets->connect("item_selected", callable_mp(this, &AnalyticsToolsPlugin::_select));
		preview = memnew(Label);
		preview->set_size(Size2(480, 0) * EDSCALE);
		preview->set_autowrap_mode(TextServer::AUTOWRAP_WORD_SMART);
		box->add_child(preview);
		status = memnew(Label);
		status->set_size(Size2(480, 0) * EDSCALE);
		status->set_autowrap_mode(TextServer::AUTOWRAP_WORD_SMART);
		box->add_child(status);
		request = memnew(HTTPRequest);
		request->set_max_redirects(0);
		request->set_timeout(15);
		request->set_body_size_limit(4096);
		request->connect("request_completed", callable_mp(this, &AnalyticsToolsPlugin::_finish));
		add_child(request);
	}
	presets->clear();
	EditorExport *exports = EditorExport::get_singleton();
	for (int i = 0; i < exports->get_export_preset_count(); i++) {
		const Ref<EditorExportPreset> preset = exports->get_export_preset(i);
		const AnalyticsBuild::Target target(preset);
		if (target.is_desktop()) {
			presets->add_item(preset->get_name(), i);
		}
	}
	dialog->popup_centered_clamped(Size2i(520, 310) * EDSCALE);
	_select(presets->get_selected());
}

void AnalyticsToolsPlugin::_select(int p_index) {
	app.clear();
	build.clear();
	body.clear();
	dialog->get_ok_button()->set_disabled(true);
	status->set_text(String());
	if (p_index < 0) {
		preview->set_text(TTR("Add a Windows or Linux export preset to test a registered game build."));
		return;
	}
	const AnalyticsBuild::Target target(EditorExport::get_singleton()->get_export_preset(presets->get_item_id(p_index)));
	if (!target.valid()) {
		preview->set_text(TTR("Link your game in the Hub, reopen the project and check its version, architecture and channel."));
		return;
	}
	app = target.app;
	build = target.build;
	preview->set_text(vformat(TTR("Game %s\nBuild %s / %s / %s / %s"), app, build, target.os, target.arch, target.channel) + "\n\n" +
			TTR("Send one test marker directly to api.blazium.online with your public app ID and build ID. No crash, logs, files, sign-in, or approval code required."));
	Dictionary marker;
	marker["editor_test"] = true;
	Dictionary payload;
	payload["os"] = target.os;
	payload["arch"] = target.arch;
	payload["channel"] = target.channel;
	payload["metadata"] = marker;
	body = JSON::stringify(payload);
	dialog->get_ok_button()->set_disabled(false);
	status->set_text(TTR("Register the exported .blazium-build.yml with chauffeur build before sending a test report."));
}

void AnalyticsToolsPlugin::_send() {
	if (app.is_empty() || build.is_empty() || body.is_empty()) {
		status->set_text(TTR("Select a valid Windows or Linux export preset before sending a test report."));
		return;
	}
	// Send directly with the public app ID and build ID to the fixed HTTPS endpoint.
	// Never use a project-supplied URL, editor credentials, or a player session.
	Vector<String> headers;
	headers.push_back("Content-Type: application/json");
	headers.push_back("X-App-Id: " + app);
	headers.push_back("X-Build-Id: " + build);
	if (request->request("https://api.blazium.online/api/v1/public/crashes", headers, HTTPClient::METHOD_POST, body) != OK) {
		status->set_text(TTR("Could not start the request. Check your connection and try again."));
		return;
	}
	dialog->get_ok_button()->set_disabled(true);
	presets->set_disabled(true);
	status->set_text(TTR("Sending test report..."));
}

void AnalyticsToolsPlugin::_finish(int p_result, int p_code, const PackedStringArray &p_headers, const PackedByteArray &p_body) {
	dialog->get_ok_button()->set_disabled(false);
	presets->set_disabled(false);
	if (p_result != HTTPRequest::RESULT_SUCCESS) {
		status->set_text(TTR("No service reply. Check your connection and try again."));
		return;
	}
	// Only display validated identifiers and the status. Never echo arbitrary remote error bodies.
	if (p_code == 201) {
		JSON json;
		if (json.parse(String::utf8((const char *)p_body.ptr(), p_body.size())) == OK && json.get_data().get_type() == Variant::DICTIONARY) {
			const Dictionary reply = json.get_data();
			const String id = reply.get("id", String());
			if (bool(reply.get("ok", false)) && AnalyticsBuild::valid_app(id)) {
				status->set_text(vformat(TTR("HTTP 201 / Test report received\n%s"), id));
				return;
			}
		}
		status->set_text(TTR("HTTP 201 / Check the dashboard. The response did not include a valid report ID."));
	} else if (p_code == 403) {
		status->set_text(TTR("HTTP 403 / Unknown app or build, or reporting is paused. Register .blazium-build.yml with chauffeur build and verify OS, architecture, and channel."));
	} else if (p_code == 429) {
		status->set_text(TTR("HTTP 429 / Daily test report limit reached. Try again later."));
	} else {
		status->set_text(vformat(TTR("HTTP %d / Report rejected. Check the registered build and try again later."), p_code));
	}
}

void AnalyticsToolsPlugin::_cancel() {
	if (!dialog->is_visible()) {
		request->cancel_request();
		presets->set_disabled(false);
	}
}

#endif
