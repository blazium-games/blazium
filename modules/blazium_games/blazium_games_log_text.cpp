/**************************************************************************/
/*  blazium_games_log_text.cpp                                            */
/*                         This file is part of:                          */
/*                            BLAZIUM ENGINE                              */
/*                          https://blazium.app                           */
/**************************************************************************/
/* Copyright (c) 2024-present Blazium Engine contributors.                */
/* Copyright (c) 2014-present Godot Engine contributors (see AUTHORS.md). */
/* Copyright (c) 2007-2014 Juan Linietsky, Ariel Manzur.                  */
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

#include "blazium_games_log_text.h"

#include "core/config/project_settings.h"
#include "core/io/file_access.h"
#include "core/os/os.h"
#include "core/string/print_string.h"
#include "servers/rendering_server.h"

#include "modules/modules_enabled.gen.h" // For regex.

#ifdef MODULE_REGEX_ENABLED
#include "modules/regex/regex.h"
#endif

#include <iterator>

const char *const BlaziumGamesLogText::GAME_START = "[Blazium] The game starts here. A bug report never sends a line above this one.";

int64_t BlaziumGamesLogText::start = -1;

// The whole line goes, and the indented lines after it.
static const char *const DROP_LINES =
		R"re((?i)command ?line|metadata set|computer ?(name)?["']?\s*[:=]|\buser["']?\s*[:=]|user ?(name|id)["']?\s*[:=]|(machine|device|login|account|operating ?system) ?id)re"
		R"re(|\bcpu\b.{0,20}[:=]|\bgpu\b.{0,20}[:=]|processor|microcode|adapter|graphics card|driver ?(version|date)|using device|physical device)re";

// The first group stays.
static const char *const VALUES[] = {
	// The value of a start option without "=", such as --password abc, also as an item of a printed list. Not the next
	// option. A comma without a space after it belongs to the value. A quote that nobody closes hides the rest of the line.
	(R"re((?i)((?:^|[^\w\-])--?(?:[a-z0-9]+[_\-])*(?:password|passwd|passphrase|pwd|secret|token|key|credentials?|cookie|otp)["']?(?:[ \t]*[=,][ \t]*|:(?=\S)|[ \t]+)))re"
	 R"re((?:"[^"\r\n]*"|'[^'\r\n]*'|["'][^\r\n]*|-?[^\s"',\-](?:[^\s"',]|,(?![\s"']|--))*))re"),
	// The options of an address. A name can hold spaces, so up to the end.
	R"re((?i)(\?)[\w.%-]+=[^"\r\n]*)re",
	R"re((?i)((?:secret|password|passwd|pwd|passphrase)["']?\s*[:=]\s*["']?)[^"'&;\r\n]+)re",
	R"re((?i)((?:token|key|auth\w*|session(?:_?id)?|ticket|credentials?|cookie|signature|\bsig|nonce)["']?\s*[:=]\s*["']?)(?:(?:bearer|basic)\s+)?[^\s"',;&]+)re",
	R"re((?i)(\b(?:bearer|basic)\s+)[\w\-.~+/=]{8,})re",
	R"re((?i)()\beyJ[\w\-.=]+)re",
	R"re((?i)()[\w.+%-]+@[\w-]+(?:\.[\w-]+)+)re",
	R"re((?i)([\\/](?:users|home)[\\/]+)[^\\/\r\n:*?"<>|]+)re",
	// Ids, network addresses, and anything else that is long and has digits like a token.
	R"re((?i)()(?<![0-9a-z])[0-9a-f]{8}-(?:[0-9a-f]{4}-){3}[0-9a-f]{12}(?![0-9a-z]))re",
	R"re((?i)()(?<![0-9a-z])[0-9a-f]{16,}(?![0-9a-z]))re",
	R"re(()(?<![\d.])\d{1,3}(?:\.\d{1,3}){3}(?![\d.]))re",
	R"re((?i)()(?<![0-9a-z:])(?:(?:[0-9a-f]{1,4}:){5,7}[0-9a-f]{1,4}|(?:[0-9a-f]{1,4}:){1,6}(?::[0-9a-f]{1,4}){1,6})(?![0-9a-z:]))re",
	R"re((?i)()(?<![0-9a-z])(?:[0-9a-f]{2}-){5}[0-9a-f]{2}(?![0-9a-z]))re",
	R"re((?i)()(?=[a-z+=-]*\d)[0-9a-z+=-]{32,})re",
	R"re((?i)()(?=[a-z_+=-]*\d)[\w+=-]{48,})re",
};

// The engine's own log file, or empty when the project writes none.
static String log_path() {
	const ProjectSettings *settings = ProjectSettings::get_singleton();
	if (!settings->has_setting("debug/file_logging/log_path") || !settings->has_setting("debug/file_logging/enable_file_logging")) {
		return String(); // The tests run without them, and asking for a missing one prints a warning.
	}
	const String file = settings->get_setting_with_override("debug/file_logging/log_path");
	if (!bool(settings->get_setting_with_override("debug/file_logging/enable_file_logging")) || !file.begins_with("user://")) {
		return String();
	}
	return file;
}

static String plain_folder(const String &p_folder) {
	return p_folder.strip_edges().replace("\\", "/").trim_suffix("/");
}

static PackedStringArray home_folders() {
	return { OS::get_singleton()->get_environment("USERPROFILE"), OS::get_singleton()->get_environment("HOME") };
}

