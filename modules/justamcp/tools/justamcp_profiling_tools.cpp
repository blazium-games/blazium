/**************************************************************************/
/*  justamcp_profiling_tools.cpp                                          */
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

#include "justamcp_profiling_tools.h"

#include "../justamcp_mcp_tool_macros.h"
#include "../justamcp_perf_collector.h"
#include "../justamcp_tool_context.h"
#include "justamcp_debugger_tools.h"

#include "core/config/project_settings.h"
#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "core/os/mutex.h"
#include "core/os/os.h"
#include "core/os/time.h"
#include "core/string/regex.h"
#include "core/templates/hash_map.h"
#include "editor/debugger/script_editor_debugger.h"
#include "editor/file_system/editor_paths.h"
#include "editor/settings/editor_settings.h"
#include "main/performance.h"

#include "modules/modules_enabled.gen.h"

#ifdef MODULE_CRASH_REPORTER_ENABLED
#include "modules/crash_reporter/crash_reporter.h"
#include "modules/crash_reporter/crash_reporter_util.h"
#endif

#ifdef MODULE_ANALYTICS_ENABLED
#include "modules/analytics/analytics.h"
#endif

namespace {

static constexpr int k_max_stored_captures = 32;

static Mutex g_capture_history_mutex;
static HashMap<String, Dictionary> g_capture_history;
static Vector<String> g_capture_history_order;

#ifdef TESTS_ENABLED
static JustAMCPProfilingTools::GameRunningFn g_test_running_fn = nullptr;
static JustAMCPProfilingTools::GameCommandTransportFn g_test_cmd_fn = nullptr;
static JustAMCPProfilingTools::PerfProgressFn g_test_progress_fn = nullptr;
static void *g_test_transport_userdata = nullptr;
static String g_test_project_crash_dir;
static String g_test_editor_crash_dir;
#endif

static void _store_capture(const Dictionary &p_capture) {
	const String cap_id = String(p_capture.get("capture_id", ""));
	if (cap_id.is_empty()) {
		return;
	}
	MutexLock lock(g_capture_history_mutex);
	if (!g_capture_history.has(cap_id)) {
		g_capture_history_order.push_back(cap_id);
	}
	g_capture_history[cap_id] = p_capture.duplicate(true);
	while (g_capture_history_order.size() > k_max_stored_captures) {
		const String oldest = g_capture_history_order[0];
		g_capture_history_order.remove_at(0);
		g_capture_history.erase(oldest);
	}
}

static bool _lookup_capture(const String &p_capture_id, Dictionary &r_out) {
	if (p_capture_id.is_empty()) {
		return false;
	}
	MutexLock lock(g_capture_history_mutex);
	if (!g_capture_history.has(p_capture_id)) {
		return false;
	}
	r_out = g_capture_history[p_capture_id].duplicate(true);
	return true;
}

static Dictionary _get_last_progress_for_capture(const String &p_capture_id) {
#ifdef TESTS_ENABLED
	if (g_test_progress_fn) {
		return g_test_progress_fn(p_capture_id, g_test_transport_userdata);
	}
#endif
	return JustAMCPDebuggerBridge::get_last_perf_progress(p_capture_id);
}

#ifdef MODULE_CRASH_REPORTER_ENABLED
static String _upload_mode_name(int p_mode) {
	switch (p_mode) {
		case 0:
			return "disabled";
		case 1:
			return "in_engine";
		case 2:
			return "sidecar";
		case 3:
			return "both";
		default:
			return "unknown";
	}
}
#endif

static String _scrub_home_paths(const String &p_text) {
	if (p_text.is_empty()) {
		return p_text;
	}
	String out = p_text;
	const char *path_patterns[] = {
		R"((?i)[A-Za-z]:\\Users\\[^\\/\s"']+)",
		R"((?i)[A-Za-z]:/Users/[^\\/\s"']+)",
		R"(/Users/[^/\s"']+)",
		R"(/home/[^/\s"']+)",
	};
	for (const char *pat : path_patterns) {
		Ref<RegEx> re = RegEx::create_from_string(pat);
		if (re.is_valid() && re->is_valid()) {
			out = re->sub(out, "<home>", true);
		}
	}
	return out;
}

static String _redact_with_core_regex(const String &p_text) {
	if (p_text.is_empty()) {
		return p_text;
	}
	String out = p_text;
	// Match CrashReporterUtil::redact_log patterns when crash_reporter_util checks legacy MODULE_REGEX_ENABLED.
	const char *patterns[] = {
		R"(eyJ[A-Za-z0-9_\-]{8,}\.[A-Za-z0-9_\-]{8,}(?:\.[A-Za-z0-9_\-]*)?)",
		R"(\bbgames_[A-Za-z0-9_\-]+)",
		R"((?i)[?&](?:t|s|token)=[^&\s]+)",
		R"(\b7656119\d{10}\b)",
		R"re((?i)"?discord_id"?\s*[:=]\s*"?[^"\s,&]+)re",
		R"((?i)bearer\s+[A-Za-z0-9._\-+/=]{8,})",
		R"((?i)(?:api[_-]?key|x-api-key|x-crash-authorization|x-ingest-secret)\s*[:=]\s*\S+)",
		R"((?i)(?:session|connect\.sid|auth_token|jwt)=[^;\s]+)",
		R"([A-Za-z0-9._%+\-]+@[A-Za-z0-9.\-]+\.[A-Za-z]{2,})",
	};
	for (const char *pat : patterns) {
		Ref<RegEx> re = RegEx::create_from_string(pat);
		if (re.is_null() || !re->is_valid()) {
			return String();
		}
		out = re->sub(out, "<redacted>", true);
	}
	return out;
}

#ifdef MODULE_CRASH_REPORTER_ENABLED
static Variant _redact_variant_recursive(const Variant &p_val, int p_depth = 0) {
	if (p_depth > 8) {
		return p_val;
	}
	switch (p_val.get_type()) {
		case Variant::STRING:
			return JustAMCPProfilingTools::redact_local_text(String(p_val));
		case Variant::DICTIONARY: {
			Dictionary src = p_val;
			Dictionary dst;
			Array keys = src.keys();
			for (int i = 0; i < keys.size(); i++) {
				const Variant k = keys[i];
				const String ks = String(k).to_lower();
				if (ks == "preview_jpeg" || ks == "dump" || ks == "dump_bytes" || ks == "minidump") {
					continue;
				}
				dst[k] = _redact_variant_recursive(src[k], p_depth + 1);
			}
			return dst;
		}
		case Variant::ARRAY: {
			Array src = p_val;
			Array dst;
			for (int i = 0; i < src.size(); i++) {
				dst.push_back(_redact_variant_recursive(src[i], p_depth + 1));
			}
			return dst;
		}
		default:
			return p_val;
	}
}

static String _format_unix_iso(uint64_t p_unix_sec) {
	if (p_unix_sec == 0 || !Time::get_singleton()) {
		return String();
	}
	return Time::get_singleton()->get_datetime_string_from_unix_time(int64_t(p_unix_sec), false) + "Z";
}

static String _extract_report_kind(const Dictionary &p_meta, const String &p_dump_path) {
	if (p_meta.has("kind") && !String(p_meta["kind"]).is_empty()) {
		return String(p_meta["kind"]);
	}
	if (p_meta.has("metadata") && p_meta["metadata"].get_type() == Variant::DICTIONARY) {
		Dictionary nested = p_meta["metadata"];
		if (nested.has("kind") && !String(nested["kind"]).is_empty()) {
			return String(nested["kind"]);
		}
	}
	const String fname = p_dump_path.get_file().to_lower();
	if (fname.begins_with("script-") || fname.ends_with(".script")) {
		return "script_error";
	}
	if (fname.begins_with("hang-")) {
		return "hang";
	}
	return "native";
}

static String _extract_report_scene(const Dictionary &p_meta) {
	if (p_meta.has("scene") && !String(p_meta["scene"]).is_empty()) {
		return String(p_meta["scene"]);
	}
	if (p_meta.has("context") && p_meta["context"].get_type() == Variant::DICTIONARY) {
		Dictionary ctx = p_meta["context"];
		if (ctx.has("scene") && !String(ctx["scene"]).is_empty()) {
			return String(ctx["scene"]);
		}
	}
	if (p_meta.has("metadata") && p_meta["metadata"].get_type() == Variant::DICTIONARY) {
		Dictionary nested = p_meta["metadata"];
		if (nested.has("scene") && !String(nested["scene"]).is_empty()) {
			return String(nested["scene"]);
		}
		if (nested.has("context") && nested["context"].get_type() == Variant::DICTIONARY) {
			Dictionary ctx = nested["context"];
			if (ctx.has("scene") && !String(ctx["scene"]).is_empty()) {
				return String(ctx["scene"]);
			}
		}
	}
	return String();
}

static String _extract_report_build(const Dictionary &p_meta) {
	String build = String(p_meta.get("build_id", ""));
	if (build.is_empty()) {
		build = String(p_meta.get("app_version", ""));
	}
	return build;
}

static String _extract_report_date(const Dictionary &p_meta, const String &p_dump_path) {
	String date = String(p_meta.get("timestamp", p_meta.get("created_at", p_meta.get("date", ""))));
	if (!date.is_empty()) {
		return date;
	}
	if (!p_dump_path.is_empty() && FileAccess::exists(p_dump_path)) {
		return _format_unix_iso(FileAccess::get_modified_time(p_dump_path));
	}
	return String();
}
#endif

static bool _validate_crash_id(const String &p_id) {
	if (p_id.is_empty() || p_id.length() > 160) {
		return false;
	}
	if (p_id.contains("/") || p_id.contains("\\") || p_id.contains("..")) {
		return false;
	}
	for (int i = 0; i < p_id.length(); i++) {
		if (p_id[i] < 32) {
			return false;
		}
	}
	return true;
}

static bool _resolve_target_process(const Dictionary &p_params, bool p_default_editor, String &r_target, Dictionary &r_error_out) {
	const String requested = String(p_params.get("target", "")).strip_edges().to_lower();
	if (!requested.is_empty() && requested != "game" && requested != "editor") {
		r_error_out = MCP_INVALID_PARAMS("Parameter 'target' must be 'game' or 'editor'.");
		return false;
	}
	if (!requested.is_empty()) {
		r_target = requested;
		return true;
	}
	if (p_default_editor) {
		r_target = "editor";
		return true;
	}
	r_target = JustAMCPProfilingTools::is_game_running() ? "game" : "editor";
	return true;
}

static bool _fetch_monitors_for_target(
		const Dictionary &p_params,
		bool p_default_editor,
		Dictionary &r_monitors,
		Dictionary &r_meta,
		Dictionary &r_error_out) {
	String target;
	if (!_resolve_target_process(p_params, p_default_editor, target, r_error_out)) {
		return false;
	}
	const bool running = JustAMCPProfilingTools::is_game_running();
	r_meta["target"] = target;
	r_meta["game_running"] = running;

	if (target == "game") {
		if (!running) {
			Dictionary err_data;
			err_data["target"] = "game";
			err_data["measured_process"] = "none";
			err_data["game_running"] = false;
			r_error_out = MCP_ERROR_DATA(-32000, "No running game session. Start Play Mode or pass target='editor' to inspect the editor process.", err_data);
			return false;
		}
		Dictionary reply;
		String err_msg;
		bool disconnected = false;
		if (!JustAMCPProfilingTools::send_game_command("performance", p_params, 5000, reply, err_msg, &disconnected)) {
			Dictionary err_data;
			err_data["target"] = "game";
			err_data["measured_process"] = "none";
			err_data["disconnected"] = disconnected;
			r_error_out = MCP_ERROR_DATA(-32000, err_msg.is_empty() ? "Failed to query performance monitors from running game." : err_msg, err_data);
			return false;
		}
		if (reply.has("ok") && !bool(reply["ok"])) {
			r_error_out = reply;
			return false;
		}
		if (reply.has("monitors") && reply["monitors"].get_type() == Variant::DICTIONARY) {
			r_monitors = reply["monitors"];
		} else if (reply.has("data") && reply["data"].get_type() == Variant::DICTIONARY) {
			r_monitors = reply["data"];
		} else {
			r_monitors = reply;
		}
		r_meta["measured_process"] = String(reply.get("measured_process", "game"));
		r_meta["headless"] = bool(reply.get("headless", false));
		r_meta["scene"] = String(reply.get("scene", ""));
		if (reply.has("vsync_mode")) {
			r_meta["vsync_mode"] = reply["vsync_mode"];
		}
		if (reply.has("max_fps")) {
			r_meta["max_fps"] = reply["max_fps"];
		}
		if (reply.has("input_latency")) {
			r_meta["input_latency"] = reply["input_latency"];
		}
		return true;
	}

	Dictionary snapshot = JustAMCPPerfCollector::build_performance_monitors_snapshot(p_params);
	if (!bool(snapshot.get("ok", false))) {
		r_error_out = MCP_ERROR(-32603, String(snapshot.get("error", "Performance monitors are not available")));
		return false;
	}
	r_monitors = snapshot.get("monitors", Dictionary());
	r_meta["measured_process"] = "editor";
	r_meta["headless"] = bool(snapshot.get("headless", JustAMCPPerfCollector::is_headless()));
	r_meta["scene"] = String(snapshot.get("scene", ""));
	r_meta["vsync_mode"] = snapshot.get("vsync_mode", "unknown");
	r_meta["max_fps"] = snapshot.get("max_fps", 0);
	r_meta["input_latency"] = snapshot.get("input_latency", Dictionary());
	return true;
}

static double _monitor_double(const Dictionary &p_monitors, const String &p_primary, const String &p_fallback = String(), double p_scale_fallback = 1.0) {
	if (p_monitors.has(p_primary)) {
		return double(p_monitors[p_primary]);
	}
	if (!p_fallback.is_empty() && p_monitors.has(p_fallback)) {
		return double(p_monitors[p_fallback]) * p_scale_fallback;
	}
	return 0.0;
}

static bool _validate_no_debugger_break(Dictionary &r_error_out) {
#ifdef TESTS_ENABLED
	if (g_test_cmd_fn != nullptr) {
		return true;
	}
#endif
	ScriptEditorDebugger *dbg = JustAMCPDebuggerBridge::find_active_debugger();
	if (dbg && dbg->is_breaked()) {
		Dictionary err_data;
		err_data["measured_process"] = "game";
		err_data["breaked"] = true;
		r_error_out = MCP_ERROR_DATA(-32000, "Running game is paused at a debugger breakpoint. Resume execution with blazium_debug_resume before capturing frames.", err_data);
		return false;
	}
	return true;
}

} // namespace

void JustAMCPProfilingTools::_bind_methods() {}

JustAMCPProfilingTools::JustAMCPProfilingTools() {}

JustAMCPProfilingTools::~JustAMCPProfilingTools() {}

bool JustAMCPProfilingTools::is_game_running() {
#ifdef TESTS_ENABLED
	if (g_test_running_fn) {
		return g_test_running_fn(g_test_transport_userdata);
	}
#endif
	return JustAMCPDebuggerBridge::has_active_game_session();
}

bool JustAMCPProfilingTools::send_game_command(const String &p_command, const Dictionary &p_params, int p_timeout_ms, Dictionary &r_reply, String &r_error, bool *r_disconnected) {
#ifdef TESTS_ENABLED
	if (g_test_cmd_fn) {
		return g_test_cmd_fn(p_command, p_params, p_timeout_ms, r_reply, r_error, r_disconnected, g_test_transport_userdata);
	}
#endif
	return JustAMCPDebuggerBridge::send_game_command(p_command, p_params, p_timeout_ms, r_reply, r_error, r_disconnected);
}

String JustAMCPProfilingTools::resolve_crash_directory(const String &p_source) {
	const String src = p_source.strip_edges().to_lower();
	if (src == "editor") {
#ifdef TESTS_ENABLED
		if (!g_test_editor_crash_dir.is_empty()) {
			return g_test_editor_crash_dir;
		}
#endif
#ifdef MODULE_CRASH_REPORTER_ENABLED
		if (CrashReporter *cr = CrashReporter::get_singleton()) {
			return cr->get_crash_directory();
		}
#endif
		if (OS::get_singleton() && OS::get_singleton()->has_environment("BLAZIUM_CRASH_REPORTER_CRASH_DIR")) {
			return OS::get_singleton()->get_environment("BLAZIUM_CRASH_REPORTER_CRASH_DIR");
		}
		String base;
		if (EditorPaths::get_singleton()) {
			base = EditorPaths::get_singleton()->get_data_dir();
		} else if (OS::get_singleton()) {
			base = OS::get_singleton()->get_data_path();
		}
		return base.path_join("crashes");
	}

	// Project crash directory mirrors exported game storage: user://<crash_dir_name>.
#ifdef TESTS_ENABLED
	if (!g_test_project_crash_dir.is_empty()) {
		return g_test_project_crash_dir;
	}
#endif
	String dir_name = "crashes";
	if (ProjectSettings::get_singleton() && ProjectSettings::get_singleton()->has_setting("application/crash_reporter/crash_dir_name")) {
		const String configured = String(ProjectSettings::get_singleton()->get_setting("application/crash_reporter/crash_dir_name")).strip_edges();
		if (!configured.is_empty()) {
			dir_name = configured;
		}
	}
	if (OS::get_singleton()) {
		return OS::get_singleton()->get_user_data_dir().path_join(dir_name);
	}
	return String();
}

String JustAMCPProfilingTools::redact_local_text(const String &p_text) {
	if (p_text.is_empty()) {
		return String();
	}
	String text;
#ifdef MODULE_CRASH_REPORTER_ENABLED
	const Vector<uint8_t> raw = p_text.to_utf8_buffer();
	const Vector<uint8_t> redacted_bytes = CrashReporterUtil::redact_log(raw);
	if (!redacted_bytes.is_empty()) {
		text = String::utf8(reinterpret_cast<const char *>(redacted_bytes.ptr()), redacted_bytes.size());
	}
#endif
	if (text.is_empty()) {
		text = _redact_with_core_regex(p_text);
	}
	return _scrub_home_paths(text);
}

Dictionary JustAMCPProfilingTools::execute_tool(const String &p_tool_name, const Dictionary &p_args) {
	String tool = p_tool_name;
	if (tool.begins_with("blazium_")) {
		tool = tool.substr(8);
	}
	if (tool == "get_performance_monitors") {
		return _get_performance_monitors(p_args);
	} else if (tool == "get_editor_performance") {
		return _get_editor_performance(p_args);
	} else if (tool == "profiling_detect_bottlenecks") {
		return _detect_bottlenecks(p_args);
	} else if (tool == "profiling_monitor") {
		return _monitor_thresholds(p_args);
	} else if (tool == "crash_list_local") {
		return _crash_list_local(p_args);
	} else if (tool == "crash_read_local") {
		return _crash_read_local(p_args);
	} else if (tool == "telemetry_status") {
		return _telemetry_status(p_args);
	} else if (tool == "runtime_perf_capture") {
		return _runtime_perf_capture(p_args);
	} else if (tool == "runtime_perf_compare") {
		return _runtime_perf_compare(p_args);
	} else if (tool == "profiler_capture") {
		return _profiler_capture(p_args);
	}

	return MCP_ERROR(-32601, "Method not found: " + p_tool_name);
}

Dictionary JustAMCPProfilingTools::_get_performance_monitors(const Dictionary &p_params) {
	Dictionary monitors;
	Dictionary meta;
	Dictionary err;
	if (!_fetch_monitors_for_target(p_params, false, monitors, meta, err)) {
		return err;
	}

	String category = p_params.has("category") ? String(p_params["category"]) : "";
	Dictionary res;
	res["target"] = meta.get("target", "editor");
	res["measured_process"] = meta.get("measured_process", "editor");
	res["game_running"] = meta.get("game_running", false);
	res["headless"] = meta.get("headless", false);
	res["gpu_counters_available"] = !bool(meta.get("headless", false));
	if (!String(meta.get("scene", "")).is_empty()) {
		res["scene"] = meta["scene"];
	}
	if (meta.has("vsync_mode")) {
		res["vsync_mode"] = meta["vsync_mode"];
	}
	if (meta.has("max_fps")) {
		res["max_fps"] = meta["max_fps"];
	}
	if (meta.has("input_latency")) {
		res["input_latency"] = meta["input_latency"];
	}

	if (!category.is_empty()) {
		Dictionary filtered;
		Array keys = monitors.keys();
		for (int i = 0; i < keys.size(); i++) {
			String key = keys[i];
			if (key.begins_with(category)) {
				filtered[key] = monitors[key];
			}
		}
		res["monitors"] = filtered;
		res["category"] = category;
		return MCP_SUCCESS(res);
	}

	res["monitors"] = monitors;
	return MCP_SUCCESS(res);
}

Dictionary JustAMCPProfilingTools::_get_editor_performance(const Dictionary &p_params) {
	Dictionary monitors;
	Dictionary meta;
	Dictionary err;
	if (!_fetch_monitors_for_target(p_params, true, monitors, meta, err)) {
		return err;
	}

	Dictionary summary;
	summary["target"] = meta.get("target", "editor");
	summary["measured_process"] = meta.get("measured_process", "editor");
	summary["game_running"] = meta.get("game_running", false);
	summary["headless"] = meta.get("headless", false);
	summary["fps"] = _monitor_double(monitors, "fps");
	summary["frame_time_msec"] = _monitor_double(monitors, "frame_time_msec", "frame_time", 1000.0);
	summary["draw_calls"] = _monitor_double(monitors, "render_total_draw_calls_in_frame", "render_total_draw_calls");
	summary["objects_in_frame"] = _monitor_double(monitors, "render_total_objects_in_frame", "render_total_objects");
	summary["node_count"] = _monitor_double(monitors, "object_node_count");
	summary["orphan_nodes"] = _monitor_double(monitors, "object_orphan_node_count");
	summary["memory_static_mb"] = _monitor_double(monitors, "memory_static") / (1024.0 * 1024.0);
	summary["video_mem_mb"] = _monitor_double(monitors, "render_video_mem_used") / (1024.0 * 1024.0);

	return MCP_SUCCESS(summary);
}

Dictionary JustAMCPProfilingTools::_detect_bottlenecks(const Dictionary &p_params) {
	Dictionary monitors;
	Dictionary meta;
	Dictionary err;
	if (!_fetch_monitors_for_target(p_params, false, monitors, meta, err)) {
		return err;
	}

	const bool headless = bool(meta.get("headless", false));
	const double fps = _monitor_double(monitors, "fps");
	const double frame_time = _monitor_double(monitors, "frame_time_msec", "frame_time", 1000.0);
	const double physics_time = _monitor_double(monitors, "physics_frame_time_msec", "physics_time", 1000.0);
	const int draw_calls = int(_monitor_double(monitors, "render_total_draw_calls_in_frame", "render_total_draw_calls"));
	const int primitives = int(_monitor_double(monitors, "render_total_primitives_in_frame", "render_total_primitives"));
	const int orphan_nodes = int(_monitor_double(monitors, "object_orphan_node_count"));
	const int node_count = int(_monitor_double(monitors, "object_node_count"));
	const double static_mem_mb = _monitor_double(monitors, "memory_static") / (1024.0 * 1024.0);
	const double video_mem_mb = _monitor_double(monitors, "render_video_mem_used") / (1024.0 * 1024.0);

	Array issues;
	auto add_issue = [&](const String &p_severity, const String &p_category, const String &p_message) {
		Dictionary issue;
		issue["severity"] = p_severity;
		issue["category"] = p_category;
		issue["message"] = p_message;
		issues.push_back(issue);
	};

	if (fps > 0.0 && fps < 30.0) {
		add_issue("critical", "fps", vformat("FPS is %.1f (below 30)", fps));
	} else if (fps > 0.0 && fps < 60.0) {
		add_issue("warning", "fps", vformat("FPS is %.1f (below 60)", fps));
	}
	if (frame_time > 33.0) {
		add_issue("critical", "frame_time", vformat("Frame time %.1fms exceeds 33ms budget", frame_time));
	} else if (frame_time > 16.6) {
		add_issue("warning", "frame_time", vformat("Frame time %.1fms exceeds 16.6ms budget", frame_time));
	}
	if (physics_time > 16.0) {
		add_issue("warning", "physics", vformat("Physics process time %.1fms is high", physics_time));
	}
	if (!headless) {
		if (draw_calls > 2000) {
			add_issue("critical", "draw_calls", vformat("%d draw calls; consider batching, instancing, or reducing objects", draw_calls));
		} else if (draw_calls > 500) {
			add_issue("warning", "draw_calls", vformat("%d draw calls; monitor for performance impact", draw_calls));
		}
		if (primitives > 1000000) {
			add_issue("warning", "primitives", vformat("%d primitives in frame; consider LOD or mesh simplification", primitives));
		}
		if (video_mem_mb > 1024.0) {
			add_issue("warning", "video_memory", vformat("Video memory %.0fMB; consider texture compression or resolution reduction", video_mem_mb));
		}
	}
	if (orphan_nodes > 0) {
		add_issue("warning", "memory_leak", vformat("%d orphan nodes detected; possible memory leak", orphan_nodes));
	}
	if (node_count > 10000) {
		add_issue("warning", "node_count", vformat("%d nodes in tree; consider object pooling or LOD", node_count));
	}
	if (static_mem_mb > 512.0) {
		add_issue("warning", "memory", vformat("Static memory %.0fMB; high usage", static_mem_mb));
	}

	bool critical = false;
	for (int i = 0; i < issues.size(); i++) {
		Dictionary issue = issues[i];
		if (String(issue["severity"]) == "critical") {
			critical = true;
			break;
		}
	}

	Dictionary summary;
	summary["fps"] = fps;
	summary["frame_time_ms"] = frame_time;
	summary["draw_calls"] = draw_calls;
	summary["node_count"] = node_count;
	summary["orphan_nodes"] = orphan_nodes;
	summary["static_memory_mb"] = static_mem_mb;
	summary["video_memory_mb"] = video_mem_mb;

	Dictionary res;
	res["target"] = meta.get("target", "editor");
	res["measured_process"] = meta.get("measured_process", "editor");
	res["game_running"] = meta.get("game_running", false);
	res["headless"] = headless;
	res["gpu_counters_available"] = !headless;
	res["overall_status"] = critical ? "critical" : (issues.is_empty() ? "healthy" : "needs_attention");
	res["issue_count"] = issues.size();
	res["issues"] = issues;
	res["summary"] = summary;
	return MCP_SUCCESS(res);
}

Dictionary JustAMCPProfilingTools::_monitor_thresholds(const Dictionary &p_params) {
	Dictionary monitors;
	Dictionary meta;
	Dictionary err;
	if (!_fetch_monitors_for_target(p_params, false, monitors, meta, err)) {
		return err;
	}

	const bool headless = bool(meta.get("headless", false));
	const double fps_min = p_params.has("fps_min") ? double(p_params["fps_min"]) : 30.0;
	const double frame_time_max_ms = p_params.has("frame_time_max_ms") ? double(p_params["frame_time_max_ms"]) : 33.0;
	const double memory_max_mb = p_params.has("memory_max_mb") ? double(p_params["memory_max_mb"]) : 512.0;
	const int draw_calls_max = p_params.has("draw_calls_max") ? int(p_params["draw_calls_max"]) : 1000;

	const double fps = _monitor_double(monitors, "fps");
	const double frame_time = _monitor_double(monitors, "frame_time_msec", "frame_time", 1000.0);
	const double memory_mb = _monitor_double(monitors, "memory_static") / (1024.0 * 1024.0);
	const int draw_calls = int(_monitor_double(monitors, "render_total_draw_calls_in_frame", "render_total_draw_calls"));

	Array alerts;
	if (fps < fps_min) {
		alerts.push_back(vformat("FPS %.1f below threshold %.1f", fps, fps_min));
	}
	if (frame_time > frame_time_max_ms) {
		alerts.push_back(vformat("Frame time %.1fms exceeds threshold %.1fms", frame_time, frame_time_max_ms));
	}
	if (memory_mb > memory_max_mb) {
		alerts.push_back(vformat("Memory %.0fMB exceeds threshold %.0fMB", memory_mb, memory_max_mb));
	}
	if (!headless && draw_calls > draw_calls_max) {
		alerts.push_back(vformat("Draw calls %d exceeds threshold %d", draw_calls, draw_calls_max));
	}

	Dictionary thresholds;
	thresholds["fps_min"] = fps_min;
	thresholds["frame_time_max_ms"] = frame_time_max_ms;
	thresholds["memory_max_mb"] = memory_max_mb;
	thresholds["draw_calls_max"] = draw_calls_max;

	Dictionary current;
	current["fps"] = fps;
	current["frame_time_ms"] = frame_time;
	current["memory_mb"] = memory_mb;
	current["draw_calls"] = draw_calls;

	Dictionary res;
	res["target"] = meta.get("target", "editor");
	res["measured_process"] = meta.get("measured_process", "editor");
	res["game_running"] = meta.get("game_running", false);
	res["headless"] = headless;
	res["gpu_counters_available"] = !headless;
	res["thresholds"] = thresholds;
	res["current"] = current;
	res["alerts"] = alerts;
	res["alert_count"] = alerts.size();
	return MCP_SUCCESS(res);
}

Dictionary JustAMCPProfilingTools::_crash_list_local(const Dictionary &p_params) {
	const String source = String(p_params.get("source", "project")).strip_edges().to_lower();
	if (source != "project" && source != "editor") {
		return MCP_INVALID_PARAMS("Parameter 'source' must be 'project' or 'editor'.");
	}

	Array reports;

#ifdef MODULE_CRASH_REPORTER_ENABLED
	const String crash_dir = resolve_crash_directory(source);
	if (!crash_dir.is_empty() && DirAccess::dir_exists_absolute(crash_dir)) {
		const TypedArray<Dictionary> pending = CrashReporterUtil::scan_pending_reports(crash_dir, 100, 3650);
		for (int i = 0; i < pending.size(); i++) {
			const Dictionary row = pending[i];
			const String id = String(row.get("id", ""));
			const String dump_path = String(row.get("dump_path", ""));
			const Dictionary meta = row.get("metadata", Dictionary());
			const String log_path = dump_path.get_basename() + ".log";

			Dictionary item;
			item["id"] = id;
			item["source"] = source;
			item["kind"] = _extract_report_kind(meta, dump_path);
			item["build"] = _extract_report_build(meta);
			item["app_id"] = String(meta.get("app_id", ""));
			item["app_version"] = String(meta.get("app_version", ""));
			item["scene"] = _extract_report_scene(meta);
			item["date"] = _extract_report_date(meta, dump_path);
			item["state"] = String(row.get("state", "pending"));
			item["has_log"] = FileAccess::exists(log_path);
			item["has_dump"] = dump_path.to_lower().ends_with(".dmp") && FileAccess::exists(dump_path);
			reports.push_back(item);
		}
	}
#endif

	Dictionary res;
	res["source"] = source;
	res["count"] = reports.size();
	res["reports"] = reports;
	res["crash_reporter_built_in"] =
#ifdef MODULE_CRASH_REPORTER_ENABLED
			true;
#else
			false;
#endif
	return MCP_SUCCESS(res);
}

Dictionary JustAMCPProfilingTools::_crash_read_local(const Dictionary &p_params) {
	const String id = String(p_params.get("id", "")).strip_edges();
	if (!_validate_crash_id(id)) {
		return MCP_INVALID_PARAMS("Parameter 'id' must be a valid local crash report ID (no path separators or '..').");
	}
	const String source = String(p_params.get("source", "project")).strip_edges().to_lower();
	if (source != "project" && source != "editor") {
		return MCP_INVALID_PARAMS("Parameter 'source' must be 'project' or 'editor'.");
	}
#ifndef MODULE_CRASH_REPORTER_ENABLED
	return MCP_ERROR(-32603, "crash_reporter module is not built into this binary.");
#else
	const int log_tail_kb = CLAMP(int(p_params.get("log_tail_kb", 64)), 1, 256);
	const String crash_dir = resolve_crash_directory(source);
	if (crash_dir.is_empty() || !DirAccess::dir_exists_absolute(crash_dir)) {
		return MCP_NOT_FOUND("Crash report '" + id + "' in source '" + source + "'");
	}

	const TypedArray<Dictionary> pending = CrashReporterUtil::scan_pending_reports(crash_dir, 200, 3650);
	Dictionary matched;
	for (int i = 0; i < pending.size(); i++) {
		const Dictionary row = pending[i];
		if (String(row.get("id", "")) == id) {
			matched = row;
			break;
		}
	}

	if (matched.is_empty()) {
		return MCP_NOT_FOUND("Crash report '" + id + "' in source '" + source + "'");
	}

	const String dump_path = String(matched.get("dump_path", ""));
	const Dictionary raw_meta = matched.get("metadata", Dictionary());
	const Dictionary redacted_meta = _redact_variant_recursive(raw_meta);
	const String log_path = dump_path.get_basename() + ".log";

	String log_tail;
	bool has_log = false;
	if (FileAccess::exists(log_path)) {
		has_log = true;
		const Vector<uint8_t> tail_bytes = CrashReporterUtil::read_log_tail(log_path, log_tail_kb);
		if (!tail_bytes.is_empty()) {
			const Vector<uint8_t> redacted_bytes = CrashReporterUtil::redact_log(tail_bytes);
			if (!redacted_bytes.is_empty()) {
				log_tail = _scrub_home_paths(String::utf8(reinterpret_cast<const char *>(redacted_bytes.ptr()), redacted_bytes.size()));
			} else {
				const String raw_tail = String::utf8(reinterpret_cast<const char *>(tail_bytes.ptr()), tail_bytes.size());
				log_tail = _scrub_home_paths(_redact_with_core_regex(raw_tail));
			}
		}
	}

	Dictionary res;
	res["id"] = id;
	res["source"] = source;
	res["kind"] = _extract_report_kind(raw_meta, dump_path);
	res["build"] = _extract_report_build(raw_meta);
	res["scene"] = _extract_report_scene(raw_meta);
	res["date"] = _extract_report_date(raw_meta, dump_path);
	res["state"] = String(matched.get("state", "pending"));
	res["metadata"] = redacted_meta;
	res["has_log"] = has_log;
	res["log_tail"] = log_tail;
	res["log_redacted"] = true;
	res["dump_included"] = false;
	res["auto_uploaded"] = false;
	res["has_dump"] = dump_path.to_lower().ends_with(".dmp") && FileAccess::exists(dump_path);
	return MCP_SUCCESS(res);
#endif
}

Dictionary JustAMCPProfilingTools::_telemetry_status(const Dictionary &p_params) {
	(void)p_params;
	Array missing_settings;

	bool crash_built_in = false;
	bool analytics_built_in = false;
	Dictionary crash_info;
	Dictionary analytics_info;

	ProjectSettings *ps = ProjectSettings::get_singleton();
	const String proj_name = ps && ps->has_setting("application/config/name") ? String(ps->get_setting("application/config/name")).strip_edges() : String();
	const String proj_version = ps && ps->has_setting("application/config/version") ? String(ps->get_setting("application/config/version")).strip_edges() : String();
	if (proj_name.is_empty()) {
		missing_settings.push_back("application/config/name");
	}
	if (proj_version.is_empty()) {
		missing_settings.push_back("application/config/version");
	}

	int project_pending = 0;
	int editor_pending = 0;
	String effective_upload_mode = "disabled";

#ifdef MODULE_CRASH_REPORTER_ENABLED
	crash_built_in = true;
	CrashReporter *cr = CrashReporter::get_singleton();
	const bool proj_cr_enabled = ps && ps->has_setting("application/crash_reporter/enabled") ? bool(ps->get_setting("application/crash_reporter/enabled")) : false;
	const int proj_cr_mode = ps && ps->has_setting("application/crash_reporter/upload_mode") ? int(ps->get_setting("application/crash_reporter/upload_mode")) : 0;
	const String proj_cr_endpoint = ps && ps->has_setting("application/crash_reporter/endpoint") ? String(ps->get_setting("application/crash_reporter/endpoint")).strip_edges() : String();

	const String proj_dir = resolve_crash_directory("project");
	const String ed_dir = resolve_crash_directory("editor");
	if (!proj_dir.is_empty() && DirAccess::dir_exists_absolute(proj_dir)) {
		project_pending = CrashReporterUtil::scan_pending_reports(proj_dir, 200, 3650).size();
	}
	if (!ed_dir.is_empty() && DirAccess::dir_exists_absolute(ed_dir)) {
		editor_pending = CrashReporterUtil::scan_pending_reports(ed_dir, 200, 3650).size();
	}

	const int editor_mode = cr ? cr->get_upload_mode() : 0;
	effective_upload_mode = _upload_mode_name(proj_cr_mode != 0 ? proj_cr_mode : editor_mode);

	crash_info["built_in"] = true;
	crash_info["singleton_available"] = cr != nullptr;
	crash_info["enabled"] = cr ? cr->is_enabled() : false;
	crash_info["breakpad_enabled"] = cr ? cr->is_breakpad_enabled() : false;
	crash_info["http_upload_available"] = cr ? cr->is_http_upload_available() : false;
	crash_info["editor_upload_mode"] = _upload_mode_name(editor_mode);
	crash_info["project_enabled"] = proj_cr_enabled;
	crash_info["project_upload_mode"] = _upload_mode_name(proj_cr_mode);
	crash_info["upload_mode"] = effective_upload_mode;
	crash_info["editor_endpoint_configured"] = cr ? !cr->get_endpoint().is_empty() : false;
	crash_info["project_endpoint_configured"] = !proj_cr_endpoint.is_empty();
	crash_info["app_id"] = cr ? cr->get_app_id() : String();
	crash_info["build_id"] = cr ? cr->get_build_id() : String();
	crash_info["build_channel"] = cr ? cr->get_build_channel() : String();
	crash_info["uploading"] = cr ? cr->is_uploading() : false;
	crash_info["pending_project_reports"] = project_pending;
	crash_info["pending_editor_reports"] = editor_pending;
	crash_info["last_response"] = JustAMCPPerfCollector::get_last_crash_service_response();

	if (!proj_cr_enabled) {
		missing_settings.push_back("application/crash_reporter/enabled (false)");
	}
	if (proj_cr_endpoint.is_empty() && (!cr || cr->get_endpoint().is_empty())) {
		missing_settings.push_back("application/crash_reporter/endpoint");
	}
	if (proj_cr_enabled && proj_cr_mode == 0) {
		missing_settings.push_back("application/crash_reporter/upload_mode (disabled)");
	}
#else
	crash_info["built_in"] = false;
	crash_info["enabled"] = false;
	crash_info["upload_mode"] = "disabled";
	crash_info["pending_project_reports"] = 0;
	crash_info["pending_editor_reports"] = 0;
	crash_info["last_response"] = JustAMCPPerfCollector::get_last_crash_service_response();
	missing_settings.push_back("module_crash_reporter_enabled=yes");
#endif

	String consent_state = "unset";
	int queue_size = 0;
#ifdef MODULE_ANALYTICS_ENABLED
	analytics_built_in = true;
	Analytics *an = Analytics::get_singleton();
	const bool proj_an_enabled = ps && ps->has_setting("application/analytics/enabled") ? bool(ps->get_setting("application/analytics/enabled")) : false;
	const String proj_an_endpoint = ps && ps->has_setting("application/analytics/endpoint") ? String(ps->get_setting("application/analytics/endpoint")).strip_edges() : String();

	consent_state = an ? an->get_consent() : String("unset");
	queue_size = an ? an->get_queue_size() : 0;

	analytics_info["built_in"] = true;
	analytics_info["singleton_available"] = an != nullptr;
	analytics_info["enabled"] = an ? an->is_enabled() : false;
	analytics_info["project_enabled"] = proj_an_enabled;
	analytics_info["consent"] = consent_state;
	analytics_info["consent_categories"] = an ? an->get_telemetry_consent() : Dictionary();
	analytics_info["consent_saved"] = an ? an->has_consent_choice() : false;
	analytics_info["anonymous"] = an ? an->is_anonymous() : true;
	analytics_info["endpoint_configured"] = (an && !an->get_endpoint().is_empty()) || !proj_an_endpoint.is_empty();
	analytics_info["app_id"] = an ? an->get_app_id() : String();
	analytics_info["build_id"] = an ? an->get_build_id() : String();
	analytics_info["build_channel"] = an ? an->get_build_channel() : String();
	analytics_info["queue_size"] = queue_size;
	analytics_info["last_response"] = JustAMCPPerfCollector::get_last_analytics_service_response();

	if (consent_state == "unset") {
		missing_settings.push_back("blazium/analytics/consent (unset)");
	}
	if (!proj_an_enabled) {
		missing_settings.push_back("application/analytics/enabled (false)");
	}
	if (proj_an_endpoint.is_empty() && (!an || an->get_endpoint().is_empty())) {
		missing_settings.push_back("application/analytics/endpoint");
	}
#else
	analytics_info["built_in"] = false;
	analytics_info["enabled"] = false;
	analytics_info["consent"] = "unset";
	analytics_info["queue_size"] = 0;
	analytics_info["last_response"] = JustAMCPPerfCollector::get_last_analytics_service_response();
	missing_settings.push_back("module_analytics_enabled=yes");
#endif

	Dictionary modules;
	modules["crash_reporter"] = crash_built_in;
	modules["analytics"] = analytics_built_in;
	modules["breakpad"] = bool(crash_info.get("breakpad_enabled", false));
	modules["http_upload"] = bool(crash_info.get("http_upload_available", false));

	Dictionary last_responses;
	last_responses["crash_reporter"] = crash_info["last_response"];
	last_responses["analytics"] = analytics_info["last_response"];

	Dictionary res;
	res["modules"] = modules;
	res["crash_reporter_built_in"] = crash_built_in;
	res["analytics_built_in"] = analytics_built_in;
	res["consent"] = consent_state;
	res["upload_mode"] = effective_upload_mode;
	res["queue_size"] = queue_size;
	res["pending_crash_reports"] = project_pending + editor_pending;
	res["pending_project_crash_reports"] = project_pending;
	res["pending_editor_crash_reports"] = editor_pending;
	res["crash_reporter"] = crash_info;
	res["analytics"] = analytics_info;
	res["last_service_response"] = last_responses;
	res["missing_settings"] = missing_settings;
	return MCP_SUCCESS(res);
}

Dictionary JustAMCPProfilingTools::_runtime_perf_capture(const Dictionary &p_params) {
	const String target = String(p_params.get("target", "game")).strip_edges().to_lower();
	if (!target.is_empty() && target != "game") {
		Dictionary err_data;
		err_data["target"] = target;
		err_data["measured_process"] = "none";
		return MCP_ERROR_DATA(-32602, "runtime_perf_capture only measures the running game process and does not fall back to the editor. Use get_editor_performance for editor snapshots.", err_data);
	}
	if (!is_game_running()) {
		Dictionary err_data;
		err_data["measured_process"] = "none";
		err_data["game_running"] = false;
		return MCP_ERROR_DATA(-32000, "No running game session. Launch the game before calling runtime_perf_capture (refusing to fall back to editor frame times).", err_data);
	}
	Dictionary break_err;
	if (!_validate_no_debugger_break(break_err)) {
		return break_err;
	}

	int duration_ms = 3000;
	if (p_params.has("duration_ms")) {
		duration_ms = int(p_params["duration_ms"]);
	} else if (p_params.has("duration_sec")) {
		duration_ms = int(double(p_params["duration_sec"]) * 1000.0);
	} else if (p_params.has("seconds")) {
		duration_ms = int(double(p_params["seconds"]) * 1000.0);
	}
	duration_ms = CLAMP(duration_ms, 100, 30000);

	Dictionary start_params = p_params.duplicate(true);
	start_params["duration_ms"] = duration_ms;

	Dictionary start_reply;
	String err_msg;
	bool disconnected = false;
	if (!send_game_command("perf_capture_start", start_params, 5000, start_reply, err_msg, &disconnected)) {
		Dictionary err_data;
		err_data["measured_process"] = "game";
		err_data["game_closed_mid_capture"] = disconnected;
		return MCP_ERROR_DATA(-32000, err_msg.is_empty() ? "Failed to start runtime_perf_capture in running game." : err_msg, err_data);
	}
	if (start_reply.has("ok") && !bool(start_reply["ok"])) {
		return start_reply;
	}

	const String capture_id = String(start_reply.get("capture_id", ""));
	if (bool(start_reply.get("finished", false)) && start_reply.has("frame_count")) {
		start_reply["measured_process"] = "game";
		start_reply["target"] = "game";
		start_reply["completed"] = true;
		_store_capture(start_reply);
		return MCP_SUCCESS(start_reply);
	}

	const uint64_t wait_start_msec = OS::get_singleton() ? OS::get_singleton()->get_ticks_msec() : 0;
	const uint64_t max_wait_msec = uint64_t(duration_ms) + 4000ULL;
	uint64_t last_poll_msec = wait_start_msec;
	Dictionary final_reply;
	bool closed_mid_capture = false;

	while (true) {
		if (justamcp_is_cancel_requested()) {
			Dictionary stop_reply;
			String stop_err;
			send_game_command("perf_capture_stop", Dictionary(), 1000, stop_reply, stop_err, nullptr);
			return MCP_ERROR(-32000, "runtime_perf_capture cancelled.");
		}

		const uint64_t now_msec = OS::get_singleton() ? OS::get_singleton()->get_ticks_msec() : (wait_start_msec + max_wait_msec);
		const uint64_t elapsed_msec = now_msec - wait_start_msec;

		// Check if the game already pushed a final progress message.
		const Dictionary progress_entry = _get_last_progress_for_capture(capture_id);
		if (bool(progress_entry.get("is_final", false)) && progress_entry.has("partial")) {
			final_reply = progress_entry["partial"];
			break;
		}

		// Check if the game closed mid-capture.
		if (!is_game_running()) {
			closed_mid_capture = true;
			break;
		}

		const bool should_stop = elapsed_msec >= uint64_t(duration_ms);
		const bool should_poll = (now_msec - last_poll_msec) >= 100ULL;
		if (should_stop || should_poll) {
			last_poll_msec = now_msec;
			Dictionary cmd_params;
			if (!capture_id.is_empty()) {
				cmd_params["capture_id"] = capture_id;
			}
			Dictionary poll_reply;
			String poll_err;
			bool poll_disc = false;
			const String cmd = should_stop ? String("perf_capture_stop") : String("perf_capture_poll");
			if (!send_game_command(cmd, cmd_params, 2500, poll_reply, poll_err, &poll_disc)) {
				if (poll_disc || !is_game_running()) {
					closed_mid_capture = true;
					break;
				}
				if (elapsed_msec >= max_wait_msec) {
					Dictionary err_data;
					err_data["measured_process"] = "game";
					err_data["capture_id"] = capture_id;
					return MCP_ERROR_DATA(-32000, poll_err.is_empty() ? "Timed out waiting for runtime_perf_capture to finish." : poll_err, err_data);
				}
			} else if (bool(poll_reply.get("finished", false)) || should_stop) {
				final_reply = poll_reply;
				break;
			}
		}

		if (elapsed_msec >= max_wait_msec) {
			break;
		}
		JustAMCPDebuggerBridge::pump_debugger_once(20000);
	}

	if (closed_mid_capture) {
		const Dictionary progress_entry = _get_last_progress_for_capture(capture_id);
		Dictionary partial = progress_entry.get("partial", Dictionary());
		if (!partial.is_empty() && int(partial.get("frame_count", 0)) > 0) {
			partial["measured_process"] = "game";
			partial["target"] = "game";
			partial["completed"] = false;
			partial["partial"] = true;
			partial["game_closed_mid_capture"] = true;
			partial["warning"] = "Running game closed mid-capture; returning frames collected before exit.";
			_store_capture(partial);
			JustAMCPDebuggerBridge::clear_perf_progress(capture_id);
			return MCP_SUCCESS(partial);
		}
		JustAMCPDebuggerBridge::clear_perf_progress(capture_id);
		Dictionary err_data;
		err_data["measured_process"] = "game";
		err_data["capture_id"] = capture_id;
		err_data["game_closed_mid_capture"] = true;
		return MCP_ERROR_DATA(-32000, "Running game closed mid-capture before frame data could be collected.", err_data);
	}

	JustAMCPDebuggerBridge::clear_perf_progress(capture_id);
	if (final_reply.is_empty()) {
		return MCP_ERROR(-32000, "runtime_perf_capture did not receive capture results from running game.");
	}
	if (final_reply.has("ok") && !bool(final_reply["ok"])) {
		return final_reply;
	}
	final_reply["measured_process"] = "game";
	final_reply["target"] = "game";
	final_reply["completed"] = true;
	final_reply["partial"] = false;
	final_reply["game_closed_mid_capture"] = false;
	_store_capture(final_reply);
	return MCP_SUCCESS(final_reply);
}

Dictionary JustAMCPProfilingTools::_runtime_perf_compare(const Dictionary &p_params) {
	auto resolve_capture_arg = [&](const Variant &p_val, const String &p_label, Dictionary &r_cap, Dictionary &r_err) -> bool {
		if (p_val.get_type() == Variant::DICTIONARY) {
			r_cap = p_val;
			if (r_cap.is_empty()) {
				r_err = MCP_INVALID_PARAMS("Parameter '" + p_label + "' must be a non-empty capture object or capture_id string.");
				return false;
			}
			return true;
		}
		if (p_val.get_type() == Variant::STRING) {
			const String id = String(p_val).strip_edges();
			if (id.is_empty()) {
				r_err = MCP_INVALID_PARAMS("Parameter '" + p_label + "' capture_id cannot be empty.");
				return false;
			}
			if (!_lookup_capture(id, r_cap)) {
				r_err = MCP_NOT_FOUND("Stored performance capture '" + id + "'");
				return false;
			}
			return true;
		}
		r_err = MCP_INVALID_PARAMS("Parameter '" + p_label + "' must be a capture_id string or a capture dictionary.");
		return false;
	};

	const Variant before_v = p_params.has("before") ? p_params["before"] : (p_params.has("before_id") ? p_params["before_id"] : p_params.get("baseline", Variant()));
	const Variant after_v = p_params.has("after") ? p_params["after"] : (p_params.has("after_id") ? p_params["after_id"] : p_params.get("candidate", Variant()));

	Dictionary before_cap;
	Dictionary after_cap;
	Dictionary err;
	if (!resolve_capture_arg(before_v, "before", before_cap, err)) {
		return err;
	}
	if (!resolve_capture_arg(after_v, "after", after_cap, err)) {
		return err;
	}

	Dictionary cmp = JustAMCPPerfCollector::compare_captures(before_cap, after_cap);
	return MCP_SUCCESS(cmp);
}

Dictionary JustAMCPProfilingTools::_profiler_capture(const Dictionary &p_params) {
	const String target = String(p_params.get("target", "game")).strip_edges().to_lower();
	if (!target.is_empty() && target != "game") {
		Dictionary err_data;
		err_data["target"] = target;
		err_data["measured_process"] = "none";
		return MCP_ERROR_DATA(-32602, "profiler_capture only profiles scripts in the running game process and does not fall back to the editor.", err_data);
	}
	if (!is_game_running()) {
		Dictionary err_data;
		err_data["measured_process"] = "none";
		err_data["game_running"] = false;
		return MCP_ERROR_DATA(-32000, "No running game session. Launch the game before calling profiler_capture.", err_data);
	}
	Dictionary break_err;
	if (!_validate_no_debugger_break(break_err)) {
		return break_err;
	}

	int duration_ms = 2000;
	if (p_params.has("duration_ms")) {
		duration_ms = int(p_params["duration_ms"]);
	} else if (p_params.has("duration_sec")) {
		duration_ms = int(double(p_params["duration_sec"]) * 1000.0);
	} else if (p_params.has("seconds")) {
		duration_ms = int(double(p_params["seconds"]) * 1000.0);
	}
	duration_ms = CLAMP(duration_ms, 100, 30000);

	Dictionary start_params = p_params.duplicate(true);
	start_params["duration_ms"] = duration_ms;

	Dictionary start_reply;
	String err_msg;
	bool disconnected = false;
	if (!send_game_command("profiler_capture_start", start_params, 5000, start_reply, err_msg, &disconnected)) {
		Dictionary err_data;
		err_data["measured_process"] = "game";
		err_data["game_closed_mid_capture"] = disconnected;
		return MCP_ERROR_DATA(-32000, err_msg.is_empty() ? "Failed to start profiler_capture in running game." : err_msg, err_data);
	}
	if (start_reply.has("ok") && !bool(start_reply["ok"])) {
		return start_reply;
	}

	const String capture_id = String(start_reply.get("capture_id", ""));
	if (bool(start_reply.get("finished", false)) && (start_reply.has("top_functions") || start_reply.has("top_script_functions"))) {
		start_reply["measured_process"] = "game";
		start_reply["target"] = "game";
		start_reply["completed"] = true;
		_store_capture(start_reply);
		return MCP_SUCCESS(start_reply);
	}

	const uint64_t wait_start_msec = OS::get_singleton() ? OS::get_singleton()->get_ticks_msec() : 0;
	const uint64_t max_wait_msec = uint64_t(duration_ms) + 4000ULL;
	uint64_t last_poll_msec = wait_start_msec;
	Dictionary final_reply;
	bool closed_mid_capture = false;

	while (true) {
		if (justamcp_is_cancel_requested()) {
			Dictionary stop_reply;
			String stop_err;
			send_game_command("profiler_capture_stop", Dictionary(), 1000, stop_reply, stop_err, nullptr);
			return MCP_ERROR(-32000, "profiler_capture cancelled.");
		}

		const uint64_t now_msec = OS::get_singleton() ? OS::get_singleton()->get_ticks_msec() : (wait_start_msec + max_wait_msec);
		const uint64_t elapsed_msec = now_msec - wait_start_msec;

		const Dictionary progress_entry = _get_last_progress_for_capture(capture_id);
		if (bool(progress_entry.get("is_final", false)) && progress_entry.has("partial")) {
			final_reply = progress_entry["partial"];
			break;
		}

		if (!is_game_running()) {
			closed_mid_capture = true;
			break;
		}

		const bool should_stop = elapsed_msec >= uint64_t(duration_ms);
		const bool should_poll = (now_msec - last_poll_msec) >= 100ULL;
		if (should_stop || should_poll) {
			last_poll_msec = now_msec;
			Dictionary cmd_params;
			if (!capture_id.is_empty()) {
				cmd_params["capture_id"] = capture_id;
			}
			Dictionary poll_reply;
			String poll_err;
			bool poll_disc = false;
			const String cmd = should_stop ? String("profiler_capture_stop") : String("profiler_capture_poll");
			if (!send_game_command(cmd, cmd_params, 2500, poll_reply, poll_err, &poll_disc)) {
				if (poll_disc || !is_game_running()) {
					closed_mid_capture = true;
					break;
				}
				if (elapsed_msec >= max_wait_msec) {
					return MCP_ERROR(-32000, poll_err.is_empty() ? "Timed out waiting for profiler_capture to finish." : poll_err);
				}
			} else if (bool(poll_reply.get("finished", false)) || should_stop) {
				final_reply = poll_reply;
				break;
			}
		}

		if (elapsed_msec >= max_wait_msec) {
			break;
		}
		JustAMCPDebuggerBridge::pump_debugger_once(20000);
	}

	if (closed_mid_capture) {
		const Dictionary progress_entry = _get_last_progress_for_capture(capture_id);
		Dictionary partial = progress_entry.get("partial", Dictionary());
		if (!partial.is_empty() && int(partial.get("frame_count", 0)) > 0) {
			partial["measured_process"] = "game";
			partial["target"] = "game";
			partial["completed"] = false;
			partial["partial"] = true;
			partial["game_closed_mid_capture"] = true;
			partial["warning"] = "Running game closed mid-capture; returning script profile data collected before exit.";
			if (!partial.has("top_functions") && partial.has("top_script_functions")) {
				partial["top_functions"] = partial["top_script_functions"];
			}
			_store_capture(partial);
			JustAMCPDebuggerBridge::clear_perf_progress(capture_id);
			return MCP_SUCCESS(partial);
		}
		JustAMCPDebuggerBridge::clear_perf_progress(capture_id);
		Dictionary err_data;
		err_data["measured_process"] = "game";
		err_data["capture_id"] = capture_id;
		err_data["game_closed_mid_capture"] = true;
		return MCP_ERROR_DATA(-32000, "Running game closed mid-capture before script profiler data could be collected.", err_data);
	}

	JustAMCPDebuggerBridge::clear_perf_progress(capture_id);
	if (final_reply.is_empty()) {
		return MCP_ERROR(-32000, "profiler_capture did not receive results from running game.");
	}
	if (final_reply.has("ok") && !bool(final_reply["ok"])) {
		return final_reply;
	}
	if (!final_reply.has("top_functions") && final_reply.has("top_script_functions")) {
		final_reply["top_functions"] = final_reply["top_script_functions"];
	}
	final_reply["measured_process"] = "game";
	final_reply["target"] = "game";
	final_reply["completed"] = true;
	final_reply["partial"] = false;
	final_reply["game_closed_mid_capture"] = false;
	_store_capture(final_reply);
	return MCP_SUCCESS(final_reply);
}

#ifdef TESTS_ENABLED
void JustAMCPProfilingTools::test_set_game_transport(GameRunningFn p_running_fn, GameCommandTransportFn p_cmd_fn, PerfProgressFn p_progress_fn, void *p_userdata) {
	g_test_running_fn = p_running_fn;
	g_test_cmd_fn = p_cmd_fn;
	g_test_progress_fn = p_progress_fn;
	g_test_transport_userdata = p_userdata;
}

void JustAMCPProfilingTools::test_set_crash_dirs(const String &p_project_dir, const String &p_editor_dir) {
	g_test_project_crash_dir = p_project_dir;
	g_test_editor_crash_dir = p_editor_dir;
}

void JustAMCPProfilingTools::test_clear_overrides() {
	g_test_running_fn = nullptr;
	g_test_cmd_fn = nullptr;
	g_test_progress_fn = nullptr;
	g_test_transport_userdata = nullptr;
	g_test_project_crash_dir = String();
	g_test_editor_crash_dir = String();
}

void JustAMCPProfilingTools::test_clear_capture_history() {
	MutexLock lock(g_capture_history_mutex);
	g_capture_history.clear();
	g_capture_history_order.clear();
}
#endif
