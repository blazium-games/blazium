/**************************************************************************/
/*  justamcp_analytics_tools.cpp                                          */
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

#include "justamcp_analytics_tools.h"

#include "../justamcp_analytics_watch.h"
#include "../justamcp_read_limits.h"
#include "../justamcp_runtime.h"
#include "justamcp_agent_helpers.h"
#include "justamcp_agent_policy.h"
#include "justamcp_template_check.h"

#include "core/config/engine.h"
#include "core/config/project_settings.h"
#include "core/io/config_file.h"
#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "core/io/json.h"
#include "core/os/mutex.h"
#include "core/os/os.h"
#include "core/os/thread.h"
#include "core/templates/hash_set.h"
#include "core/templates/vector.h"
#include "editor/editor_undo_redo_manager.h"
#include "editor/file_system/editor_paths.h"

#include "modules/modules_enabled.gen.h"
#ifdef MODULE_ANALYTICS_ENABLED
#include "modules/analytics/analytics.h"
#include "modules/analytics/analytics_queue.h"
#endif

namespace {

static const char *k_builtin_events[] = {
	"ad_event",
	"currency_earned",
	"currency_spent",
	"error_event",
	"item_acquired",
	"item_used",
	"level_complete",
	"level_fail",
	"level_start",
	"match_end",
	"match_start",
	"purchase",
	"tutorial_step",
	"ui_action",
	nullptr,
};

static const char *k_lifecycle_events[] = {
	"boot_ok",
	"first_input",
	"quit",
	"session_end",
	"session_start",
	nullptr,
};

static const char *k_default_schema_candidates[] = {
	".blazium-analytics.json",
	"analytics.json",
	"analytics_schemas.json",
	"blazium-analytics.json",
	"blazium_analytics.json",
	nullptr,
};

struct LocalSettingUndoEntry {
	String key;
	bool had_previous = false;
	Variant previous_value;
};

struct LocalConfigureUndoBatch {
	Vector<LocalSettingUndoEntry> entries;
	bool saved = false;
};

static Mutex g_local_undo_mutex;
static Vector<LocalConfigureUndoBatch> g_local_undo_stack;

static Dictionary _make_error(const String &p_message) {
	Dictionary out;
	out["ok"] = false;
	out["error"] = p_message;
	out["network_io"] = false;
	return out;
}

static bool _setting_bool(ProjectSettings *p_ps, const String &p_key, bool p_default) {
	if (p_ps && p_ps->has_setting(p_key)) {
		return bool(p_ps->get_setting(p_key));
	}
	return p_default;
}

static String _setting_string(ProjectSettings *p_ps, const String &p_key, const String &p_default) {
	if (p_ps && p_ps->has_setting(p_key)) {
		return String(p_ps->get_setting(p_key));
	}
	return p_default;
}

static String _resolve_local_queue_dir(const Dictionary &p_args, String &r_error) {
	if (p_args.has("queue_dir") && p_args["queue_dir"].get_type() == Variant::STRING) {
		const String raw = String(p_args["queue_dir"]).strip_edges();
		if (!raw.is_empty()) {
			String canon;
			if (!justamcp_canonical_sandbox_path(raw, canon, r_error)) {
				return String();
			}
			if (ProjectSettings::get_singleton()) {
				return ProjectSettings::get_singleton()->globalize_path(canon);
			}
			return canon;
		}
	}
	return justamcp_game_analytics_queue_dir();
}

static bool _is_editor_process() {
	return Engine::get_singleton() && Engine::get_singleton()->is_editor_hint();
}

static Array _load_jsonl_events(const String &p_queue_dir) {
	Array events;
	if (p_queue_dir.is_empty()) {
		return events;
	}
#ifdef MODULE_ANALYTICS_ENABLED
	const TypedArray<Dictionary> loaded = AnalyticsQueue::load(p_queue_dir);
	for (int i = 0; i < loaded.size(); i++) {
		events.push_back(loaded[i]);
	}
	return events;
#else
	const String file_path = p_queue_dir.path_join("events.jsonl");
	if (!FileAccess::exists(file_path)) {
		return events;
	}
	Ref<FileAccess> file = FileAccess::open(file_path, FileAccess::READ);
	if (file.is_null()) {
		return events;
	}
	while (!file->eof_reached()) {
		const String line = file->get_line().strip_edges();
		if (line.is_empty()) {
			continue;
		}
		const Variant parsed = JSON::parse_string(line);
		if (parsed.get_type() == Variant::DICTIONARY) {
			events.push_back(parsed);
		}
	}
	return events;
#endif
}

static int _count_local_queue(const String &p_queue_dir) {
	if (p_queue_dir.is_empty()) {
		return 0;
	}
#ifdef MODULE_ANALYTICS_ENABLED
	return AnalyticsQueue::size(p_queue_dir);
#else
	return _load_jsonl_events(p_queue_dir).size();
#endif
}

static bool _is_ident_char(char32_t p_c) {
	return (p_c >= 'a' && p_c <= 'z') || (p_c >= 'A' && p_c <= 'Z') || (p_c >= '0' && p_c <= '9') || p_c == '_';
}

static bool _is_space(char32_t p_c) {
	return p_c == ' ' || p_c == '\t' || p_c == '\r';
}

static String _comment_style_for_ext(const String &p_ext) {
	const String ext = p_ext.to_lower();
	if (ext == "gd") {
		return "gd";
	}
	if (ext == "lua" || ext == "luau") {
		return "lua";
	}
	if (ext == "cs" || ext == "cpp" || ext == "cc" || ext == "cxx" || ext == "h" || ext == "hpp" ||
			ext == "ts" || ext == "tsx" || ext == "js" || ext == "jsx" || ext == "mjs" || ext == "cjs") {
		return "c";
	}
	return String();
}

struct ScriptScan {
	HashSet<String> builtins;
	HashSet<String> lifecycle;
	HashSet<String> registered;
	Vector<String> all_known;

	int max_files = 0;
	int max_results = 0;
	int files_scanned = 0;
	int dirs_scanned = 0;
	bool truncated = false;
	String truncated_reason;

	Array calls;
	Array unregistered;
	Array dynamic_calls;
	Array skipped_dirs;
	Array skipped_files;

	void stop(const String &p_reason) {
		truncated = true;
		truncated_reason = p_reason;
	}

