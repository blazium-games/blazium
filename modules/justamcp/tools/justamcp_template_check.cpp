/**************************************************************************/
/*  justamcp_template_check.cpp                                           */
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

#include "justamcp_template_check.h"

#include "core/config/project_settings.h"
#include "core/io/file_access.h"
#include "core/io/zip_io.h"
#include "core/templates/hash_map.h"
#include "core/version.h"
#include "editor/file_system/editor_paths.h"

namespace {

// The analytics module registers this setting in every build that has the module.
const char *const ANALYTICS_MARK = "application/analytics/timeout_sec";
// A packed program does not show its texts.
const char *const PACKED_MARK = "UPX!";

constexpr uint64_t CHUNK_BYTES = 1 << 20;
constexpr uint64_t SMALL_BYTES = 1 << 20; // The engine is never that small.
constexpr uint64_t MAX_BYTES = uint64_t(2) << 30;

struct Known {
	uint64_t modified = 0;
	uint64_t size = 0;
	JustAMCPTemplateCheck::Result result = JustAMCPTemplateCheck::UNKNOWN;
	String problem;
};

HashMap<String, Known> known_templates;

bool contains(const uint8_t *p_data, uint64_t p_size, const char *p_text) {
	const uint64_t length = strlen(p_text);
	const uint8_t *at = p_data;
	const uint8_t *end = p_data + p_size;
	while (uint64_t(end - at) >= length) {
		at = (const uint8_t *)memchr(at, p_text[0], (end - at) - length + 1);
		if (at == nullptr) {
			return false;
		}
		if (memcmp(at, p_text, length) == 0) {
			return true;
		}
		at++;
	}
	return false;
}

struct Search {
	Vector<uint8_t> buffer;
	uint64_t kept = 0;
	uint64_t total = 0;
	bool analytics = false;
	bool packed = false;

	Search() { buffer.resize(CHUNK_BYTES + 64); }
	uint8_t *space() { return buffer.ptrw() + kept; }

	// The end of a chunk stays, because the text can go on in the next one.
	void add(uint64_t p_bytes) {
		const uint64_t size = kept + p_bytes;
		uint8_t *data = buffer.ptrw();
		analytics = analytics || contains(data, size, ANALYTICS_MARK);
		packed = packed || contains(data, size, PACKED_MARK);
		total += p_bytes;
		kept = MIN(size, uint64_t(strlen(ANALYTICS_MARK) - 1));
		memmove(data, data + size - kept, kept);
	}
	bool finished() const { return analytics || total >= MAX_BYTES; }
};

bool search_zip(const String &p_path, Search &r_search) {
	Ref<FileAccess> io_file;
	zlib_filefunc_def io = zipio_create_io(&io_file);
	unzFile zip = unzOpen2(p_path.utf8().get_data(), &io);
	if (!zip) {
		return false;
	}
	bool readable = true;
	for (int next = unzGoToFirstFile(zip); next == UNZ_OK && readable && !r_search.finished(); next = unzGoToNextFile(zip)) {
		unz_file_info64 info;
		if (unzGetCurrentFileInfo64(zip, &info, nullptr, 0, nullptr, 0, nullptr, 0) != UNZ_OK) {
			readable = false;
			break;
		}
		if (info.uncompressed_size < SMALL_BYTES) {
			continue;
		}
		if (unzOpenCurrentFile(zip) != UNZ_OK) {
			readable = false;
			break;
		}
		r_search.kept = 0;
		while (!r_search.finished()) {
			const int got = unzReadCurrentFile(zip, r_search.space(), CHUNK_BYTES);
			if (got <= 0) {
				readable = got == 0;
				break;
			}
			r_search.add(got);
		}
		unzCloseCurrentFile(zip);
	}
	unzClose(zip);
	return readable;
}

bool search_file(const Ref<FileAccess> &p_file, Search &r_search) {
	p_file->seek(0);
	while (!r_search.finished()) {
		const uint64_t got = p_file->get_buffer(r_search.space(), CHUNK_BYTES);
		if (got == 0) {
			break;
		}
		r_search.add(got);
	}
	return p_file->get_error() == OK || p_file->get_error() == ERR_FILE_EOF;
}

String template_name(const Ref<ConfigFile> &p_presets, const String &p_platform, const String &p_options) {
	const String arch = p_presets->get_value(p_options, "binary_format/architecture", "x86_64");
	if (p_platform == "Web") {
		String name = "web";
		if (bool(p_presets->get_value(p_options, "variant/extensions_support", false))) {
			name += "_dlink";
		}
		if (!bool(p_presets->get_value(p_options, "variant/thread_support", false))) {
			name += "_nothreads";
		}
		return name + "_release.zip";
	}
	if (p_platform == "Windows Desktop") {
		return "windows_release_" + arch + ".exe";
	}
	if (p_platform == "Linux" || p_platform == "Linux/X11") {
		return "linux_release." + arch;
	}
	if (p_platform == "Android") {
		return "android_release.apk";
	}
	if (p_platform == "macOS" || p_platform == "iOS" || p_platform == "tvOS" || p_platform == "visionOS") {
		return p_platform.to_lower() + ".zip";
	}
	return String();
}

} // namespace