// The names of this computer, its user and its hardware.
static PackedStringArray known_names() {
	PackedStringArray names;
	for (const String &home : home_folders()) {
		const String folder = plain_folder(home);
		// "Data" is the home folder of a sandboxed game on a Mac.
		if (folder.rfind_char('/') > 0 && folder.get_file() != "Data") {
			names.push_back(folder.get_file());
		}
	}
	for (const char *key : { "COMPUTERNAME", "HOSTNAME", "USERNAME", "USER", "LOGNAME", "USERDOMAIN" }) {
		names.push_back(OS::get_singleton()->get_environment(key));
	}
	if (FileAccess::exists("/etc/hostname")) {
		const String host = FileAccess::get_file_as_string("/etc/hostname").strip_edges();
		names.push_back(host);
		names.push_back(host.get_slicec('.', 0));
	}
	names.push_back(OS::get_singleton()->get_processor_name());
	if (RenderingServer::get_singleton() != nullptr) {
		names.push_back(RenderingServer::get_singleton()->get_video_adapter_name());
	}
	return names;
}

struct LongerFirst {
	bool operator()(const String &p_a, const String &p_b) const { return p_a.length() > p_b.length(); }
};

void BlaziumGamesLogText::mark_start() {
	if (start >= 0 || log_path().is_empty()) {
		return;
	}
	Ref<FileAccess> file = FileAccess::open(log_path(), FileAccess::READ);
	if (file.is_null()) {
		return;
	}
	// The engine writes the file with a delay, so the mark can come later than this. It never comes earlier.
	start = file->get_length();
	print_line(GAME_START);
}

String BlaziumGamesLogText::last_lines() {
	return end(log_path(), start, home_folders(), known_names());
}

// The place after the first mark, or -1.
int64_t BlaziumGamesLogText::_find(const String &p_file, int64_t p_from) {
	Ref<FileAccess> file = FileAccess::open(p_file, FileAccess::READ);
	ERR_FAIL_COND_V(file.is_null(), -1);
	const int64_t size = strlen(GAME_START);
	const int64_t length = file->get_length();
	for (int64_t at = p_from; at < length; at += LIMIT - size + 1) {
		file->seek(at);
		const PackedByteArray bytes = file->get_buffer(MIN(LIMIT, length - at));
		for (int64_t i = 0; i + size <= bytes.size(); i++) {
			if (memcmp(bytes.ptr() + i, GAME_START, size) == 0) {
				return at + i + size;
			}
		}
		if (bytes.size() < LIMIT) {
			break;
		}
	}
	return -1;
}

// The last lines after the mark, without what can name a person or open an account.
String BlaziumGamesLogText::end(const String &p_file, int64_t p_from, const PackedStringArray &p_homes, const PackedStringArray &p_names) {
	if (p_file.is_empty() || p_from < 0 || !FileAccess::exists(p_file)) {
		return String();
	}
	const int64_t game = _find(p_file, p_from);
	if (game < 0) {
		return String();
	}
	Ref<FileAccess> file = FileAccess::open(p_file, FileAccess::READ);
	ERR_FAIL_COND_V(file.is_null(), String());
	const int64_t length = file->get_length();
	const int64_t from = MAX(game, length - LIMIT);
	file->seek(from);
	const PackedByteArray bytes = file->get_buffer(MIN(LIMIT, length - from));
	// Not from the middle of a line: the first one is the rest of the mark or of another line.
	const int64_t line = bytes.find('\n');
	return line < 0 ? String() : clean(String::utf8((const char *)bytes.ptr() + line + 1, bytes.size() - line - 1), p_homes, p_names);
}

String BlaziumGamesLogText::clean(const String &p_text, const PackedStringArray &p_homes, const PackedStringArray &p_names) {
	PackedStringArray patterns;
	patterns.push_back(VALUES[0]);
	for (const String &home : p_homes) {
		const String folder = plain_folder(home);
		if (folder.length() > 3) {
			// A path in JSON has every backslash twice.
			patterns.push_back("(?i)()\\Q" + String("\\E[\\\\/]+\\Q").join(folder.split("/")) + "\\E(?![\\p{L}\\p{N}])");
		}
	}
	// Whole words only: "sam" stays in "sample". The longest first, so that "sam-pc" goes before "sam".
	Vector<String> words;
	for (const String &name : p_names) {
		const String word = name.strip_edges();
		if (word.length() > 1 && !words.has(word)) {
			words.push_back(word);
		}
	}
	words.sort_custom<LongerFirst>();
	for (const String &word : words) {
		patterns.push_back("(?i)()(?<![\\p{L}\\p{N}])\\Q" + word + "\\E(?![\\p{L}\\p{N}])");
	}
	for (size_t i = 1; i < std::size(VALUES); i++) {
		patterns.push_back(VALUES[i]);
	}

#ifdef MODULE_REGEX_ENABLED
	const Ref<RegEx> drop = RegEx::create_from_string(DROP_LINES);
	Vector<Ref<RegEx>> rules;
	for (const String &pattern : patterns) {
		rules.push_back(RegEx::create_from_string(pattern));
		if (rules[rules.size() - 1].is_null() || !rules[rules.size() - 1]->is_valid()) {
			return String(); // Without the rules no log is sent.
		}
	}
	if (drop.is_null() || !drop->is_valid()) {
		return String();
	}

	PackedStringArray kept;
	bool dropped = false;
	for (const String &whole : p_text.split("\n")) {
		String line = whole.trim_suffix("\r").left(MAX_LINE);
		dropped = drop->search(line).is_valid() || (dropped && (line.begins_with(" ") || line.begins_with("\t")));
		if (dropped) {
			continue;
		}
		for (const Ref<RegEx> &rule : rules) {
			line = rule->sub(line, "$1...", true);
		}
		kept.push_back(line);
	}
	return String("\n").join(kept).strip_edges();
#else
	return String(); // Without the rules no log is sent.
#endif
}