	void skip(Array &r_list, const String &p_path, const String &p_reason) {
		if (r_list.size() >= max_results) {
			stop("max_results");
			return;
		}
		Dictionary entry;
		entry["path"] = p_path;
		entry["reason"] = p_reason;
		r_list.push_back(entry);
	}
};

static const int SCAN_MAX_DIRS = 20000;
static const int SCAN_MAX_DEPTH = 64;

static String _relative_to(const String &p_path, const String &p_root_dir) {
	return p_path.begins_with(p_root_dir) ? p_path.substr(p_root_dir.length()).trim_prefix("/") : p_path;
}

// True if any folder of a canonical res:// or user:// path is a link.
static bool _path_has_link(const String &p_path) {
	const int root_len = p_path.find("://") + 3;
	Ref<DirAccess> da = DirAccess::create_for_path(p_path);
	if (da.is_null()) {
		return false;
	}
	String current = p_path.substr(0, root_len);
	const Vector<String> parts = p_path.substr(root_len).split("/", false);
	for (int i = 0; i < parts.size(); i++) {
		current = current.path_join(parts[i]);
		if (da->is_link(current)) {
			return true;
		}
	}
	return false;
}

static String _strip_comments_preserving_lines(const String &p_src, const String &p_style) {
	String out;
	const int len = p_src.length();
	char32_t in_quote = 0;
	bool escaped = false;
	bool in_block = false;
	int i = 0;
	while (i < len) {
		const char32_t ch = p_src[i];
		if (in_block) {
			if (ch == '\n') {
				out += '\n';
				i++;
				continue;
			}
			if (p_style == "c" && ch == '*' && i + 1 < len && p_src[i + 1] == '/') {
				in_block = false;
				i += 2;
				continue;
			}
			if (p_style == "lua" && ch == ']' && i + 1 < len && p_src[i + 1] == ']') {
				in_block = false;
				i += 2;
				continue;
			}
			i++;
			continue;
		}
		if (in_quote != 0) {
			out += ch;
			if (escaped) {
				escaped = false;
				i++;
				continue;
			}
			if (ch == '\\') {
				escaped = true;
				i++;
				continue;
			}
			if (ch == in_quote || ch == '\n') {
				in_quote = 0;
			}
			i++;
			continue;
		}
		if (ch == '"' || ch == '\'' || ch == '`') {
			in_quote = ch;
			out += ch;
			i++;
			continue;
		}
		if (p_style == "gd" && ch == '#') {
			while (i < len && p_src[i] != '\n') {
				i++;
			}
			continue;
		}
		if (p_style == "c" && ch == '/' && i + 1 < len) {
			if (p_src[i + 1] == '/') {
				while (i < len && p_src[i] != '\n') {
					i++;
				}
				continue;
			}
			if (p_src[i + 1] == '*') {
				in_block = true;
				i += 2;
				continue;
			}
		}
		if (p_style == "lua" && ch == '-' && i + 1 < len && p_src[i + 1] == '-') {
			if (i + 3 < len && p_src[i + 2] == '[' && p_src[i + 3] == '[') {
				in_block = true;
				i += 4;
				continue;
			}
			while (i < len && p_src[i] != '\n') {
				i++;
			}
			continue;
		}
		out += ch;
		i++;
	}
	return out;
}

static String _extract_paren_body(const Vector<String> &p_lines, int p_start_line, int p_start_col) {
	String body;
	int depth = 1;
	char32_t in_quote = 0;
	bool escaped = false;
	const int max_line = MIN(p_lines.size(), p_start_line + 20);
	for (int li = p_start_line; li < max_line; li++) {
		const String &line = p_lines[li];
		const int col = (li == p_start_line) ? p_start_col : 0;
		for (int i = col; i < line.length(); i++) {
			const char32_t ch = line[i];
			if (in_quote != 0) {
				body += ch;
				if (escaped) {
					escaped = false;
					continue;
				}
				if (ch == '\\') {
					escaped = true;
					continue;
				}
				if (ch == in_quote) {
					in_quote = 0;
				}
				continue;
			}
			if (ch == '"' || ch == '\'' || ch == '`') {
				in_quote = ch;
				body += ch;
			} else if (ch == '(') {
				depth++;
				body += ch;
			} else if (ch == ')') {
				depth--;
				if (depth == 0) {
					return body;
				}
				body += ch;
			} else {
				body += ch;
			}
		}
		body += ' ';
	}
	return body;
}

static Vector<String> _split_top_level_args(const String &p_body) {
	Vector<String> out;
	String cur;
	int d_paren = 0;
	int d_bracket = 0;
	int d_brace = 0;
	char32_t in_quote = 0;
	bool escaped = false;
	for (int i = 0; i < p_body.length(); i++) {
		const char32_t ch = p_body[i];
		if (in_quote != 0) {
			cur += ch;
			if (escaped) {
				escaped = false;
				continue;
			}
			if (ch == '\\') {
				escaped = true;
				continue;
			}
			if (ch == in_quote) {
				in_quote = 0;
			}
			continue;
		}
		if (ch == '"' || ch == '\'' || ch == '`') {
			in_quote = ch;
			cur += ch;
		} else if (ch == '(') {
			d_paren++;
			cur += ch;
		} else if (ch == ')') {
			if (d_paren > 0) {
				d_paren--;
			}
			cur += ch;
		} else if (ch == '[') {
			d_bracket++;
			cur += ch;
		} else if (ch == ']') {
			if (d_bracket > 0) {
				d_bracket--;
			}
			cur += ch;
		} else if (ch == '{') {
			d_brace++;
			cur += ch;
		} else if (ch == '}') {
			if (d_brace > 0) {
				d_brace--;
			}
			cur += ch;
		} else if (ch == ',' && d_paren == 0 && d_bracket == 0 && d_brace == 0) {
			out.push_back(cur.strip_edges());
			cur = String();
		} else {
			cur += ch;
		}
	}
	const String tail = cur.strip_edges();
	if (!tail.is_empty() || !out.is_empty()) {
		out.push_back(tail);
	}
	return out;
}

static bool _parse_string_literal(const String &p_expr, String &r_value) {
	String t = p_expr.strip_edges();
	static const char *k_wrappers[] = { "TEXT(", "FName(", "StringName(", "String(", "std::string(", nullptr };
	for (int i = 0; k_wrappers[i] != nullptr; i++) {
		const String w(k_wrappers[i]);
		if (t.begins_with(w) && t.ends_with(")")) {
			t = t.substr(w.length(), t.length() - w.length() - 1).strip_edges();
		}
	}
	if (t.begins_with("&\"") || t.begins_with("&'")) {
		t = t.substr(1);
	}
	bool interpolated = false;
	if (t.begins_with("$\"") || t.begins_with("$@\"") || t.begins_with("@$\"")) {
		interpolated = true;
		while (t.begins_with("$") || t.begins_with("@")) {
			t = t.substr(1);
		}
	} else if (t.begins_with("@\"")) {
		t = t.substr(1);
	}
	if (t.length() < 2) {
		return false;
	}
	const char32_t quote = t[0];
	if ((quote != '"' && quote != '\'' && quote != '`') || t[t.length() - 1] != quote) {
		return false;
	}
	const String inner = t.substr(1, t.length() - 2);
	bool escaped = false;
	for (int i = 0; i < inner.length(); i++) {
		if (escaped) {
			escaped = false;
			continue;
		}
		if (inner[i] == '\\') {
			escaped = true;
			continue;
		}
		if (inner[i] == quote) {
			return false;
		}
	}
	if (quote == '`' && inner.contains("${")) {
		return false;
	}
	if (interpolated && inner.contains("{")) {
		return false;
	}
	r_value = inner;
	return true;
}

static bool _looks_like_declaration_before(const String &p_prefix) {
	const String trimmed = p_prefix.strip_edges();
	if (trimmed.is_empty()) {
		return false;
	}
	static const char *k_decl_words[] = { "func", "function", "def", "void", "bool", "int", "string", "String", "IntPtr", "Error", "auto", nullptr };
	for (int i = 0; k_decl_words[i] != nullptr; i++) {
		const String kw(k_decl_words[i]);
		if (trimmed == kw || trimmed.ends_with(" " + kw) || trimmed.ends_with("\t" + kw) || trimmed.ends_with("*" + kw)) {
			return true;
		}
	}
	return false;
}

static bool _receiver_is_analytics_owner(const String &p_before_method) {
	int end = p_before_method.length() - 1;
	while (end >= 0 && _is_space(p_before_method[end])) {
		end--;
	}
	// Accept `.` or `->` or `:` or `::`
	if (end >= 1 && p_before_method[end] == '>' && p_before_method[end - 1] == '-') {
		end -= 2;
	} else if (end >= 1 && p_before_method[end] == ':' && p_before_method[end - 1] == ':') {
		end -= 2;
	} else if (end >= 0 && (p_before_method[end] == '.' || p_before_method[end] == ':')) {
		end--;
	} else {
		return false;
	}
	while (end >= 0 && _is_space(p_before_method[end])) {
		end--;
	}
	// Handle Analytics::get_singleton()->track(...)
	if (end >= 1 && p_before_method[end] == ')') {
		const int open = p_before_method.rfind("(", end);
		if (open > 0) {
			int id_end = open - 1;
			while (id_end >= 0 && _is_space(p_before_method[id_end])) {
				id_end--;
			}
			int id_start = id_end;
			while (id_start >= 0 && _is_ident_char(p_before_method[id_start])) {
				id_start--;
			}
			const String fn = p_before_method.substr(id_start + 1, id_end - id_start);
			if (fn == "get_singleton") {
				return _receiver_is_analytics_owner(p_before_method.substr(0, id_start + 1));
			}
		}
		return false;
	}
	int start = end;
	while (start >= 0 && _is_ident_char(p_before_method[start])) {
		start--;
	}
	const String recv = p_before_method.substr(start + 1, end - start).to_lower();
	return recv == "analytics" || recv == "blaziumanalytics" || recv == "blazium_analytics" || recv == "blazium" ||
			recv == "blaziumgames" || recv == "blazium_games";
}

static bool _receiver_is_game_server(const String &p_before_method) {
	int end = p_before_method.length() - 1;
	while (end >= 0 && _is_space(p_before_method[end])) {
		end--;
	}
	if (end < 0 || p_before_method[end] != '.') {
		return false;
	}
	end--;
	while (end >= 0 && _is_space(p_before_method[end])) {
		end--;
	}
	int start = end;
	while (start >= 0 && _is_ident_char(p_before_method[start])) {
		start--;
	}
	const String recv = p_before_method.substr(start + 1, end - start);
	return recv == "BlaziumGameServer";
}

static int _levenshtein(const String &p_a, const String &p_b) {
	const int la = p_a.length();
	const int lb = p_b.length();
	if (la == 0) {
		return lb;
	}
	if (lb == 0) {
		return la;
	}
	Vector<int> prev;
	Vector<int> cur;
	prev.resize(lb + 1);
	cur.resize(lb + 1);
	for (int j = 0; j <= lb; j++) {
		prev.write[j] = j;
	}
	for (int i = 1; i <= la; i++) {
		cur.write[0] = i;
		for (int j = 1; j <= lb; j++) {
			const int cost = (p_a[i - 1] == p_b[j - 1]) ? 0 : 1;
			const int del = prev[j] + 1;
			const int ins = cur[j - 1] + 1;
			const int sub = prev[j - 1] + cost;
			cur.write[j] = MIN(del, MIN(ins, sub));
		}
		Vector<int> tmp = prev;
		prev = cur;
		cur = tmp;
	}
	return prev[lb];
}

static String _closest_event(const String &p_name, const Vector<String> &p_candidates) {
	String best;
	int best_dist = 999;
	int max_dist = 3;
	if (p_name.length() <= 4) {
		max_dist = 2;
	} else {
		max_dist = MAX(3, p_name.length() / 3);
	}
	for (int i = 0; i < p_candidates.size(); i++) {
		const int d = _levenshtein(p_name, p_candidates[i]);
		if (d < best_dist && d <= max_dist) {
			best_dist = d;
			best = p_candidates[i];
		}
	}
	return best;
}

static void _extract_schema_names_from_json(const String &p_path, HashSet<String> &r_registered) {
	if (!FileAccess::exists(p_path)) {
		return;
	}
	const String raw = FileAccess::get_file_as_string(p_path);
	if (raw.strip_edges().is_empty()) {
		return;
	}
	const Variant parsed = JSON::parse_string(raw);
	Array list;
	if (parsed.get_type() == Variant::ARRAY) {
		list = parsed;
	} else if (parsed.get_type() == Variant::DICTIONARY) {
		const Dictionary root = parsed;
		if (root.has("schemas") && root["schemas"].get_type() == Variant::ARRAY) {
			list = root["schemas"];
		} else if (root.has("events") && root["events"].get_type() == Variant::ARRAY) {
			list = root["events"];
		} else if (root.has("events") && root["events"].get_type() == Variant::DICTIONARY) {
			const Dictionary ev_map = root["events"];
			const Array keys = ev_map.keys();
			for (int i = 0; i < keys.size(); i++) {
				const String n = String(keys[i]).strip_edges().to_lower();
				bool enabled = true;
				if (ev_map[keys[i]].get_type() == Variant::DICTIONARY) {
					const Dictionary sub = ev_map[keys[i]];
					if (sub.has("enabled")) {
						enabled = bool(sub["enabled"]);
					}
				}
				if (enabled && !n.is_empty()) {
					r_registered.insert(n);
				}
			}
			return;
		} else if (root.has("funnels") && root["funnels"].get_type() == Variant::ARRAY) {
			list = root["funnels"];
		}
	}
	for (int i = 0; i < list.size(); i++) {
		const Variant &item = list[i];
		if (item.get_type() == Variant::STRING) {
			const String n = String(item).strip_edges().to_lower();
			if (!n.is_empty()) {
				r_registered.insert(n);
			}
		} else if (item.get_type() == Variant::DICTIONARY) {
			const Dictionary d = item;
			if (d.has("enabled") && !bool(d["enabled"])) {
				continue;
			}
			String n = String(d.get("event_name", d.get("name", d.get("event", "")))).strip_edges().to_lower();
			if (!n.is_empty()) {
				r_registered.insert(n);
			}
		}
	}
}

static void _scan_script_calls(const String &p_rel_path, const String &p_src, const String &p_style, ScriptScan &r_scan) {
	const String cleaned = _strip_comments_preserving_lines(p_src, p_style);
	const Vector<String> lines = cleaned.split("\n");

	static const char *k_methods[] = {
		"track",
		"Track",
		"track_event",
		"trackEvent",
		"TrackEvent",
		"record_event",
		"recordEvent",
		"RecordEvent",
		"queue_event",
		"queueEvent",
		"QueueEvent",
		"server_record_event",
		"ServerRecordEvent",
		"BlaziumAPI_RecordEvent",
		"BlaziumAPI_TrackEvent",
		"BlaziumGameServer_RecordEvent",
		"record_standard_events",
		"record_standard_batch",
		nullptr,
	};

	auto record_call = [&](int p_line_num, const String &p_method, const String &p_arg_expr) {
		if (r_scan.calls.size() >= r_scan.max_results) {
			r_scan.stop("max_results");
			return;
		}
		Dictionary entry;
		entry["file"] = p_rel_path;
		entry["line"] = p_line_num;
		entry["method"] = p_method;

		String literal;
		if (_parse_string_literal(p_arg_expr, literal)) {
			const String lower = literal.to_lower();
			entry["event"] = literal;
			if (r_scan.registered.has(lower)) {
				entry["source"] = "registered";
			} else if (r_scan.builtins.has(lower)) {
				entry["source"] = "builtin";
			} else if (r_scan.lifecycle.has(lower)) {
				entry["source"] = "lifecycle";
			} else {
				entry["source"] = "unregistered";
				const String suggestion = _closest_event(lower, r_scan.all_known);
				if (!suggestion.is_empty()) {
					entry["suggestion"] = suggestion;
				}
				r_scan.unregistered.push_back(entry);
			}
			r_scan.calls.push_back(entry);
		} else {
			entry["dynamic"] = true;
			entry["expression"] = p_arg_expr;
			entry["source"] = "dynamic";
			r_scan.calls.push_back(entry);
			r_scan.dynamic_calls.push_back(entry);
		}
	};

	for (int li = 0; li < lines.size() && !r_scan.truncated; li++) {
		const String &line = lines[li];
		if (line.strip_edges().is_empty()) {
			continue;
		}
		if (line.contains("func _emit(") || line.contains("function _emit(")) {
			continue;
		}

		// Walk identifier tokens followed by '(' on this line.
		int pos = 0;
		const int n = line.length();
		char32_t in_quote = 0;
		bool escaped = false;
		while (pos < n) {
			const char32_t ch = line[pos];
			if (in_quote != 0) {
				if (escaped) {
					escaped = false;
				} else if (ch == '\\') {
					escaped = true;
				} else if (ch == in_quote) {
					in_quote = 0;
				}
				pos++;
				continue;
			}
			if (ch == '"' || ch == '\'' || ch == '`') {
				in_quote = ch;
				pos++;
				continue;
			}
			if (!_is_ident_char(ch)) {
				pos++;
				continue;
			}
			const int start = pos;
			while (pos < n && _is_ident_char(line[pos])) {
				pos++;
			}
			const String ident = line.substr(start, pos - start);
			int after = pos;
			while (after < n && _is_space(line[after])) {
				after++;
			}
			if (after >= n || line[after] != '(') {
				continue;
			}

			bool matched = false;
			for (int mi = 0; k_methods[mi] != nullptr; mi++) {
				if (ident == k_methods[mi]) {
					matched = true;
					break;
				}
			}
			if (!matched) {
				continue;
			}
			const String before = line.substr(0, start);
			if (_looks_like_declaration_before(before)) {
				continue;
			}
			if ((ident == "track" || ident == "Track") && !_receiver_is_analytics_owner(before)) {
				continue;
			}

			int arg_index = 0;
			bool array_arg = false;
			if (ident == "server_record_event" || ident == "ServerRecordEvent" || ident == "BlaziumGameServer_RecordEvent" || ident == "record_standard_events") {
				arg_index = 2;
			} else if (ident == "RecordEvent" && _receiver_is_game_server(before)) {
				arg_index = 2;
			} else if (ident == "record_standard_batch") {
				arg_index = 1;
				array_arg = true;
			}

			const String body = _extract_paren_body(lines, li, after + 1);
			const Vector<String> args = _split_top_level_args(body);
			if (arg_index >= args.size()) {
				continue;
			}
			const String target = args[arg_index].strip_edges();
			if (target.is_empty()) {
				continue;
			}
			if (array_arg) {
				if (target.begins_with("[") && target.ends_with("]")) {
					const String inner = target.substr(1, target.length() - 2).strip_edges();
					if (!inner.is_empty()) {
						const Vector<String> items = _split_top_level_args(inner);
						for (int ii = 0; ii < items.size(); ii++) {
							if (!items[ii].strip_edges().is_empty()) {
								record_call(li + 1, ident, items[ii].strip_edges());
							}
						}
					}
				} else {
					record_call(li + 1, ident, target);
				}
			} else {
				record_call(li + 1, ident, target);
			}
		}
	}
}

static void _walk_scripts(const String &p_root_dir, const String &p_current_dir, int p_depth, ScriptScan &r_scan) {
	if (r_scan.dirs_scanned >= SCAN_MAX_DIRS) {
		r_scan.stop("max_folders");
		return;
	}
	Ref<DirAccess> da = DirAccess::open(p_current_dir);
	if (da.is_null()) {
		r_scan.skip(r_scan.skipped_dirs, _relative_to(p_current_dir, p_root_dir), "unreadable");
		return;
	}
	r_scan.dirs_scanned++;
	da->list_dir_begin();
	Vector<String> subdirs;
	Vector<String> files;
	String name = da->get_next();
	while (!name.is_empty()) {
		if (name == "." || name == "..") {
			name = da->get_next();
			continue;
		}
		if (da->current_is_dir()) {
			subdirs.push_back(name);
		} else if (!_comment_style_for_ext(name.get_extension()).is_empty()) {
			files.push_back(name);
		}
		name = da->get_next();
	}
	da->list_dir_end();

	subdirs.sort();
	files.sort();

	for (int i = 0; i < files.size() && !r_scan.truncated; i++) {
		if (r_scan.files_scanned >= r_scan.max_files) {
			r_scan.stop("max_files");
			return;
		}
		const String full = p_current_dir.path_join(files[i]);
		const String rel = _relative_to(full, p_root_dir);
		String src;
		int64_t size = 0;
		Dictionary read_error;
		if (!justamcp_read_utf8_within_limit(full, JUSTAMCP_MAX_SYNC_READ_BYTES, src, size, read_error)) {
			r_scan.skip(r_scan.skipped_files, rel, size < 0 ? "unreadable" : "too_large");
			continue;
		}
		r_scan.files_scanned++;
		_scan_script_calls(rel, src, _comment_style_for_ext(files[i].get_extension()), r_scan);
	}

	for (int i = 0; i < subdirs.size() && !r_scan.truncated; i++) {
		const String sub_path = p_current_dir.path_join(subdirs[i]);
		const String rel = _relative_to(sub_path, p_root_dir);
		String reason;
		if (subdirs[i].begins_with(".")) {
			reason = "hidden";
		} else if (subdirs[i] == "node_modules") {
			reason = "node_modules";
		} else if (rel == "addons/blazium_games") {
			reason = "blazium_games_plugin";
		} else if (da->is_link(sub_path)) {
			reason = "link";
		} else if (FileAccess::exists(sub_path.path_join(".gdignore"))) {
			reason = "gdignore";
		} else if (p_depth >= SCAN_MAX_DEPTH) {
			r_scan.stop("max_depth");
			return;
		}
		if (!reason.is_empty()) {
			r_scan.skip(r_scan.skipped_dirs, rel, reason);
			continue;
		}
		_walk_scripts(p_root_dir, sub_path, p_depth + 1, r_scan);
	}
}

static void _restore_settings(ProjectSettings *p_ps, const Vector<LocalSettingUndoEntry> &p_entries) {
	for (int i = p_entries.size() - 1; i >= 0; i--) {
		if (p_entries[i].had_previous) {
			p_ps->set_setting(p_entries[i].key, p_entries[i].previous_value);
		} else {
			p_ps->clear(p_entries[i].key);
		}
	}
}

// Returns why a change gives players less protection or collects more about them, or an empty string.
static String _weakening_reason(const String &p_key, const LocalSettingUndoEntry &p_entry, const Variant &p_value) {
	const Variant &previous = p_entry.previous_value;
	if (p_key == "application/analytics/endpoint") {
		const String current = p_entry.had_previous ? String(previous).strip_edges() : String();
		return String(p_value).strip_edges() == current ? String() : String("Player events will be sent to a different address.");
	}
	static const struct {
		const char *key;
		bool fallback;
		const char *reason;
	} k_protections[] = {
		{ "application/analytics/require_user_consent", true, "Events can be stored and sent before the player agrees." },
		{ "application/analytics/school_project", false, "The limits for school projects no longer apply." },
		{ "application/analytics/anonymous", true, "Events can carry a user ID and user properties." },
		{ "application/analytics/verify_tls", true, "The server's certificate is no longer checked, so others on the network can read events." },
	};
	for (const auto &protection : k_protections) {
		if (p_key == protection.key) {
			const bool current = p_entry.had_previous ? bool(previous) : protection.fallback;
			return current && !bool(p_value) ? String(protection.reason) : String();
		}
	}
	static const struct {
		const char *key;
		const char *reason;
	} k_collections[] = {
		{ "application/analytics/script_errors", "The places and call stacks of script errors are sent." },
		{ "application/analytics/performance/frame", "The lengths of frames are measured and sent." },
		{ "application/analytics/performance/cpu_gpu", "CPU and GPU times are measured and sent." },
		{ "application/analytics/performance/rendering", "Draw calls and video memory are measured and sent." },
		{ "application/analytics/performance/memory", "Memory use is measured and sent." },
		{ "application/analytics/performance/network", "Ping, packet loss and the number of peers are measured and sent." },
		{ "application/analytics/performance/loading", "Start and loading times are measured and sent." },
		{ "application/analytics/performance/custom", "The numbers that the game measures itself are sent." },
		{ "application/analytics/performance/gpu_driver", "The version of the graphics driver is sent." },
	};
	for (const auto &collection : k_collections) {
		if (p_key == collection.key) {
			const bool current = p_entry.had_previous && bool(previous);
			return !current && bool(p_value) ? String(collection.reason) : String();
		}
	}
	return String();
}

static Dictionary _inspect_template_support(ProjectSettings *p_ps) {
	Dictionary support;
#ifdef MODULE_ANALYTICS_ENABLED
	support["analytics_module_compiled"] = true;
#else
	support["analytics_module_compiled"] = false;
#endif
	bool templates_dir_exists = false;
	String templates_dir;
	if (EditorPaths::get_singleton()) {
		templates_dir = EditorPaths::get_singleton()->get_data_dir().path_join("export_templates");
		templates_dir_exists = DirAccess::dir_exists_absolute(templates_dir);
	}
	support["templates_dir_exists"] = templates_dir_exists;

	Array presets;
	const String app_id = _setting_string(p_ps, "application/analytics/app_id", String()).strip_edges();
	const String build_id = _setting_string(p_ps, "application/analytics/build_id", String()).strip_edges();
	const bool analytics_enabled = _setting_bool(p_ps, "application/analytics/enabled", false);

	Ref<ConfigFile> cfg;
	cfg.instantiate();
	if (FileAccess::exists("res://export_presets.cfg") && cfg->load("res://export_presets.cfg") == OK) {
		const Vector<String> sections = cfg->get_sections();
		for (int i = 0; i < sections.size(); i++) {
			const String &sec = sections[i];
			if (!sec.begins_with("preset.") || sec.contains(".options")) {
				continue;
			}
			Dictionary preset_info;
			const String pname = String(cfg->get_value(sec, "name", sec));
			const String platform = String(cfg->get_value(sec, "platform", ""));
			preset_info["name"] = pname;
			preset_info["platform"] = platform;

			Array warnings;
			// Null when nobody can tell. The warning says why.
			Variant supported;
			String problem;
			const String template_path = JustAMCPTemplateCheck::find_template(cfg, sec, problem);
			if (!template_path.is_empty()) {
				const JustAMCPTemplateCheck::Result result = JustAMCPTemplateCheck::inspect(template_path, problem);
				if (result != JustAMCPTemplateCheck::UNKNOWN) {
					supported = result == JustAMCPTemplateCheck::HAS_ANALYTICS;
				}
			}
			preset_info["template"] = template_path;
			preset_info["analytics_supported"] = supported;
			if (!problem.is_empty()) {
				warnings.push_back(problem);
			}
			if (analytics_enabled && app_id.is_empty()) {
				warnings.push_back("application/analytics/app_id is empty.");
			}
			if (analytics_enabled && build_id.is_empty()) {
				warnings.push_back("application/analytics/build_id is empty.");
			}
			preset_info["warnings"] = warnings;
			presets.push_back(preset_info);
		}
	}
	support["presets"] = presets;
	support["preset_count"] = presets.size();
	return support;
}

} // namespace