String JustAMCPTemplateCheck::find_template(const Ref<ConfigFile> &p_presets, const String &p_section, String &r_problem) {
	const String options = p_section + ".options";
	const String platform = p_presets->get_value(p_section, "platform", String());
	if (platform == "Android" && bool(p_presets->get_value(options, "gradle_build/use_gradle_build", false))) {
		r_problem = "The preset uses a Gradle build. Its engine libraries are not checked.";
		return String();
	}
	const String custom = String(p_presets->get_value(options, "custom_template/release", String())).strip_edges();
	if (!custom.is_empty()) {
		if (!FileAccess::exists(custom)) {
			r_problem = "The custom release template was not found: " + custom;
			return String();
		}
		return custom;
	}
	const String name = template_name(p_presets, platform, options);
	if (name.is_empty()) {
		r_problem = "The export template of this platform is not known here.";
		return String();
	}
	if (EditorPaths::get_singleton() == nullptr) {
		r_problem = "The folder of the export templates is not known here.";
		return String();
	}
	// The same folders as in EditorExportPlatform::find_export_template().
	const String root = EditorPaths::get_singleton()->get_export_templates_dir();
	const String path = root.path_join(EXTERNAL_VERSION_FULL_CONFIG).path_join(name);
	if (FileAccess::exists(path)) {
		return path;
	}
	const String old_path = root.path_join(GODOT_VERSION_FULL_CONFIG).path_join(name);
	if (FileAccess::exists(old_path)) {
		return old_path;
	}
	r_problem = "The export template is not installed: " + path;
	return String();
}

JustAMCPTemplateCheck::Result JustAMCPTemplateCheck::inspect(const String &p_path, String &r_problem) {
	const Ref<FileAccess> file = FileAccess::open(p_path, FileAccess::READ);
	if (file.is_null()) {
		r_problem = "The export template could not be read: " + p_path;
		return UNKNOWN;
	}
	Known found;
	found.modified = FileAccess::get_modified_time(p_path);
	found.size = file->get_length();
	const HashMap<String, Known>::ConstIterator known = known_templates.find(p_path);
	if (known && known->value.modified == found.modified && known->value.size == found.size) {
		r_problem = known->value.problem;
		return known->value.result;
	}

	Search search;
	const bool is_zip = file->get_32() == 0x04034b50;
	const bool readable = is_zip ? search_zip(p_path, search) : search_file(file, search);
	if (search.analytics) {
		found.result = HAS_ANALYTICS;
	} else if (!readable) {
		found.problem = "The export template could not be read: " + p_path;
	} else if (search.packed) {
		found.problem = "The export template is packed, so its modules cannot be seen: " + p_path;
	} else if (search.total >= MAX_BYTES) {
		found.problem = "The export template is too large to check: " + p_path;
	} else {
		found.result = NO_ANALYTICS;
		found.problem = "The export template was built without analytics, so a game exported with it records nothing. Use the public template or build one with analytics=yes: " + p_path;
	}
	known_templates[p_path] = found;
	r_problem = found.problem;
	return found.result;
}

#endif