bool JustAMCPAnalyticsTools::handles(const String &p_tool_name) {
	return p_tool_name == "analytics_status" ||
			p_tool_name == "analytics_configure" ||
			p_tool_name == "analytics_find_events" ||
			p_tool_name == "analytics_watch";
}

Dictionary JustAMCPAnalyticsTools::execute(const String &p_tool_name, const Dictionary &p_args) {
	if (p_tool_name == "analytics_status") {
		return analytics_status(p_args);
	}
	if (p_tool_name == "analytics_configure") {
		return analytics_configure(p_args);
	}
	if (p_tool_name == "analytics_find_events") {
		return analytics_find_events(p_args);
	}
	if (p_tool_name == "analytics_watch") {
		return analytics_watch(p_args);
	}
	return _make_error("Unknown analytics tool: " + p_tool_name);
}

Dictionary JustAMCPAnalyticsTools::analytics_status(const Dictionary &p_args) {
	ProjectSettings *ps = ProjectSettings::get_singleton();
	if (!ps) {
		return _make_error("ProjectSettings singleton is unavailable.");
	}

	String q_err;
	const String queue_dir = _resolve_local_queue_dir(p_args, q_err);
	if (!q_err.is_empty()) {
		return _make_error(q_err);
	}

	bool module_present = false;
	String runtime_consent;
	String resolved_app_id;
	String resolved_build_id;
#ifdef MODULE_ANALYTICS_ENABLED
	if (Analytics::get_singleton()) {
		module_present = true;
		// In the editor these are the editor's own consent and IDs.
		if (!_is_editor_process()) {
			runtime_consent = Analytics::get_singleton()->get_consent();
			resolved_app_id = Analytics::get_singleton()->get_app_id();
			resolved_build_id = Analytics::get_singleton()->get_build_id();
		}
	}
#endif
	if (!module_present && Engine::get_singleton() && Engine::get_singleton()->has_singleton("Analytics")) {
		module_present = true;
	}

	const bool plugin_present = FileAccess::exists("res://addons/blazium_games/plugin.cfg") ||
			FileAccess::exists("res://addons/blazium_games/blazium_games.gd");
	bool plugin_enabled = false;
	if (ps->has_setting("editor_plugins/enabled")) {
		const PackedStringArray enabled_plugins = ps->get_setting("editor_plugins/enabled");
		for (int i = 0; i < enabled_plugins.size(); i++) {
			if (enabled_plugins[i].contains("blazium_games")) {
				plugin_enabled = true;
				break;
			}
		}
	}

	Dictionary consent;
	consent["require_user_consent"] = _setting_bool(ps, "application/analytics/require_user_consent", true);
	consent["school_project"] = _setting_bool(ps, "application/analytics/school_project", false);
	consent["anonymous"] = _setting_bool(ps, "application/analytics/anonymous", true);
	consent["install_health"] = _setting_bool(ps, "application/analytics/install_health", false);
	consent["record_crash_events"] = _setting_bool(ps, "application/analytics/record_crash_events", false);
	if (!runtime_consent.is_empty()) {
		consent["runtime_consent"] = runtime_consent;
	}

	Dictionary performance;
	for (const char *name : { "frame", "cpu_gpu", "rendering", "memory", "network", "loading", "custom", "gpu_driver" }) {
		performance[name] = _setting_bool(ps, String("application/analytics/performance/") + name, false);
	}
	performance["frame_window_sec"] = ps->get_setting("application/analytics/performance/frame_window_sec", 60);
	performance["level_window_sec"] = ps->get_setting("application/analytics/performance/level_window_sec", 300);

	Dictionary ids;
	ids["app_id"] = _setting_string(ps, "application/analytics/app_id", String());
	ids["build_id"] = _setting_string(ps, "application/analytics/build_id", String());
	ids["game_uid"] = _setting_string(ps, "blazium/game/game_uid", String());
	ids["app_version"] = _setting_string(ps, "application/analytics/app_version", _setting_string(ps, "application/config/version", String()));
	ids["build_channel"] = _setting_string(ps, "application/analytics/build_channel", "release");
	if (!resolved_app_id.is_empty()) {
		ids["resolved_app_id"] = resolved_app_id;
	}
	if (!resolved_build_id.is_empty()) {
		ids["resolved_build_id"] = resolved_build_id;
	}

	Dictionary out;
	out["ok"] = true;
	out["module_present"] = module_present;
	out["plugin_present"] = plugin_present;
	out["plugin_enabled"] = plugin_enabled;
	out["plugin_path"] = plugin_present ? String("res://addons/blazium_games") : String();
	out["enabled"] = _setting_bool(ps, "application/analytics/enabled", false);
	out["ids"] = ids;
	out["app_id"] = ids["app_id"];
	out["build_id"] = ids["build_id"];
	out["endpoint"] = _setting_string(ps, "application/analytics/endpoint", String());
	out["consent"] = consent;
	out["performance"] = performance;
	out["script_errors"] = _setting_bool(ps, "application/analytics/script_errors", false);
	out["test_mode"] = _setting_bool(ps, "application/analytics/test_mode", false);
	out["test_mode_in_editor"] = _setting_bool(ps, "application/analytics/test_mode_in_editor", true);
	out["template_support"] = _inspect_template_support(ps);
	out["queue_dir"] = queue_dir;
	out["queue_size"] = _count_local_queue(queue_dir);
	if (_is_editor_process()) {
		out["note"] = "These are the project settings and the queue file of the game. The choice that a player made in the running game is not read.";
	}
	out["network_io"] = false;
	return out;
}

Dictionary JustAMCPAnalyticsTools::analytics_configure(const Dictionary &p_args) {
	ProjectSettings *ps = ProjectSettings::get_singleton();
	if (!ps) {
		return _make_error("ProjectSettings singleton is unavailable.");
	}

	struct SettingMapping {
		const char *arg_name;
		const char *setting_key;
		Variant::Type expected_type;
		int min = 1;
		int max = 120;
	};
	static const SettingMapping k_mappings[] = {
		{ "enabled", "application/analytics/enabled", Variant::BOOL },
		{ "app_id", "application/analytics/app_id", Variant::STRING },
		{ "build_id", "application/analytics/build_id", Variant::STRING },
		{ "app_version", "application/analytics/app_version", Variant::STRING },
		{ "build_channel", "application/analytics/build_channel", Variant::STRING },
		{ "endpoint", "application/analytics/endpoint", Variant::STRING },
		{ "require_user_consent", "application/analytics/require_user_consent", Variant::BOOL },
		{ "school_project", "application/analytics/school_project", Variant::BOOL },
		{ "anonymous", "application/analytics/anonymous", Variant::BOOL },
		{ "install_health", "application/analytics/install_health", Variant::BOOL },
		{ "record_crash_events", "application/analytics/record_crash_events", Variant::BOOL },
		{ "timeout_sec", "application/analytics/timeout_sec", Variant::INT },
		{ "verify_tls", "application/analytics/verify_tls", Variant::BOOL },
		{ "test_mode", "application/analytics/test_mode", Variant::BOOL },
		{ "test_mode_in_editor", "application/analytics/test_mode_in_editor", Variant::BOOL },
		{ "script_errors", "application/analytics/script_errors", Variant::BOOL },
		{ "performance_cpu_gpu", "application/analytics/performance/cpu_gpu", Variant::BOOL },
		{ "performance_frame", "application/analytics/performance/frame", Variant::BOOL },
		{ "performance_rendering", "application/analytics/performance/rendering", Variant::BOOL },
		{ "performance_memory", "application/analytics/performance/memory", Variant::BOOL },
		{ "performance_network", "application/analytics/performance/network", Variant::BOOL },
		{ "performance_loading", "application/analytics/performance/loading", Variant::BOOL },
		{ "performance_custom", "application/analytics/performance/custom", Variant::BOOL },
		{ "performance_gpu_driver", "application/analytics/performance/gpu_driver", Variant::BOOL },
		{ "performance_frame_window_sec", "application/analytics/performance/frame_window_sec", Variant::INT, 10, 3600 },
		{ "performance_level_window_sec", "application/analytics/performance/level_window_sec", Variant::INT, 10, 3600 },
		{ "game_uid", "blazium/game/game_uid", Variant::STRING },
		{ nullptr, nullptr, Variant::NIL },
	};

	Dictionary source = p_args;
	if (p_args.has("settings") && p_args["settings"].get_type() == Variant::DICTIONARY) {
		Dictionary merged = p_args.duplicate();
		const Dictionary nested = p_args["settings"];
		const Array nkeys = nested.keys();
		for (int i = 0; i < nkeys.size(); i++) {
			merged[nkeys[i]] = nested[nkeys[i]];
		}
		source = merged;
	}

	Vector<String> change_keys;
	Vector<Variant> change_values;
	Vector<LocalSettingUndoEntry> undo_entries;

	for (int i = 0; k_mappings[i].arg_name != nullptr; i++) {
		const String arg_name(k_mappings[i].arg_name);
		const String setting_key(k_mappings[i].setting_key);
		if (!source.has(arg_name) && !source.has(setting_key)) {
			continue;
		}
		Variant val = source.has(arg_name) ? source[arg_name] : source[setting_key];
		if (k_mappings[i].expected_type == Variant::BOOL) {
			if (val.get_type() != Variant::BOOL) {
				return _make_error("Expected boolean for '" + arg_name + "'.");
			}
		} else if (k_mappings[i].expected_type == Variant::STRING) {
			if (val.get_type() != Variant::STRING) {
				return _make_error("Expected string for '" + arg_name + "'.");
			}
		} else if (k_mappings[i].expected_type == Variant::INT) {
			if (val.get_type() != Variant::INT && val.get_type() != Variant::FLOAT) {
				return _make_error("Expected number for '" + arg_name + "'.");
			}
			const int clamped = CLAMP(int(val), k_mappings[i].min, k_mappings[i].max);
			val = clamped;
		}

		LocalSettingUndoEntry entry;
		entry.key = setting_key;
		entry.had_previous = ps->has_setting(setting_key);
		if (entry.had_previous) {
			entry.previous_value = ps->get_setting(setting_key);
		}
		change_keys.push_back(setting_key);
		change_values.push_back(val);
		undo_entries.push_back(entry);
	}

	if (change_keys.is_empty()) {
		return _make_error("Provide at least one analytics setting to configure (for example enabled, app_id, build_id, require_user_consent, anonymous, endpoint, game_uid).");
	}

	Dictionary weakened;
	for (int i = 0; i < change_keys.size(); i++) {
		const String reason = _weakening_reason(change_keys[i], undo_entries[i], change_values[i]);
		if (!reason.is_empty()) {
			weakened[change_keys[i]] = reason;
		}
	}
	const Variant confirm = p_args.get("confirm", false);
	if (!weakened.is_empty() && !(confirm.get_type() == Variant::BOOL && bool(confirm))) {
		Dictionary out = _make_error("These changes give players less protection or collect more about them. Nothing was changed. Ask the user, then retry with confirm=true.");
		out["requires_confirmation"] = true;
		out["warnings"] = weakened;
		out["saved"] = false;
		return out;
	}

	const bool do_save = bool(p_args.get("save", true));
	for (int i = 0; i < change_keys.size(); i++) {
		ps->set_setting(change_keys[i], change_values[i]);
	}
	if (do_save) {
		const Error save_error = ps->save();
		if (save_error != OK) {
			_restore_settings(ps, undo_entries);
			Dictionary out = _make_error(vformat("Could not save project.godot (error %d). The settings were put back.", int(save_error)));
			out["saved"] = false;
			return out;
		}
	}

	String undo_backend = "local_undo_stack";
	EditorUndoRedoManager *undo = EditorUndoRedoManager::get_singleton();
	if (undo && Thread::is_main_thread()) {
		undo_backend = "editor_undo_redo";
		undo->create_action(String("Configure Analytics Settings [") + JustAMCPAgentPolicy::current_session_id() + "]", UndoRedo::MERGE_DISABLE, ps);
		for (int i = 0; i < change_keys.size(); i++) {
			undo->add_do_method(ps, "set_setting", change_keys[i], change_values[i]);
			if (undo_entries[i].had_previous) {
				undo->add_undo_method(ps, "set_setting", change_keys[i], undo_entries[i].previous_value);
			} else {
				undo->add_undo_method(ps, "clear", change_keys[i]);
			}
		}
		if (do_save) {
			undo->add_do_method(ps, "save");
			undo->add_undo_method(ps, "save");
		}
		// The change is already applied, so that a failed save can be reported.
		undo->commit_action(false);
	} else {
		LocalConfigureUndoBatch batch;
		batch.entries = undo_entries;
		batch.saved = do_save;
		MutexLock lock(g_local_undo_mutex);
		g_local_undo_stack.push_back(batch);
	}

	Dictionary updated;
	Dictionary previous;
	for (int i = 0; i < change_keys.size(); i++) {
		updated[change_keys[i]] = change_values[i];
		if (undo_entries[i].had_previous) {
			previous[change_keys[i]] = undo_entries[i].previous_value;
		} else {
			previous[change_keys[i]] = Variant();
		}
	}

	Dictionary out;
	out["ok"] = true;
	out["updated"] = updated;
	out["previous"] = previous;
	out["updated_count"] = change_keys.size();
	out["saved"] = do_save;
	if (!weakened.is_empty()) {
		out["warnings"] = weakened;
	}
	out["undo_supported"] = true;
	out["undo_backend"] = undo_backend;
	out["network_io"] = false;
	return out;
}

bool JustAMCPAnalyticsTools::can_undo_configure() {
	if (EditorUndoRedoManager *undo = EditorUndoRedoManager::get_singleton()) {
		if (undo->has_undo()) {
			return true;
		}
	}
	MutexLock lock(g_local_undo_mutex);
	return !g_local_undo_stack.is_empty();
}

bool JustAMCPAnalyticsTools::undo_last_configure() {
	if (EditorUndoRedoManager *undo = EditorUndoRedoManager::get_singleton()) {
		if (undo->has_undo()) {
			return undo->undo();
		}
	}
	LocalConfigureUndoBatch batch;
	{
		MutexLock lock(g_local_undo_mutex);
		if (g_local_undo_stack.is_empty()) {
			return false;
		}
		batch = g_local_undo_stack[g_local_undo_stack.size() - 1];
		g_local_undo_stack.remove_at(g_local_undo_stack.size() - 1);
	}
	ProjectSettings *ps = ProjectSettings::get_singleton();
	if (!ps) {
		return false;
	}
	_restore_settings(ps, batch.entries);
	return !batch.saved || ps->save() == OK;
}

void JustAMCPAnalyticsTools::clear_local_undo_history() {
	MutexLock lock(g_local_undo_mutex);
	g_local_undo_stack.clear();
}

Dictionary JustAMCPAnalyticsTools::analytics_find_events(const Dictionary &p_args) {
	String dir = String(p_args.get("dir", "res://")).strip_edges();
	if (dir.is_empty()) {
		dir = "res://";
	}
	String canon_dir;
	String path_err;
	if (!justamcp_canonical_sandbox_path(dir, canon_dir, path_err)) {
		return _make_error(path_err);
	}
	if (!DirAccess::exists(canon_dir)) {
		return _make_error("Directory not found: " + canon_dir);
	}
	if (_path_has_link(canon_dir)) {
		return _make_error("Linked folders are not followed: " + canon_dir);
	}

	const bool include_builtins = bool(p_args.get("include_builtins", true));
	ScriptScan scan;
	scan.max_files = CLAMP(int(p_args.get("max_files", 5000)), 1, 20000);
	scan.max_results = CLAMP(int(p_args.get("max_results", 1000)), 1, 5000);
	Array builtin_list;
	if (include_builtins) {
		for (int i = 0; k_builtin_events[i] != nullptr; i++) {
			scan.builtins.insert(k_builtin_events[i]);
			builtin_list.push_back(String(k_builtin_events[i]));
		}
		for (int i = 0; k_lifecycle_events[i] != nullptr; i++) {
			scan.lifecycle.insert(k_lifecycle_events[i]);
		}
	}

	Array schema_files;

	// Load explicit schemas_path if supplied, otherwise auto-discover in canon_dir.
	const String explicit_schema = String(p_args.get("schemas_path", "")).strip_edges();
	if (!explicit_schema.is_empty()) {
		String canon_schema;
		String schema_err;
		if (!justamcp_canonical_sandbox_path(explicit_schema, canon_schema, schema_err)) {
			return _make_error(schema_err);
		}
		if (!FileAccess::exists(canon_schema)) {
			return _make_error("Schema file not found: " + canon_schema);
		}
		_extract_schema_names_from_json(canon_schema, scan.registered);
		schema_files.push_back(canon_schema);
	} else {
		for (int i = 0; k_default_schema_candidates[i] != nullptr; i++) {
			const String cand = canon_dir.path_join(k_default_schema_candidates[i]);
			if (FileAccess::exists(cand)) {
				_extract_schema_names_from_json(cand, scan.registered);
				schema_files.push_back(cand);
			}
		}
	}

	// Optional caller-supplied registered event list (for example from hosted list_event_schemas).
	if (p_args.has("registered_events") && p_args["registered_events"].get_type() == Variant::ARRAY) {
		const Array extra = p_args["registered_events"];
		for (int i = 0; i < extra.size(); i++) {
			const String n = String(extra[i]).strip_edges().to_lower();
			if (!n.is_empty()) {
				scan.registered.insert(n);
			}
		}
	}

	Vector<String> registered_sorted;
	for (const String &n : scan.registered) {
		registered_sorted.push_back(n);
	}
	registered_sorted.sort();
	Array registered_list;
	for (int i = 0; i < registered_sorted.size(); i++) {
		registered_list.push_back(registered_sorted[i]);
	}

	HashSet<String> known_set;
	for (const String &n : scan.builtins) {
		known_set.insert(n);
	}
	for (const String &n : scan.lifecycle) {
		known_set.insert(n);
	}
	for (const String &n : scan.registered) {
		known_set.insert(n);
	}
	for (const String &n : known_set) {
		scan.all_known.push_back(n);
	}
	scan.all_known.sort();

	_walk_scripts(canon_dir, canon_dir, 0, scan);
	const bool complete = !scan.truncated && scan.skipped_files.is_empty();

	Dictionary out;
	out["ok"] = true;
	out["dir"] = canon_dir;
	out["all_valid"] = complete && scan.unregistered.is_empty();
	out["files_scanned"] = scan.files_scanned;
	out["truncated"] = scan.truncated;
	if (scan.truncated) {
		out["truncated_reason"] = scan.truncated_reason;
	}
	out["skipped_dirs"] = scan.skipped_dirs;
	out["skipped_files"] = scan.skipped_files;
	out["schema_files"] = schema_files;
	out["builtin_events"] = builtin_list;
	out["registered_events"] = registered_list;
	out["calls"] = scan.calls;
	out["unregistered"] = scan.unregistered;
	out["dynamic_calls"] = scan.dynamic_calls;
	out["call_count"] = scan.calls.size();
	out["unregistered_count"] = scan.unregistered.size();
	out["network_io"] = false;
	return out;
}

Dictionary JustAMCPAnalyticsTools::analytics_watch(const Dictionary &p_args) {
	String q_err;
	const String queue_dir = _resolve_local_queue_dir(p_args, q_err);
	if (!q_err.is_empty()) {
		return _make_error(q_err);
	}

	// The game runs in its own process. In the editor, the runtime singleton
	// belongs to the editor and knows nothing about the game.
	const bool explicit_dir = p_args.has("queue_dir") && !String(p_args["queue_dir"]).strip_edges().is_empty();
	if (!explicit_dir && !_is_editor_process() && JustAMCPRuntime::get_singleton()) {
		Dictionary rt = JustAMCPRuntime::get_singleton()->execute_command("analytics_watch", p_args);
		if (bool(rt.get("ok", false))) {
			rt["network_io"] = false;
			return rt;
		}
	}

	Dictionary out = justamcp_analytics_watch_page(_load_jsonl_events(queue_dir), p_args);
	out["ok"] = true;
	out["queue_dir"] = queue_dir;
	out["source"] = "local_queue";
	out["network_io"] = false;
	return out;
}

#endif
