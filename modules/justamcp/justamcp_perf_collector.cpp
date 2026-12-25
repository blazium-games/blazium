/**************************************************************************/
/*  justamcp_perf_collector.cpp                                           */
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

#include "justamcp_perf_collector.h"

#include "justamcp_runtime.h"

#include "core/config/engine.h"
#include "core/debugger/engine_debugger.h"
#include "core/input/input.h"
#include "core/io/json.h"
#include "core/io/resource.h"
#include "core/math/math_funcs.h"
#include "core/object/callable_mp.h"
#include "core/object/object.h"
#include "core/object/script_language.h"
#include "core/os/memory.h"
#include "core/os/mutex.h"
#include "core/os/os.h"
#include "core/os/time.h"
#include "core/templates/hash_map.h"
#include "core/templates/vector.h"
#include "main/performance.h"
#include "scene/main/node.h"
#include "scene/main/scene_tree.h"
#include "servers/display/display_server.h"
#include "servers/rendering/rendering_server.h"

#ifndef PHYSICS_2D_DISABLED
#include "servers/physics_2d/physics_server_2d.h"
#endif

#ifndef PHYSICS_3D_DISABLED
#include "servers/physics_3d/physics_server_3d.h"
#endif

#ifndef NAVIGATION_3D_DISABLED
#include "servers/navigation_3d/navigation_server_3d.h"
#endif

#include "modules/modules_enabled.gen.h"

#ifdef MODULE_CRASH_REPORTER_ENABLED
#include "modules/crash_reporter/crash_reporter.h"
#endif

#ifdef MODULE_ANALYTICS_ENABLED
#include "modules/analytics/analytics.h"
#endif

#include <atomic>
#include <cmath>

// ============================================================================
// JustAMCPMetricHistogram — matches #210 / #211 fixed 402-bucket layout.
// ============================================================================

double JustAMCPMetricHistogram::bucket_upper(int p_index) {
	if (p_index > TOP_BUCKET) {
		return INFINITY;
	}
	return std::exp2(double(p_index) / double(BUCKETS_PER_DOUBLING) + double(FIRST_EXPONENT));
}

int JustAMCPMetricHistogram::bucket_of(double p_value) {
	if (!std::isfinite(p_value) || p_value <= bucket_upper(0)) {
		return 0;
	}
	if (p_value > bucket_upper(TOP_BUCKET)) {
		return OVERFLOW_BUCKET;
	}
	int i = int(std::ceil((std::log2(p_value) - double(FIRST_EXPONENT)) * double(BUCKETS_PER_DOUBLING)));
	i = CLAMP(i, 1, TOP_BUCKET);
	if (p_value <= bucket_upper(i - 1)) {
		i--;
	} else if (p_value > bucket_upper(i)) {
		i++;
	}
	return CLAMP(i, 0, OVERFLOW_BUCKET);
}

void JustAMCPMetricHistogram::clear() {
	for (int i = 0; i < BUCKET_COUNT; i++) {
		counts[i] = 0;
	}
	total_count = 0;
	sum = 0.0;
	min_val = 0.0;
	max_val = 0.0;
}

void JustAMCPMetricHistogram::add_sample(double p_value) {
	if (!std::isfinite(p_value) || p_value < 0.0) {
		return;
	}
	const int idx = bucket_of(p_value);
	counts[idx]++;
	if (total_count == 0) {
		min_val = p_value;
		max_val = p_value;
	} else {
		if (p_value < min_val) {
			min_val = p_value;
		}
		if (p_value > max_val) {
			max_val = p_value;
		}
	}
	sum += p_value;
	total_count++;
}

double JustAMCPMetricHistogram::percentile(int p_percent) const {
	if (total_count <= 0) {
		return 0.0;
	}
	const int64_t pct = CLAMP(p_percent, 0, 100);
	const int64_t rank = MAX((total_count / 100) * pct + ((total_count % 100) * pct + 99) / 100, int64_t(1));
	int64_t before = 0;
	for (int i = 0; i < BUCKET_COUNT; i++) {
		const int64_t n = counts[i];
		if (n == 0 || before + n < rank) {
			before += n;
			continue;
		}
		double lower = i > 0 ? bucket_upper(i - 1) : 0.0;
		double upper = bucket_upper(i);
		lower = MAX(lower, min_val);
		upper = MIN(upper, max_val);
		if (!std::isfinite(upper) || upper < lower) {
			return CLAMP(lower, min_val, max_val);
		}
		return lower + (upper - lower) * double(rank - before) / double(n);
	}
	return max_val;
}

Array JustAMCPMetricHistogram::to_wire_buckets() const {
	Array out;
	for (int i = 0; i < BUCKET_COUNT; i++) {
		if (counts[i] > 0) {
			Array pair;
			pair.push_back(i);
			pair.push_back(counts[i]);
			out.push_back(pair);
		}
	}
	return out;
}

// ============================================================================
// Internal capture state, input latency tracking, and telemetry observers.
// ============================================================================

namespace {

static constexpr int k_input_latency_ring_cap = 64;
static constexpr int k_max_hitches = 50;
static constexpr int k_max_profile_infos = 256;
static constexpr int k_max_capture_frames = 18000; // 5 min @ 60 fps

struct ScheduledInput {
	Dictionary payload;
	int at_ms = 0;
	int hold_ms = 0;
	int phase = 0; // 0 = pending press, 1 = pending release, 2 = done
};

struct FuncAggregate {
	String signature;
	String script;
	String function;
	int line = 0;
	uint64_t calls = 0;
	double self_time_ms = 0.0;
	double total_time_ms = 0.0;
	double internal_time_ms = 0.0;
	double max_frame_self_ms = 0.0;
	double max_frame_total_ms = 0.0;
	int frames_seen = 0;
};

struct SlowFrameRecord {
	int frame_index = 0;
	double offset_ms = 0.0;
	double unix_time = 0.0;
	double frame_time_ms = 0.0;
	double process_time_ms = 0.0;
	double physics_time_ms = 0.0;
	String scene;
	Array functions;
};

struct CaptureState {
	bool active = false;
	bool finished = false;
	bool profiler_only = false;
	bool script_profiling_started = false;
	bool profile_scripts = true;
	bool include_native = false;

	String capture_id;
	double start_unix = 0.0;
	double end_unix = 0.0;
	uint64_t start_usec = 0;
	uint64_t last_frame_end_usec = 0;
	uint64_t last_progress_push_usec = 0;
	int duration_ms = 3000;
	double hitch_threshold_ms = 50.0;
	double budget_ms = 16.6667;
	int top_frames_limit = 5;
	int top_functions_limit = 15;

	int frame_count = 0;
	int over_budget_count = 0;
	int hitches_50ms = 0;
	int hitches_100ms = 0;
	int hitches_500ms = 0;

	double process_ms_sum = 0.0;
	double process_ms_max = 0.0;
	double physics_ms_sum = 0.0;
	double physics_ms_max = 0.0;
	double nav_ms_sum = 0.0;

	double draw_calls_sum = 0.0;
	double draw_calls_max = 0.0;
	double primitives_sum = 0.0;
	double primitives_max = 0.0;
	double objects_sum = 0.0;
	double objects_max = 0.0;
	double video_mem_last = 0.0;

	double static_mem_last = 0.0;
	double static_mem_max = 0.0;
	double object_count_last = 0.0;
	double node_count_last = 0.0;
	double orphan_node_count_last = 0.0;

	String primary_scene;
	int64_t error_start_index = 0;

	JustAMCPMetricHistogram histogram;
	Vector<double> frame_times_ms;
	Vector<Dictionary> hitches;
	Vector<SlowFrameRecord> slowest_frames;
	HashMap<String, FuncAggregate> func_aggregates;
	Vector<ScheduledInput> scheduled_inputs;
	Array inputs_delivered;
	Array synthetic_errors;

	Dictionary finalized_result;
};

static Mutex g_perf_mutex;
static std::atomic<bool> g_capture_active{ false };
static std::atomic<uint64_t> g_pending_input_usec{ 0 };
static std::atomic<uint64_t> g_last_seen_input_usec{ 0 };

static double g_last_frame_ms = 0.0;
static double g_last_process_ms = 0.0;
static double g_last_physics_ms = 0.0;
static double g_input_latency_ring[k_input_latency_ring_cap] = {};
static int g_input_latency_count = 0;
static int g_input_latency_next = 0;
static double g_input_latency_last_ms = 0.0;
static uint64_t g_capture_seq = 0;
static CaptureState g_capture;

static Mutex g_telemetry_resp_mutex;
static Dictionary g_last_crash_response;
static Dictionary g_last_analytics_response;

static bool g_debugger_capture_registered = false;

#ifdef TESTS_ENABLED
static int g_test_headless_override = -1;
static String g_test_process_role_override;
#endif

static uint64_t _now_usec() {
	if (OS::get_singleton()) {
		return OS::get_singleton()->get_ticks_usec();
	}
	if (Time::get_singleton()) {
		return Time::get_singleton()->get_ticks_usec();
	}
	return 0;
}

static double _now_unix() {
	if (Time::get_singleton()) {
		return Time::get_singleton()->get_unix_time_from_system();
	}
	return 0.0;
}

static String _vsync_mode_string() {
	if (JustAMCPPerfCollector::is_headless() || !DisplayServer::get_singleton() || DisplayServer::get_singleton()->get_window_list().is_empty()) {
		return "unavailable";
	}
	switch (DisplayServer::get_singleton()->window_get_vsync_mode(DisplayServerEnums::MAIN_WINDOW_ID)) {
		case DisplayServerEnums::VSYNC_DISABLED:
			return "disabled";
		case DisplayServerEnums::VSYNC_ENABLED:
			return "enabled";
		case DisplayServerEnums::VSYNC_ADAPTIVE:
			return "adaptive";
		case DisplayServerEnums::VSYNC_MAILBOX:
			return "mailbox";
		default:
			return "unknown";
	}
}

static double _exact_percentile(Vector<double> p_sorted, double p_pct) {
	if (p_sorted.is_empty()) {
		return 0.0;
	}
	const int n = p_sorted.size();
	const double pos = (CLAMP(p_pct, 0.0, 100.0) / 100.0) * double(n - 1);
	const int lo = CLAMP(int(std::floor(pos)), 0, n - 1);
	const int hi = CLAMP(int(std::ceil(pos)), 0, n - 1);
	const double frac = pos - double(lo);
	return p_sorted[lo] + (p_sorted[hi] - p_sorted[lo]) * frac;
}

static void _record_input_latency_ms(double p_ms) {
	if (!std::isfinite(p_ms) || p_ms < 0.0) {
		return;
	}
	// Guard against stale timestamps across huge pauses (> 10s).
	if (p_ms > 10000.0) {
		return;
	}
	g_input_latency_last_ms = p_ms;
	g_input_latency_ring[g_input_latency_next] = p_ms;
	g_input_latency_next = (g_input_latency_next + 1) % k_input_latency_ring_cap;
	if (g_input_latency_count < k_input_latency_ring_cap) {
		g_input_latency_count++;
	}
}

static void _start_script_profiling(bool p_include_native) {
	for (int i = 0; i < ScriptServer::get_language_count(); i++) {
		ScriptLanguage *lang = ScriptServer::get_language(i);
		if (lang) {
			lang->profiling_set_save_native_calls(p_include_native);
			lang->profiling_start();
		}
	}
}

static void _stop_script_profiling() {
	for (int i = 0; i < ScriptServer::get_language_count(); i++) {
		ScriptLanguage *lang = ScriptServer::get_language(i);
		if (lang) {
			lang->profiling_stop();
		}
	}
}

static Array _collect_frame_script_functions(int p_limit) {
	Vector<ScriptLanguage::ProfilingInfo> buffer;
	buffer.resize(k_max_profile_infos);

	struct Entry {
		String signature;
		uint64_t calls = 0;
		double self_ms = 0.0;
		double total_ms = 0.0;
		double internal_ms = 0.0;
	};
	Vector<Entry> entries;

	for (int i = 0; i < ScriptServer::get_language_count(); i++) {
		ScriptLanguage *lang = ScriptServer::get_language(i);
		if (!lang) {
			continue;
		}
		const int count = lang->profiling_get_frame_data(buffer.ptrw(), k_max_profile_infos);
		for (int j = 0; j < count; j++) {
			const ScriptLanguage::ProfilingInfo &info = buffer[j];
			if (info.call_count == 0 && info.total_time == 0 && info.self_time == 0) {
				continue;
			}
			Entry e;
			e.signature = String(info.signature);
			e.calls = info.call_count;
			e.self_ms = double(info.self_time) / 1000.0;
			e.total_ms = double(info.total_time) / 1000.0;
			e.internal_ms = double(info.internal_time) / 1000.0;
			entries.push_back(e);
		}
	}

	// Sort descending by total_time_ms (then self_time_ms).
	for (int i = 1; i < entries.size(); i++) {
		Entry key = entries[i];
		int j = i - 1;
		while (j >= 0 && (entries[j].total_ms < key.total_ms || (entries[j].total_ms == key.total_ms && entries[j].self_ms < key.self_ms))) {
			entries.write[j + 1] = entries[j];
			j--;
		}
		entries.write[j + 1] = key;
	}

	Array out;
	const int cap = MIN(entries.size(), MAX(p_limit, 1));
	for (int i = 0; i < cap; i++) {
		Dictionary row = JustAMCPPerfCollector::parse_script_signature(entries[i].signature);
		row["calls"] = int64_t(entries[i].calls);
		row["self_time_ms"] = entries[i].self_ms;
		row["total_time_ms"] = entries[i].total_ms;
		row["internal_time_ms"] = entries[i].internal_ms;
		out.push_back(row);
	}
	return out;
}

static Array _collect_runtime_errors_since(int64_t p_since_index) {
	JustAMCPRuntime *rt = JustAMCPRuntime::get_singleton();
	if (!rt) {
		return Array();
	}
	Dictionary params;
	params["since_index"] = p_since_index;
	Dictionary resp = rt->execute_command("runtime_get_errors", params);
	Variant errs = resp.get("errors", Array());
	return errs.get_type() == Variant::ARRAY ? Array(errs) : Array();
}

static int64_t _current_runtime_error_index() {
	JustAMCPRuntime *rt = JustAMCPRuntime::get_singleton();
	if (!rt) {
		return 0;
	}
	Dictionary params;
	params["since_index"] = 0;
	Dictionary resp = rt->execute_command("runtime_get_errors", params);
	return int64_t(resp.get("next_index", 0));
}

static Array _find_nearby_errors(const Array &p_all_errors, double p_unix_time, double p_window_sec = 0.5) {
	Array nearby;
	for (int i = 0; i < p_all_errors.size(); i++) {
		if (p_all_errors[i].get_type() != Variant::DICTIONARY) {
			continue;
		}
		Dictionary e = p_all_errors[i];
		const String t = String(e.get("type", ""));
		if (t != "error" && t != "warning") {
			continue;
		}
		const double ts = double(e.get("timestamp", 0.0));
		if (p_unix_time <= 0.0 || ts <= 0.0 || std::fabs(ts - p_unix_time) <= p_window_sec) {
			Dictionary item = e.duplicate();
			item["correlation"] = "timing_only";
			nearby.push_back(item);
			if (nearby.size() >= 10) {
				break;
			}
		}
	}
	return nearby;
}

static Dictionary _deliver_scheduled_input(const Dictionary &p_input, int p_edge) {
	Dictionary delivered;
	delivered["ok"] = false;
	const String kind = String(p_input.get("kind", p_input.get("type", "action"))).to_lower();
	delivered["kind"] = kind;
	delivered["edge"] = p_edge == 1 ? "release" : "press";

	JustAMCPRuntime *rt = JustAMCPRuntime::get_singleton();
	if (!rt) {
		delivered["error"] = "JustAMCPRuntime singleton unavailable";
		return delivered;
	}

	Dictionary cmd;
	String command;
	if (kind == "action" || kind == "sustain" || kind == "release") {
		command = "inject_action";
		cmd["action"] = p_input.get("action", p_input.get("name", ""));
		if (kind == "sustain") {
			cmd["pressed"] = true;
		} else if (kind == "release") {
			cmd["pressed"] = false;
		} else {
			cmd["pressed"] = p_edge == 0;
		}
	} else if (kind == "key") {
		command = "inject_key";
		if (p_input.has("action")) {
			cmd["action"] = p_input["action"];
		}
		if (p_input.has("keycode")) {
			cmd["keycode"] = p_input["keycode"];
		}
		cmd["pressed"] = p_edge == 0;
	} else if (kind == "mouse" || kind == "mouse_click" || kind == "click") {
		command = "inject_mouse_click";
		cmd["x"] = p_input.get("x", 0.0);
		cmd["y"] = p_input.get("y", 0.0);
		cmd["button"] = p_input.get("button", 1);
		cmd["pressed"] = p_edge == 0;
	} else if (kind == "motion" || kind == "mouse_motion") {
		command = "inject_mouse_motion";
		cmd["x"] = p_input.get("x", 0.0);
		cmd["y"] = p_input.get("y", 0.0);
		cmd["relative_x"] = p_input.get("relative_x", 0.0);
		cmd["relative_y"] = p_input.get("relative_y", 0.0);
	} else {
		delivered["error"] = "Unsupported input kind: " + kind;
		return delivered;
	}

	Dictionary resp = rt->execute_command(command, cmd);
	const bool ok = String(resp.get("type", "")) != "error";
	delivered["ok"] = ok;
	if (!ok) {
		delivered["error"] = resp.get("message", "Input injection failed");
	}
	return delivered;
}

static Array _build_top_functions_array(const HashMap<String, FuncAggregate> &p_aggregates, int p_limit) {
	Vector<FuncAggregate> list;
	for (const KeyValue<String, FuncAggregate> &kv : p_aggregates) {
		list.push_back(kv.value);
	}
	for (int i = 1; i < list.size(); i++) {
		FuncAggregate key = list[i];
		int j = i - 1;
		while (j >= 0 && (list[j].self_time_ms < key.self_time_ms || (list[j].self_time_ms == key.self_time_ms && list[j].total_time_ms < key.total_time_ms))) {
			list.write[j + 1] = list[j];
			j--;
		}
		list.write[j + 1] = key;
	}
	Array out;
	const int cap = MIN(list.size(), MAX(p_limit, 1));
	for (int i = 0; i < cap; i++) {
		const FuncAggregate &f = list[i];
		Dictionary row;
		row["signature"] = f.signature;
		row["script"] = f.script;
		row["function"] = f.function;
		row["line"] = f.line;
		row["calls"] = int64_t(f.calls);
		row["self_time_ms"] = f.self_time_ms;
		row["total_time_ms"] = f.total_time_ms;
		row["internal_time_ms"] = f.internal_time_ms;
		row["avg_self_time_ms"] = f.frames_seen > 0 ? (f.self_time_ms / double(f.frames_seen)) : 0.0;
		row["max_frame_self_ms"] = f.max_frame_self_ms;
		row["max_frame_total_ms"] = f.max_frame_total_ms;
		row["frames_seen"] = f.frames_seen;
		out.push_back(row);
	}
	return out;
}

static Array _build_slowest_frames_array(const Vector<SlowFrameRecord> &p_slowest) {
	Array out;
	for (int i = 0; i < p_slowest.size(); i++) {
		const SlowFrameRecord &r = p_slowest[i];
		Dictionary row;
		row["frame_index"] = r.frame_index;
		row["offset_ms"] = r.offset_ms;
		row["timestamp"] = r.unix_time;
		row["frame_time_ms"] = r.frame_time_ms;
		row["process_time_ms"] = r.process_time_ms;
		row["physics_time_ms"] = r.physics_time_ms;
		row["scene"] = r.scene;
		row["functions"] = r.functions;
		out.push_back(row);
	}
	return out;
}

static Dictionary _build_capture_summary_locked(const CaptureState &p_cap, bool p_final) {
	Dictionary res;
	res["ok"] = true;
	res["capture_id"] = p_cap.capture_id;
	res["finished"] = p_final;
	res["incomplete"] = !p_final;
	res["measured_process"] = JustAMCPPerfCollector::current_process_role();
	const bool headless = JustAMCPPerfCollector::is_headless();
	res["headless"] = headless;
	res["scene"] = p_cap.primary_scene;

	const uint64_t now_usec = _now_usec();
	const double elapsed_ms = p_cap.start_usec > 0 && now_usec >= p_cap.start_usec
			? double(now_usec - p_cap.start_usec) / 1000.0
			: double(p_cap.duration_ms);
	res["duration_ms"] = p_final && p_cap.end_unix > p_cap.start_unix ? (p_cap.end_unix - p_cap.start_unix) * 1000.0 : elapsed_ms;
	res["requested_duration_ms"] = p_cap.duration_ms;
	res["frame_count"] = p_cap.frame_count;
	res["vsync_mode"] = _vsync_mode_string();
	res["max_fps"] = Engine::get_singleton() ? Engine::get_singleton()->get_max_fps() : 0;

	Vector<double> sorted = p_cap.frame_times_ms;
	sorted.sort();

	const double p50 = _exact_percentile(sorted, 50.0);
	const double p75 = _exact_percentile(sorted, 75.0);
	const double p90 = _exact_percentile(sorted, 90.0);
	const double p95 = _exact_percentile(sorted, 95.0);
	const double p99 = _exact_percentile(sorted, 99.0);
	const double min_ms = p_cap.histogram.get_min();
	const double max_ms = p_cap.histogram.get_max();
	const double avg_ms = p_cap.frame_count > 0 ? (p_cap.histogram.get_sum() / double(p_cap.frame_count)) : 0.0;
	const double over_budget_ratio = p_cap.frame_count > 0 ? (double(p_cap.over_budget_count) / double(p_cap.frame_count)) : 0.0;

	res["metric_name"] = "frame_time";
	res["metric_type"] = "distribution";
	res["unit"] = "ms";

	res["p50_ms"] = p50;
	res["p75_ms"] = p75;
	res["p90_ms"] = p90;
	res["p95_ms"] = p95;
	res["p99_ms"] = p99;
	res["min_ms"] = min_ms;
	res["max_ms"] = max_ms;
	res["avg_ms"] = avg_ms;

	// Window compatible with #210 / #211 metrics API.
	Dictionary frame_window;
	frame_window["name"] = "frame_time";
	frame_window["type"] = "distribution";
	frame_window["unit"] = "ms";
	frame_window["start"] = p_cap.start_unix;
	frame_window["end"] = p_final ? p_cap.end_unix : _now_unix();
	frame_window["count"] = int64_t(p_cap.histogram.get_count());
	frame_window["sum"] = p_cap.histogram.get_sum();
	frame_window["min"] = min_ms;
	frame_window["max"] = max_ms;
	frame_window["avg"] = avg_ms;
	frame_window["p50"] = p50;
	frame_window["p75"] = p75;
	frame_window["p90"] = p90;
	frame_window["p95"] = p95;
	frame_window["p99"] = p99;
	frame_window["histogram_p50"] = p_cap.histogram.percentile(50);
	frame_window["histogram_p95"] = p_cap.histogram.percentile(95);
	frame_window["histogram_p99"] = p_cap.histogram.percentile(99);
	frame_window["budget_ms"] = p_cap.budget_ms;
	frame_window["over_budget_count"] = p_cap.over_budget_count;
	frame_window["over_budget_ratio"] = over_budget_ratio;
	frame_window["hitches_50ms"] = p_cap.hitches_50ms;
	frame_window["hitches_100ms"] = p_cap.hitches_100ms;
	frame_window["hitches_500ms"] = p_cap.hitches_500ms;
	frame_window["buckets"] = p_cap.histogram.to_wire_buckets();
	frame_window["bucket_layout"] = "blazium_log2_8_402";
	res["frame_time"] = frame_window;
	res["metric_window"] = frame_window;

	Dictionary histogram_info;
	histogram_info["bucket_count"] = JustAMCPMetricHistogram::BUCKET_COUNT;
	histogram_info["buckets_per_doubling"] = JustAMCPMetricHistogram::BUCKETS_PER_DOUBLING;
	histogram_info["first_exponent"] = JustAMCPMetricHistogram::FIRST_EXPONENT;
	histogram_info["layout"] = "blazium_log2_8_402";
	histogram_info["count"] = int64_t(p_cap.histogram.get_count());
	histogram_info["buckets"] = frame_window["buckets"];
	res["histogram"] = histogram_info;

	Dictionary cpu;
	cpu["unit"] = "ms";
	cpu["process_ms_avg"] = p_cap.frame_count > 0 ? (p_cap.process_ms_sum / double(p_cap.frame_count)) : 0.0;
	cpu["process_ms_max"] = p_cap.process_ms_max;
	cpu["physics_ms_avg"] = p_cap.frame_count > 0 ? (p_cap.physics_ms_sum / double(p_cap.frame_count)) : 0.0;
	cpu["physics_ms_max"] = p_cap.physics_ms_max;
	cpu["navigation_ms_avg"] = p_cap.frame_count > 0 ? (p_cap.nav_ms_sum / double(p_cap.frame_count)) : 0.0;
	res["cpu"] = cpu;

	Dictionary rendering;
	res["gpu_counters_available"] = !headless;
	if (headless) {
		rendering["available"] = false;
		rendering["reason"] = "headless";
		res["headless_note"] = "Game ran in headless mode: frame timings are valid, but GPU/render counters (draw calls, primitives, video memory) are unavailable.";
	} else {
		rendering["available"] = true;
		rendering["draw_calls_avg"] = p_cap.frame_count > 0 ? (p_cap.draw_calls_sum / double(p_cap.frame_count)) : 0.0;
		rendering["draw_calls_max"] = p_cap.draw_calls_max;
		rendering["primitives_avg"] = p_cap.frame_count > 0 ? (p_cap.primitives_sum / double(p_cap.frame_count)) : 0.0;
		rendering["primitives_max"] = p_cap.primitives_max;
		rendering["objects_avg"] = p_cap.frame_count > 0 ? (p_cap.objects_sum / double(p_cap.frame_count)) : 0.0;
		rendering["objects_max"] = p_cap.objects_max;
		rendering["video_mem_bytes"] = p_cap.video_mem_last;
	}
	res["rendering"] = rendering;

	Dictionary memory;
	memory["static_bytes"] = p_cap.static_mem_last;
	memory["static_max_bytes"] = p_cap.static_mem_max;
	memory["objects"] = p_cap.object_count_last;
	memory["nodes"] = p_cap.node_count_last;
	memory["orphan_nodes"] = p_cap.orphan_node_count_last;
	res["memory"] = memory;

	Array all_errors = _collect_runtime_errors_since(p_cap.error_start_index);
	for (int i = 0; i < p_cap.synthetic_errors.size(); i++) {
		all_errors.push_back(p_cap.synthetic_errors[i]);
	}

	Array hitches_out;
	for (int i = 0; i < p_cap.hitches.size(); i++) {
		Dictionary h = p_cap.hitches[i].duplicate(true);
		const double h_ts = double(h.get("timestamp", 0.0));
		Array existing_nearby = h.get("nearby_errors", Array());
		if (existing_nearby.is_empty()) {
			h["nearby_errors"] = _find_nearby_errors(all_errors, h_ts);
		}
		h["error_correlation"] = "timing_only";
		hitches_out.push_back(h);
	}

	res["hitch_threshold_ms"] = p_cap.hitch_threshold_ms;
	res["hitch_count"] = hitches_out.size();
	res["hitches"] = hitches_out;
	res["errors"] = all_errors;
	res["slowest_frames"] = _build_slowest_frames_array(p_cap.slowest_frames);
	res["top_functions"] = _build_top_functions_array(p_cap.func_aggregates, p_cap.top_functions_limit);
	if (!p_cap.inputs_delivered.is_empty() || !p_cap.scheduled_inputs.is_empty()) {
		res["inputs_delivered"] = p_cap.inputs_delivered;
	}
	res["input_latency"] = JustAMCPPerfCollector::get_input_latency_snapshot();

	return res;
}

static void _record_frame_into_capture_locked(
		CaptureState &r_cap,
		double p_frame_ms,
		double p_process_ms,
		double p_physics_ms,
		double p_nav_ms,
		const String &p_scene,
		const Array &p_script_functions,
		const Array &p_synthetic_frame_errors) {
	if (!r_cap.active || r_cap.finished) {
		return;
	}
	const int frame_idx = r_cap.frame_count;
	const uint64_t now_usec = _now_usec();
	const double offset_ms = r_cap.start_usec > 0 && now_usec >= r_cap.start_usec
			? double(now_usec - r_cap.start_usec) / 1000.0
			: double(frame_idx) * 16.6667;
	const double unix_now = _now_unix();

	if (r_cap.primary_scene.is_empty() && !p_scene.is_empty()) {
		r_cap.primary_scene = p_scene;
	}

	r_cap.frame_count++;
	r_cap.histogram.add_sample(p_frame_ms);
	if (r_cap.frame_times_ms.size() < k_max_capture_frames) {
		r_cap.frame_times_ms.push_back(p_frame_ms);
	}
	if (p_frame_ms > r_cap.budget_ms) {
		r_cap.over_budget_count++;
	}
	if (p_frame_ms >= 50.0) {
		r_cap.hitches_50ms++;
	}
	if (p_frame_ms >= 100.0) {
		r_cap.hitches_100ms++;
	}
	if (p_frame_ms >= 500.0) {
		r_cap.hitches_500ms++;
	}

	r_cap.process_ms_sum += p_process_ms;
	r_cap.process_ms_max = MAX(r_cap.process_ms_max, p_process_ms);
	r_cap.physics_ms_sum += p_physics_ms;
	r_cap.physics_ms_max = MAX(r_cap.physics_ms_max, p_physics_ms);
	r_cap.nav_ms_sum += p_nav_ms;

	Performance *perf = Performance::get_singleton();
	if (perf) {
		if (!JustAMCPPerfCollector::is_headless() && RenderingServer::get_singleton()) {
			const double dc = perf->get_monitor(Performance::RENDER_TOTAL_DRAW_CALLS_IN_FRAME);
			const double prim = perf->get_monitor(Performance::RENDER_TOTAL_PRIMITIVES_IN_FRAME);
			const double objs = perf->get_monitor(Performance::RENDER_TOTAL_OBJECTS_IN_FRAME);
			r_cap.draw_calls_sum += dc;
			r_cap.draw_calls_max = MAX(r_cap.draw_calls_max, dc);
			r_cap.primitives_sum += prim;
			r_cap.primitives_max = MAX(r_cap.primitives_max, prim);
			r_cap.objects_sum += objs;
			r_cap.objects_max = MAX(r_cap.objects_max, objs);
			r_cap.video_mem_last = perf->get_monitor(Performance::RENDER_VIDEO_MEM_USED);
		}
		r_cap.static_mem_last = perf->get_monitor(Performance::MEMORY_STATIC);
		r_cap.static_mem_max = MAX(r_cap.static_mem_max, perf->get_monitor(Performance::MEMORY_STATIC_MAX));
		r_cap.object_count_last = perf->get_monitor(Performance::OBJECT_COUNT);
		r_cap.node_count_last = perf->get_monitor(Performance::OBJECT_NODE_COUNT);
		r_cap.orphan_node_count_last = perf->get_monitor(Performance::OBJECT_ORPHAN_NODE_COUNT);
	}

	// Accumulate script function statistics.
	for (int i = 0; i < p_script_functions.size(); i++) {
		if (p_script_functions[i].get_type() != Variant::DICTIONARY) {
			continue;
		}
		Dictionary fn = p_script_functions[i];
		String sig = String(fn.get("signature", ""));
		if (sig.is_empty()) {
			const String sc = String(fn.get("script", ""));
			const int ln = int(fn.get("line", 0));
			const String nm = String(fn.get("function", ""));
			sig = sc + "::" + itos(ln) + "::" + nm;
		}
		FuncAggregate &agg = r_cap.func_aggregates[sig];
		if (agg.signature.is_empty()) {
			Dictionary parsed = JustAMCPPerfCollector::parse_script_signature(sig);
			agg.signature = sig;
			agg.script = String(fn.get("script", parsed.get("script", "")));
			agg.function = String(fn.get("function", parsed.get("function", "")));
			agg.line = int(fn.get("line", parsed.get("line", 0)));
		}
		const double self_ms = double(fn.get("self_time_ms", 0.0));
		const double total_ms = double(fn.get("total_time_ms", self_ms));
		const double internal_ms = double(fn.get("internal_time_ms", 0.0));
		const uint64_t calls = uint64_t(MAX(int64_t(0), int64_t(fn.get("calls", 1))));
		agg.calls += calls;
		agg.self_time_ms += self_ms;
		agg.total_time_ms += total_ms;
		agg.internal_time_ms += internal_ms;
		agg.max_frame_self_ms = MAX(agg.max_frame_self_ms, self_ms);
		agg.max_frame_total_ms = MAX(agg.max_frame_total_ms, total_ms);
		agg.frames_seen++;
	}

	// Track synthetic errors if supplied in unit tests.
	for (int i = 0; i < p_synthetic_frame_errors.size(); i++) {
		if (p_synthetic_frame_errors[i].get_type() == Variant::DICTIONARY) {
			Dictionary e = Dictionary(p_synthetic_frame_errors[i]).duplicate();
			if (!e.has("timestamp")) {
				e["timestamp"] = unix_now;
			}
			if (!e.has("type")) {
				e["type"] = "error";
			}
			r_cap.synthetic_errors.push_back(e);
		} else if (p_synthetic_frame_errors[i].get_type() == Variant::STRING) {
			Dictionary e;
			e["type"] = "error";
			e["message"] = String(p_synthetic_frame_errors[i]);
			e["timestamp"] = unix_now;
			r_cap.synthetic_errors.push_back(e);
		}
	}

	// Record hitch if frame exceeded threshold.
	if (p_frame_ms >= r_cap.hitch_threshold_ms) {
		Dictionary hitch;
		hitch["frame_index"] = frame_idx;
		hitch["offset_ms"] = offset_ms;
		hitch["timestamp"] = unix_now;
		hitch["frame_time_ms"] = p_frame_ms;
		hitch["process_time_ms"] = p_process_ms;
		hitch["physics_time_ms"] = p_physics_ms;
		hitch["scene"] = p_scene;
		hitch["script_functions"] = p_script_functions;
		if (!p_synthetic_frame_errors.is_empty()) {
			Array nearby;
			for (int i = 0; i < p_synthetic_frame_errors.size(); i++) {
				Dictionary e;
				if (p_synthetic_frame_errors[i].get_type() == Variant::DICTIONARY) {
					e = Dictionary(p_synthetic_frame_errors[i]).duplicate();
				} else {
					e["type"] = "error";
					e["message"] = String(p_synthetic_frame_errors[i]);
				}
				e["timestamp"] = unix_now;
				e["correlation"] = "timing_only";
				nearby.push_back(e);
			}
			hitch["nearby_errors"] = nearby;
		}
		if (r_cap.hitches.size() < k_max_hitches) {
			r_cap.hitches.push_back(hitch);
		} else {
			// Replace the smallest recorded hitch if this one is worse.
			int min_idx = 0;
			double min_h = double(r_cap.hitches[0].get("frame_time_ms", 0.0));
			for (int i = 1; i < r_cap.hitches.size(); i++) {
				const double cur = double(r_cap.hitches[i].get("frame_time_ms", 0.0));
				if (cur < min_h) {
					min_h = cur;
					min_idx = i;
				}
			}
			if (p_frame_ms > min_h) {
				r_cap.hitches.write[min_idx] = hitch;
			}
		}
	}

	// Track top N slowest frames.
	const int slow_limit = CLAMP(r_cap.top_frames_limit, 1, 20);
	bool insert_slow = r_cap.slowest_frames.size() < slow_limit;
	if (!insert_slow && p_frame_ms > r_cap.slowest_frames[r_cap.slowest_frames.size() - 1].frame_time_ms) {
		insert_slow = true;
	}
	if (insert_slow) {
		SlowFrameRecord rec;
		rec.frame_index = frame_idx;
		rec.offset_ms = offset_ms;
		rec.unix_time = unix_now;
		rec.frame_time_ms = p_frame_ms;
		rec.process_time_ms = p_process_ms;
		rec.physics_time_ms = p_physics_ms;
		rec.scene = p_scene;
		rec.functions = p_script_functions;
		r_cap.slowest_frames.push_back(rec);
		for (int i = r_cap.slowest_frames.size() - 1; i > 0; i--) {
			if (r_cap.slowest_frames[i].frame_time_ms > r_cap.slowest_frames[i - 1].frame_time_ms) {
				SlowFrameRecord tmp = r_cap.slowest_frames[i - 1];
				r_cap.slowest_frames.write[i - 1] = r_cap.slowest_frames[i];
				r_cap.slowest_frames.write[i] = tmp;
			} else {
				break;
			}
		}
		if (r_cap.slowest_frames.size() > slow_limit) {
			r_cap.slowest_frames.resize(slow_limit);
		}
	}
}

static void _finalize_capture_locked(CaptureState &r_cap) {
	if (r_cap.finished) {
		return;
	}
	r_cap.active = false;
	r_cap.finished = true;
	r_cap.end_unix = _now_unix();
	g_capture_active.store(false, std::memory_order_release);
	if (r_cap.script_profiling_started) {
		_stop_script_profiling();
		r_cap.script_profiling_started = false;
	}
	r_cap.finalized_result = _build_capture_summary_locked(r_cap, true);
}

static Error _debugger_capture_callback(void *p_user, const String &p_msg, const Array &p_args, bool &r_captured) {
	(void)p_user;
	if (p_msg != "cmd") {
		return OK;
	}
	r_captured = true;
	if (p_args.size() < 2) {
		return OK;
	}
	const int64_t req_id = int64_t(p_args[0]);
	const String command = String(p_args[1]);
	Dictionary params;
	if (p_args.size() >= 3) {
		if (p_args[2].get_type() == Variant::DICTIONARY) {
			params = p_args[2];
		} else if (p_args[2].get_type() == Variant::STRING) {
			const Variant parsed = JSON::parse_string(String(p_args[2]));
			if (parsed.get_type() == Variant::DICTIONARY) {
				params = parsed;
			}
		}
	}

	Dictionary response = JustAMCPPerfCollector::execute_runtime_perf_command(command, params);
	if (EngineDebugger::is_active() && EngineDebugger::get_singleton()) {
		Array reply;
		reply.push_back(req_id);
		reply.push_back(JSON::stringify(response));
		EngineDebugger::get_singleton()->send_message("justamcp:reply", reply);
	}
	return OK;
}

} // namespace

class JustAMCPTelemetryObserver : public Object {
public:
	void _on_crash_upload_succeeded(const String &p_id, int p_response_code) {
		JustAMCPPerfCollector::record_crash_service_response(p_id, true, p_response_code, "ok");
	}

	void _on_crash_upload_failed(const String &p_id, const String &p_error, int p_response_code) {
		JustAMCPPerfCollector::record_crash_service_response(p_id, false, p_response_code, p_error);
	}

	void _on_analytics_flush_succeeded(int p_count) {
		JustAMCPPerfCollector::record_analytics_service_response(true, p_count, "ok");
	}

	void _on_analytics_flush_failed(const String &p_message) {
		JustAMCPPerfCollector::record_analytics_service_response(false, 0, p_message);
	}
};

static JustAMCPTelemetryObserver *g_telemetry_observer = nullptr;

// ============================================================================
// JustAMCPPerfCollector public API
// ============================================================================

void JustAMCPPerfCollector::register_debugger_capture() {
	if (g_debugger_capture_registered) {
		return;
	}
	if (!EngineDebugger::has_capture("justamcp")) {
		EngineDebugger::register_message_capture("justamcp", EngineDebugger::Capture(nullptr, &_debugger_capture_callback));
		g_debugger_capture_registered = true;
	}
}

void JustAMCPPerfCollector::unregister_debugger_capture() {
	if (!g_debugger_capture_registered) {
		return;
	}
	if (EngineDebugger::has_capture("justamcp")) {
		EngineDebugger::unregister_message_capture("justamcp");
	}
	g_debugger_capture_registered = false;
}

void JustAMCPPerfCollector::attach_telemetry_observers() {
	if (g_telemetry_observer) {
		return;
	}
	g_telemetry_observer = memnew(JustAMCPTelemetryObserver);
#ifdef MODULE_CRASH_REPORTER_ENABLED
	if (CrashReporter *cr = CrashReporter::get_singleton()) {
		if (!cr->is_connected(SNAME("upload_succeeded"), callable_mp(g_telemetry_observer, &JustAMCPTelemetryObserver::_on_crash_upload_succeeded))) {
			cr->connect(SNAME("upload_succeeded"), callable_mp(g_telemetry_observer, &JustAMCPTelemetryObserver::_on_crash_upload_succeeded));
		}
		if (!cr->is_connected(SNAME("upload_failed"), callable_mp(g_telemetry_observer, &JustAMCPTelemetryObserver::_on_crash_upload_failed))) {
			cr->connect(SNAME("upload_failed"), callable_mp(g_telemetry_observer, &JustAMCPTelemetryObserver::_on_crash_upload_failed));
		}
	}
#endif
#ifdef MODULE_ANALYTICS_ENABLED
	if (Analytics *an = Analytics::get_singleton()) {
		if (!an->is_connected(SNAME("flush_succeeded"), callable_mp(g_telemetry_observer, &JustAMCPTelemetryObserver::_on_analytics_flush_succeeded))) {
			an->connect(SNAME("flush_succeeded"), callable_mp(g_telemetry_observer, &JustAMCPTelemetryObserver::_on_analytics_flush_succeeded));
		}
		if (!an->is_connected(SNAME("flush_failed"), callable_mp(g_telemetry_observer, &JustAMCPTelemetryObserver::_on_analytics_flush_failed))) {
			an->connect(SNAME("flush_failed"), callable_mp(g_telemetry_observer, &JustAMCPTelemetryObserver::_on_analytics_flush_failed));
		}
	}
#endif
}

void JustAMCPPerfCollector::detach_telemetry_observers() {
	if (!g_telemetry_observer) {
		return;
	}
#ifdef MODULE_CRASH_REPORTER_ENABLED
	if (CrashReporter *cr = CrashReporter::get_singleton()) {
		if (cr->is_connected(SNAME("upload_succeeded"), callable_mp(g_telemetry_observer, &JustAMCPTelemetryObserver::_on_crash_upload_succeeded))) {
			cr->disconnect(SNAME("upload_succeeded"), callable_mp(g_telemetry_observer, &JustAMCPTelemetryObserver::_on_crash_upload_succeeded));
		}
		if (cr->is_connected(SNAME("upload_failed"), callable_mp(g_telemetry_observer, &JustAMCPTelemetryObserver::_on_crash_upload_failed))) {
			cr->disconnect(SNAME("upload_failed"), callable_mp(g_telemetry_observer, &JustAMCPTelemetryObserver::_on_crash_upload_failed));
		}
	}
#endif
#ifdef MODULE_ANALYTICS_ENABLED
	if (Analytics *an = Analytics::get_singleton()) {
		if (an->is_connected(SNAME("flush_succeeded"), callable_mp(g_telemetry_observer, &JustAMCPTelemetryObserver::_on_analytics_flush_succeeded))) {
			an->disconnect(SNAME("flush_succeeded"), callable_mp(g_telemetry_observer, &JustAMCPTelemetryObserver::_on_analytics_flush_succeeded));
		}
		if (an->is_connected(SNAME("flush_failed"), callable_mp(g_telemetry_observer, &JustAMCPTelemetryObserver::_on_analytics_flush_failed))) {
			an->disconnect(SNAME("flush_failed"), callable_mp(g_telemetry_observer, &JustAMCPTelemetryObserver::_on_analytics_flush_failed));
		}
	}
#endif
	memdelete(g_telemetry_observer);
	g_telemetry_observer = nullptr;
}

String JustAMCPPerfCollector::current_process_role() {
#ifdef TESTS_ENABLED
	if (!g_test_process_role_override.is_empty()) {
		return g_test_process_role_override;
	}
#endif
#ifdef TOOLS_ENABLED
	if (Engine::get_singleton() && Engine::get_singleton()->is_editor_hint()) {
		return "editor";
	}
#endif
	return "game";
}

bool JustAMCPPerfCollector::is_headless() {
#ifdef TESTS_ENABLED
	if (g_test_headless_override == 0) {
		return false;
	}
	if (g_test_headless_override == 1) {
		return true;
	}
#endif
	DisplayServer *ds = DisplayServer::get_singleton();
	if (!ds) {
		return true;
	}
	return ds->get_name() == "headless";
}

String JustAMCPPerfCollector::current_scene_path() {
	SceneTree *tree = OS::get_singleton() ? Object::cast_to<SceneTree>(OS::get_singleton()->get_main_loop()) : nullptr;
	if (!tree) {
		tree = SceneTree::get_singleton();
	}
	if (tree && tree->get_current_scene()) {
		Node *scene = tree->get_current_scene();
		const String path = scene->get_scene_file_path();
		return path.is_empty() ? String(scene->get_name()) : path;
	}
	return String();
}

Dictionary JustAMCPPerfCollector::parse_script_signature(const String &p_signature) {
	Dictionary out;
	out["signature"] = p_signature;
	Vector<String> parts = p_signature.split("::");
	if (parts.size() >= 3) {
		out["script"] = parts[0];
		out["line"] = parts[1].to_int();
		out["function"] = parts[2];
	} else if (parts.size() == 2) {
		out["script"] = parts[0];
		out["line"] = 0;
		out["function"] = parts[1];
	} else {
		out["script"] = String();
		out["line"] = 0;
		out["function"] = p_signature;
	}
	return out;
}

void JustAMCPPerfCollector::note_input_received(uint64_t p_usec) {
	if (p_usec == 0) {
		p_usec = _now_usec();
	}
	g_pending_input_usec.store(p_usec, std::memory_order_release);
}

void JustAMCPPerfCollector::on_frame(uint64_t p_frame_usec, uint64_t p_process_usec, uint64_t p_physics_usec, uint64_t p_navigation_usec, double p_physics_frame_time) {
	(void)p_physics_frame_time;
	const uint64_t now_usec = _now_usec();

	// Check both explicit MCP input injection and Input::parse_input_event timestamps.
	uint64_t observed_input_usec = g_pending_input_usec.exchange(0, std::memory_order_acq_rel);
	if (Input *inp = Input::get_singleton()) {
		const uint64_t core_input = inp->get_last_input_event_usec();
		const uint64_t prev_seen = g_last_seen_input_usec.load(std::memory_order_acquire);
		if (core_input > 0 && core_input != prev_seen) {
			g_last_seen_input_usec.store(core_input, std::memory_order_release);
			if (observed_input_usec == 0 || core_input < observed_input_usec) {
				observed_input_usec = core_input;
			}
		}
	}

	const double work_frame_ms = double(p_frame_usec) / 1000.0;
	const double process_ms = double(p_process_usec) / 1000.0;
	const double physics_ms = double(p_physics_usec) / 1000.0;
	const double nav_ms = double(p_navigation_usec) / 1000.0;

	// Fast path when no capture is active: only update last-frame & input latency.
	if (!g_capture_active.load(std::memory_order_acquire)) {
		if (observed_input_usec > 0 && now_usec >= observed_input_usec) {
			MutexLock lock(g_perf_mutex);
			g_last_frame_ms = work_frame_ms;
			g_last_process_ms = process_ms;
			g_last_physics_ms = physics_ms;
			_record_input_latency_ms(double(now_usec - observed_input_usec) / 1000.0);
		} else {
			g_last_frame_ms = work_frame_ms;
			g_last_process_ms = process_ms;
			g_last_physics_ms = physics_ms;
		}
		return;
	}

	// Capture path: collect full frame timing, script profiler frame data, and scheduled inputs.
	Array frame_functions;
	bool should_profile_scripts = false;
	int top_fn_limit = 15;
	Vector<Dictionary> inputs_to_fire;
	Vector<int> input_edges;

	{
		MutexLock lock(g_perf_mutex);
		g_last_frame_ms = work_frame_ms;
		g_last_process_ms = process_ms;
		g_last_physics_ms = physics_ms;
		if (observed_input_usec > 0 && now_usec >= observed_input_usec) {
			_record_input_latency_ms(double(now_usec - observed_input_usec) / 1000.0);
		}
		if (!g_capture.active || g_capture.finished) {
			g_capture_active.store(false, std::memory_order_release);
			return;
		}
		should_profile_scripts = g_capture.profile_scripts && g_capture.script_profiling_started;
		top_fn_limit = g_capture.top_functions_limit;

		const int elapsed_ms = g_capture.start_usec > 0 && now_usec >= g_capture.start_usec
				? int((now_usec - g_capture.start_usec) / 1000ULL)
				: 0;
		for (int i = 0; i < g_capture.scheduled_inputs.size(); i++) {
			ScheduledInput &si = g_capture.scheduled_inputs.write[i];
			if (si.phase == 0 && elapsed_ms >= si.at_ms) {
				inputs_to_fire.push_back(si.payload);
				input_edges.push_back(0);
				si.phase = si.hold_ms > 0 ? 1 : 2;
			} else if (si.phase == 1 && elapsed_ms >= si.at_ms + si.hold_ms) {
				inputs_to_fire.push_back(si.payload);
				input_edges.push_back(1);
				si.phase = 2;
			}
		}
	}

	if (should_profile_scripts) {
		frame_functions = _collect_frame_script_functions(MAX(top_fn_limit, 15));
	}

	Array delivered_now;
	for (int i = 0; i < inputs_to_fire.size(); i++) {
		delivered_now.push_back(_deliver_scheduled_input(inputs_to_fire[i], input_edges[i]));
	}

	const String scene = current_scene_path();
	String push_progress_id;
	String push_progress_json;
	bool push_is_final = false;

	{
		MutexLock lock(g_perf_mutex);
		if (!g_capture.active || g_capture.finished) {
			return;
		}
		for (int i = 0; i < delivered_now.size(); i++) {
			g_capture.inputs_delivered.push_back(delivered_now[i]);
		}

		// Measure full wall-clock frame time (including render/swap stalls) after frame 0.
		double full_frame_ms = work_frame_ms;
		if (g_capture.last_frame_end_usec > 0 && now_usec >= g_capture.last_frame_end_usec) {
			const double wall_delta_ms = double(now_usec - g_capture.last_frame_end_usec) / 1000.0;
			full_frame_ms = MAX(work_frame_ms, wall_delta_ms);
		}
		g_capture.last_frame_end_usec = now_usec;

		_record_frame_into_capture_locked(g_capture, full_frame_ms, process_ms, physics_ms, nav_ms, scene, frame_functions, Array());

		const uint64_t elapsed_usec = now_usec >= g_capture.start_usec ? (now_usec - g_capture.start_usec) : 0;
		const bool done = elapsed_usec >= uint64_t(g_capture.duration_ms) * 1000ULL;
		if (done) {
			_finalize_capture_locked(g_capture);
			if (EngineDebugger::is_active() && EngineDebugger::get_singleton()) {
				push_progress_id = g_capture.capture_id;
				push_progress_json = JSON::stringify(g_capture.finalized_result);
				push_is_final = true;
			}
		} else if (EngineDebugger::is_active() && EngineDebugger::get_singleton() && (now_usec - g_capture.last_progress_push_usec) >= 250000ULL) {
			g_capture.last_progress_push_usec = now_usec;
			Dictionary partial = _build_capture_summary_locked(g_capture, false);
			push_progress_id = g_capture.capture_id;
			push_progress_json = JSON::stringify(partial);
			push_is_final = false;
		}
	}

	if (!push_progress_id.is_empty() && EngineDebugger::is_active() && EngineDebugger::get_singleton()) {
		Array msg;
		msg.push_back(push_progress_id);
		msg.push_back(push_progress_json);
		msg.push_back(push_is_final);
		EngineDebugger::get_singleton()->send_message("justamcp:perf_progress", msg);
	}
}

Dictionary JustAMCPPerfCollector::get_input_latency_snapshot() {
	MutexLock lock(g_perf_mutex);
	Dictionary out;
	if (g_input_latency_count == 0) {
		out["available"] = false;
		out["sample_count"] = 0;
		out["reason"] = "no_input_events_observed";
		return out;
	}
	Vector<double> samples;
	samples.resize(g_input_latency_count);
	double sum = 0.0;
	double max_ms = 0.0;
	for (int i = 0; i < g_input_latency_count; i++) {
		const double v = g_input_latency_ring[i];
		samples.write[i] = v;
		sum += v;
		if (v > max_ms) {
			max_ms = v;
		}
	}
	samples.sort();
	out["available"] = true;
	out["unit"] = "ms";
	out["sample_count"] = g_input_latency_count;
	out["last_ms"] = g_input_latency_last_ms;
	out["avg_ms"] = sum / double(g_input_latency_count);
	out["p95_ms"] = _exact_percentile(samples, 95.0);
	out["max_ms"] = max_ms;
	return out;
}

Dictionary JustAMCPPerfCollector::get_feel_metrics_snapshot() {
	Dictionary metrics;
	Performance *perf = Performance::get_singleton();
	const Dictionary latency = get_input_latency_snapshot();
	const bool lat_ok = bool(latency.get("available", false));

	metrics["measured_process"] = current_process_role();
	metrics["headless"] = is_headless();
	if (!perf) {
		metrics["available"] = false;
		metrics["frame_ms"] = Variant();
		metrics["physics_frame_ms"] = Variant();
		metrics["input_latency_available"] = lat_ok;
		if (lat_ok) {
			metrics["input_latency_ms"] = latency.get("last_ms", 0.0);
			metrics["input_latency_avg_ms"] = latency.get("avg_ms", 0.0);
			metrics["input_latency_p95_ms"] = latency.get("p95_ms", 0.0);
			metrics["input_latency_max_ms"] = latency.get("max_ms", 0.0);
			metrics["input_latency_samples"] = latency.get("sample_count", 0);
		} else {
			metrics["input_latency_reason"] = latency.get("reason", "no_input_events_observed");
		}
		return metrics;
	}

	const double process_ms = perf->get_monitor(Performance::TIME_PROCESS) * 1000.0;
	const double physics_ms = perf->get_monitor(Performance::TIME_PHYSICS_PROCESS) * 1000.0;
	double full_frame_ms = process_ms;
	{
		MutexLock lock(g_perf_mutex);
		if (g_last_frame_ms > 0.0) {
			full_frame_ms = g_last_frame_ms;
		}
	}

	metrics["available"] = true;
	metrics["frame_ms"] = full_frame_ms;
	metrics["process_ms"] = process_ms;
	metrics["physics_frame_ms"] = physics_ms;
	metrics["fps"] = perf->get_monitor(Performance::TIME_FPS);
	metrics["input_latency_available"] = lat_ok;
	if (lat_ok) {
		metrics["input_latency_ms"] = latency.get("last_ms", 0.0);
		metrics["input_latency_avg_ms"] = latency.get("avg_ms", 0.0);
		metrics["input_latency_p95_ms"] = latency.get("p95_ms", 0.0);
		metrics["input_latency_max_ms"] = latency.get("max_ms", 0.0);
		metrics["input_latency_samples"] = latency.get("sample_count", 0);
	} else {
		metrics["input_latency_reason"] = latency.get("reason", "no_input_events_observed");
	}
	return metrics;
}

Dictionary JustAMCPPerfCollector::build_performance_monitors_snapshot(const Dictionary &p_params) {
	Dictionary monitors;
	Performance *perf = Performance::get_singleton();
	const bool headless = is_headless();

	double last_frame_ms = 0.0;
	double last_process_ms = 0.0;
	double last_physics_ms = 0.0;
	{
		MutexLock lock(g_perf_mutex);
		last_frame_ms = g_last_frame_ms;
		last_process_ms = g_last_process_ms;
		last_physics_ms = g_last_physics_ms;
	}

	if (perf) {
		const double process_ms = perf->get_monitor(Performance::TIME_PROCESS) * 1000.0;
		const double full_frame_ms = last_frame_ms > 0.0 ? last_frame_ms : process_ms;

		monitors["fps"] = perf->get_monitor(Performance::TIME_FPS);
		monitors["frame_time_msec"] = process_ms;
		monitors["full_frame_time_msec"] = full_frame_ms;
		monitors["physics_frame_time_msec"] = perf->get_monitor(Performance::TIME_PHYSICS_PROCESS) * 1000.0;
		monitors["navigation_process_msec"] = perf->get_monitor(Performance::TIME_NAVIGATION_PROCESS) * 1000.0;

		monitors["memory_static"] = perf->get_monitor(Performance::MEMORY_STATIC);
		monitors["memory_static_max"] = perf->get_monitor(Performance::MEMORY_STATIC_MAX);

		monitors["object_count"] = perf->get_monitor(Performance::OBJECT_COUNT);
		monitors["object_resource_count"] = perf->get_monitor(Performance::OBJECT_RESOURCE_COUNT);
		monitors["object_node_count"] = perf->get_monitor(Performance::OBJECT_NODE_COUNT);
		monitors["object_orphan_node_count"] = perf->get_monitor(Performance::OBJECT_ORPHAN_NODE_COUNT);

		if (!headless && RenderingServer::get_singleton()) {
			monitors["render_total_objects_in_frame"] = perf->get_monitor(Performance::RENDER_TOTAL_OBJECTS_IN_FRAME);
			monitors["render_total_primitives_in_frame"] = perf->get_monitor(Performance::RENDER_TOTAL_PRIMITIVES_IN_FRAME);
			monitors["render_total_draw_calls_in_frame"] = perf->get_monitor(Performance::RENDER_TOTAL_DRAW_CALLS_IN_FRAME);
			monitors["render_video_mem_used"] = perf->get_monitor(Performance::RENDER_VIDEO_MEM_USED);
		}

#ifndef PHYSICS_2D_DISABLED
		if (PhysicsServer2D::get_singleton()) {
			monitors["physics_2d_active_objects"] = perf->get_monitor(Performance::PHYSICS_2D_ACTIVE_OBJECTS);
			monitors["physics_2d_collision_pairs"] = perf->get_monitor(Performance::PHYSICS_2D_COLLISION_PAIRS);
			monitors["physics_2d_island_count"] = perf->get_monitor(Performance::PHYSICS_2D_ISLAND_COUNT);
		}
#endif

#ifndef PHYSICS_3D_DISABLED
		if (PhysicsServer3D::get_singleton()) {
			monitors["physics_3d_active_objects"] = perf->get_monitor(Performance::PHYSICS_3D_ACTIVE_OBJECTS);
			monitors["physics_3d_collision_pairs"] = perf->get_monitor(Performance::PHYSICS_3D_COLLISION_PAIRS);
			monitors["physics_3d_island_count"] = perf->get_monitor(Performance::PHYSICS_3D_ISLAND_COUNT);
		}
#endif

#ifndef NAVIGATION_3D_DISABLED
		if (NavigationServer3D::get_singleton()) {
			monitors["navigation_active_maps"] = perf->get_monitor(Performance::NAVIGATION_ACTIVE_MAPS);
			monitors["navigation_region_count"] = perf->get_monitor(Performance::NAVIGATION_REGION_COUNT);
			monitors["navigation_agent_count"] = perf->get_monitor(Performance::NAVIGATION_AGENT_COUNT);
		}
#endif
	} else {
		monitors["fps"] = Engine::get_singleton() ? Engine::get_singleton()->get_frames_per_second() : 0.0;
		monitors["frame_time_msec"] = last_process_ms;
		monitors["full_frame_time_msec"] = last_frame_ms > 0.0 ? last_frame_ms : last_process_ms;
		monitors["physics_frame_time_msec"] = last_physics_ms;
		monitors["navigation_process_msec"] = 0.0;

		monitors["memory_static"] = double(Memory::get_mem_usage());
		monitors["memory_static_max"] = double(Memory::get_mem_max_usage());

		monitors["object_count"] = double(ObjectDB::get_object_count());
		monitors["object_resource_count"] = double(ResourceCache::get_cached_resource_count());
		monitors["object_node_count"] = 0.0;
#ifdef DEBUG_ENABLED
		monitors["object_orphan_node_count"] = double(Node::total_node_count.get());
#else
		monitors["object_orphan_node_count"] = 0.0;
#endif
	}

	const String category = p_params.has("category") ? String(p_params["category"]) : String();
	Dictionary out;
	out["ok"] = true;
	out["measured_process"] = current_process_role();
	out["headless"] = headless;
	out["scene"] = current_scene_path();
	out["vsync_mode"] = _vsync_mode_string();
	out["max_fps"] = Engine::get_singleton() ? Engine::get_singleton()->get_max_fps() : 0;
	out["input_latency"] = get_input_latency_snapshot();

	if (!category.is_empty()) {
		Dictionary filtered;
		Array keys = monitors.keys();
		for (int i = 0; i < keys.size(); i++) {
			const String key = keys[i];
			if (key.begins_with(category)) {
				filtered[key] = monitors[key];
			}
		}
		out["monitors"] = filtered;
		out["category"] = category;
		return out;
	}

	out["monitors"] = monitors;
	return out;
}

static Dictionary _start_capture_common(const Dictionary &p_params, bool p_profiler_only) {
	int duration_ms = 0;
	if (p_params.has("duration_ms")) {
		duration_ms = int(p_params["duration_ms"]);
	} else if (p_params.has("duration_sec")) {
		duration_ms = int(double(p_params["duration_sec"]) * 1000.0);
	} else if (p_params.has("duration_s")) {
		duration_ms = int(double(p_params["duration_s"]) * 1000.0);
	} else if (p_params.has("seconds")) {
		duration_ms = int(double(p_params["seconds"]) * 1000.0);
	}

	Vector<ScheduledInput> inputs;
	int max_input_end_ms = 0;
	if (p_params.has("inputs") && p_params["inputs"].get_type() == Variant::ARRAY) {
		Array raw = p_params["inputs"];
		const int cap = MIN(raw.size(), 128);
		for (int i = 0; i < cap; i++) {
			if (raw[i].get_type() != Variant::DICTIONARY) {
				continue;
			}
			Dictionary d = raw[i];
			ScheduledInput si;
			si.payload = d.duplicate();
			si.at_ms = CLAMP(int(d.get("at_ms", 0)), 0, 30000);
			si.hold_ms = CLAMP(int(d.get("hold_ms", 0)), 0, 30000);
			max_input_end_ms = MAX(max_input_end_ms, si.at_ms + si.hold_ms);
			inputs.push_back(si);
		}
	}

	if (duration_ms <= 0) {
		if (max_input_end_ms > 0) {
			duration_ms = max_input_end_ms + 500;
		} else {
			duration_ms = p_profiler_only ? 2000 : 3000;
		}
	}
	duration_ms = CLAMP(duration_ms, 50, 30000);

	const double hitch_threshold_ms = CLAMP(double(p_params.get("hitch_threshold_ms", 50.0)), 1.0, 10000.0);
	const double budget_ms = CLAMP(double(p_params.get("budget_ms", 16.6667)), 1.0, 1000.0);
	const bool profile_scripts = p_profiler_only ? true : bool(p_params.get("profile_scripts", true));
	const bool include_native = bool(p_params.get("include_native", false));
	const int top_frames = CLAMP(int(p_params.get("top_frames", 5)), 1, 20);
	const int top_functions = CLAMP(int(p_params.get("top_functions", p_params.get("limit", 15))), 1, 100);

	String capture_id = String(p_params.get("capture_id", p_params.get("label", ""))).strip_edges();

	bool start_profiler_now = false;
	{
		MutexLock lock(g_perf_mutex);
		// Stop any stale active capture cleanly first.
		if (g_capture.active && !g_capture.finished) {
			_finalize_capture_locked(g_capture);
		}
		g_capture = CaptureState();
		g_capture_seq++;
		if (capture_id.is_empty()) {
			capture_id = vformat("cap_%d_%d", int64_t(_now_unix()), int64_t(g_capture_seq));
		}
		g_capture.active = true;
		g_capture.finished = false;
		g_capture.profiler_only = p_profiler_only;
		g_capture.profile_scripts = profile_scripts;
		g_capture.include_native = include_native;
		g_capture.capture_id = capture_id;
		g_capture.start_unix = _now_unix();
		g_capture.start_usec = _now_usec();
		g_capture.last_frame_end_usec = 0;
		g_capture.last_progress_push_usec = g_capture.start_usec;
		g_capture.duration_ms = duration_ms;
		g_capture.hitch_threshold_ms = hitch_threshold_ms;
		g_capture.budget_ms = budget_ms;
		g_capture.top_frames_limit = top_frames;
		g_capture.top_functions_limit = top_functions;
		g_capture.primary_scene = JustAMCPPerfCollector::current_scene_path();
		g_capture.error_start_index = _current_runtime_error_index();
		g_capture.scheduled_inputs = inputs;

		if (profile_scripts) {
			start_profiler_now = true;
			g_capture.script_profiling_started = true;
		}
		g_capture_active.store(true, std::memory_order_release);
	}

	if (start_profiler_now) {
		_start_script_profiling(include_native);
	}

	Dictionary ret;
	ret["ok"] = true;
	ret["started"] = true;
	ret["capture_id"] = capture_id;
	ret["duration_ms"] = duration_ms;
	ret["measured_process"] = JustAMCPPerfCollector::current_process_role();
	ret["headless"] = JustAMCPPerfCollector::is_headless();
	return ret;
}

Dictionary JustAMCPPerfCollector::start_perf_capture(const Dictionary &p_params) {
	return _start_capture_common(p_params, false);
}

Dictionary JustAMCPPerfCollector::poll_perf_capture(const Dictionary &p_params) {
	(void)p_params;
	MutexLock lock(g_perf_mutex);
	if (g_capture.finished) {
		return g_capture.finalized_result.duplicate(true);
	}
	if (!g_capture.active) {
		Dictionary ret;
		ret["ok"] = false;
		ret["finished"] = true;
		ret["error"] = "No performance capture is active.";
		return ret;
	}
	// Check if duration already elapsed even if no frame ran recently.
	const uint64_t now_usec = _now_usec();
	if (now_usec >= g_capture.start_usec && (now_usec - g_capture.start_usec) >= uint64_t(g_capture.duration_ms) * 1000ULL) {
		_finalize_capture_locked(g_capture);
		return g_capture.finalized_result.duplicate(true);
	}
	return _build_capture_summary_locked(g_capture, false);
}

Dictionary JustAMCPPerfCollector::stop_perf_capture(const Dictionary &p_params) {
	(void)p_params;
	MutexLock lock(g_perf_mutex);
	if (g_capture.active && !g_capture.finished) {
		_finalize_capture_locked(g_capture);
	}
	if (g_capture.finished) {
		return g_capture.finalized_result.duplicate(true);
	}
	Dictionary ret;
	ret["ok"] = false;
	ret["error"] = "No performance capture has been recorded.";
	return ret;
}

Dictionary JustAMCPPerfCollector::start_profiler_capture(const Dictionary &p_params) {
	return _start_capture_common(p_params, true);
}

Dictionary JustAMCPPerfCollector::poll_profiler_capture(const Dictionary &p_params) {
	return poll_perf_capture(p_params);
}

Dictionary JustAMCPPerfCollector::stop_profiler_capture(const Dictionary &p_params) {
	return stop_perf_capture(p_params);
}

static Dictionary _metric_delta(double p_before, double p_after) {
	Dictionary d;
	const double delta = p_after - p_before;
	d["before"] = p_before;
	d["after"] = p_after;
	d["delta"] = delta;
	if (std::fabs(p_before) > 1e-9) {
		d["delta_pct"] = (delta / p_before) * 100.0;
	} else {
		d["delta_pct"] = std::fabs(p_after) > 1e-9 ? 100.0 : 0.0;
	}
	return d;
}

static double _extract_capture_metric(const Dictionary &p_cap, const String &p_top_key, const String &p_window_key) {
	if (p_cap.has(p_top_key)) {
		return double(p_cap[p_top_key]);
	}
	if (p_cap.has("frame_time") && p_cap["frame_time"].get_type() == Variant::DICTIONARY) {
		Dictionary ft = p_cap["frame_time"];
		if (ft.has(p_window_key)) {
			return double(ft[p_window_key]);
		}
	}
	return 0.0;
}

Dictionary JustAMCPPerfCollector::compare_captures(const Dictionary &p_before, const Dictionary &p_after) {
	const int before_frames = int(p_before.get("frame_count", 0));
	const int after_frames = int(p_after.get("frame_count", 0));

	const double b_p50 = _extract_capture_metric(p_before, "p50_ms", "p50");
	const double a_p50 = _extract_capture_metric(p_after, "p50_ms", "p50");
	const double b_p95 = _extract_capture_metric(p_before, "p95_ms", "p95");
	const double a_p95 = _extract_capture_metric(p_after, "p95_ms", "p95");
	const double b_p99 = _extract_capture_metric(p_before, "p99_ms", "p99");
	const double a_p99 = _extract_capture_metric(p_after, "p99_ms", "p99");
	const double b_max = _extract_capture_metric(p_before, "max_ms", "max");
	const double a_max = _extract_capture_metric(p_after, "max_ms", "max");
	const double b_avg = _extract_capture_metric(p_before, "avg_ms", "avg");
	const double a_avg = _extract_capture_metric(p_after, "avg_ms", "avg");
	const double b_min = _extract_capture_metric(p_before, "min_ms", "min");
	const double a_min = _extract_capture_metric(p_after, "min_ms", "min");

	const double b_hitches = double(p_before.get("hitch_count", 0));
	const double a_hitches = double(p_after.get("hitch_count", 0));

	const Dictionary b_ft = p_before.get("frame_time", Dictionary());
	const Dictionary a_ft = p_after.get("frame_time", Dictionary());
	const double b_h50 = double(b_ft.get("hitches_50ms", 0));
	const double a_h50 = double(a_ft.get("hitches_50ms", 0));
	const double b_h100 = double(b_ft.get("hitches_100ms", 0));
	const double a_h100 = double(a_ft.get("hitches_100ms", 0));
	const double b_h500 = double(b_ft.get("hitches_500ms", 0));
	const double a_h500 = double(a_ft.get("hitches_500ms", 0));
	const double b_over = double(b_ft.get("over_budget_ratio", 0.0));
	const double a_over = double(a_ft.get("over_budget_ratio", 0.0));

	Dictionary frame_time_cmp;
	frame_time_cmp["unit"] = "ms";
	frame_time_cmp["p50_ms"] = _metric_delta(b_p50, a_p50);
	frame_time_cmp["p95_ms"] = _metric_delta(b_p95, a_p95);
	frame_time_cmp["p99_ms"] = _metric_delta(b_p99, a_p99);
	frame_time_cmp["max_ms"] = _metric_delta(b_max, a_max);
	frame_time_cmp["avg_ms"] = _metric_delta(b_avg, a_avg);
	frame_time_cmp["min_ms"] = _metric_delta(b_min, a_min);
	frame_time_cmp["over_budget_ratio"] = _metric_delta(b_over, a_over);

	Dictionary hitches_cmp;
	hitches_cmp["hitch_count"] = _metric_delta(b_hitches, a_hitches);
	hitches_cmp["hitches_50ms"] = _metric_delta(b_h50, a_h50);
	hitches_cmp["hitches_100ms"] = _metric_delta(b_h100, a_h100);
	hitches_cmp["hitches_500ms"] = _metric_delta(b_h500, a_h500);

	Dictionary mem_cmp;
	const Dictionary b_mem = p_before.get("memory", Dictionary());
	const Dictionary a_mem = p_after.get("memory", Dictionary());
	mem_cmp["static_bytes"] = _metric_delta(double(b_mem.get("static_bytes", 0.0)), double(a_mem.get("static_bytes", 0.0)));
	mem_cmp["orphan_nodes"] = _metric_delta(double(b_mem.get("orphan_nodes", 0.0)), double(a_mem.get("orphan_nodes", 0.0)));

	// Determine verdict using #211's 10% clear-change threshold and minimum sample count.
	String verdict = "no_clear_change";
	if (before_frames < 5 || after_frames < 5) {
		verdict = "not_enough_data";
	} else {
		const double p95_pct = b_p95 > 1e-9 ? ((a_p95 - b_p95) / b_p95) * 100.0 : 0.0;
		const double max_pct = b_max > 1e-9 ? ((a_max - b_max) / b_max) * 100.0 : 0.0;
		const bool p95_improved = p95_pct <= -10.0;
		const bool p95_regressed = p95_pct >= 10.0;
		const bool max_improved = max_pct <= -10.0;
		const bool max_regressed = max_pct >= 10.0;
		const bool hitches_improved = b_hitches > 0.0 && a_hitches < b_hitches;
		const bool hitches_regressed = a_hitches > b_hitches;

		if (p95_regressed || (max_regressed && !p95_improved) || (hitches_regressed && !p95_improved && !max_improved)) {
			verdict = "regressed";
		} else if (p95_improved || max_improved || hitches_improved) {
			verdict = "improved";
		}
	}

	const String b_proc = String(p_before.get("measured_process", "unknown"));
	const String a_proc = String(p_after.get("measured_process", "unknown"));
	Dictionary proc_info;
	proc_info["before"] = b_proc;
	proc_info["after"] = a_proc;
	proc_info["match"] = (b_proc == a_proc);

	Dictionary sample_sizes;
	sample_sizes["before_frames"] = before_frames;
	sample_sizes["after_frames"] = after_frames;

	Dictionary deltas;
	deltas["p50_ms"] = a_p50 - b_p50;
	deltas["p95_ms"] = a_p95 - b_p95;
	deltas["p99_ms"] = a_p99 - b_p99;
	deltas["max_ms"] = a_max - b_max;
	deltas["avg_ms"] = a_avg - b_avg;
	deltas["hitch_count"] = int(a_hitches) - int(b_hitches);

	Dictionary res;
	res["ok"] = true;
	res["before_id"] = p_before.get("capture_id", "");
	res["after_id"] = p_after.get("capture_id", "");
	res["measured_process"] = proc_info;
	res["same_process"] = bool(proc_info["match"]);
	res["sample_sizes"] = sample_sizes;
	res["deltas"] = deltas;
	res["frame_time"] = frame_time_cmp;
	res["hitches"] = hitches_cmp;
	res["memory"] = mem_cmp;
	res["verdict"] = verdict;
	if (!bool(proc_info["match"])) {
		res["warning"] = vformat("Measured processes differ (before='%s', after='%s'); comparison may not be apples-to-apples.", b_proc, a_proc);
	}
	res["summary"] = vformat("verdict=%s p50: %.2f->%.2fms p95: %.2f->%.2fms max: %.2f->%.2fms hitches: %d->%d",
			verdict, b_p50, a_p50, b_p95, a_p95, b_max, a_max, int(b_hitches), int(a_hitches));
	return res;
}

Dictionary JustAMCPPerfCollector::execute_runtime_perf_command(const String &p_command, const Dictionary &p_params) {
	if (p_command == "performance" || p_command == "get_performance_monitors" || p_command == "blazium_performance" || p_command == "get_performance_metrics") {
		return build_performance_monitors_snapshot(p_params);
	}
	if (p_command == "feel_metrics" || p_command == "runtime_feel_metrics") {
		Dictionary out;
		out["ok"] = true;
		out["measured_process"] = current_process_role();
		out["metrics"] = get_feel_metrics_snapshot();
		return out;
	}
	if (p_command == "perf_capture_start") {
		return start_perf_capture(p_params);
	}
	if (p_command == "perf_capture_poll") {
		return poll_perf_capture(p_params);
	}
	if (p_command == "perf_capture_stop") {
		return stop_perf_capture(p_params);
	}
	if (p_command == "profiler_capture_start") {
		return start_profiler_capture(p_params);
	}
	if (p_command == "profiler_capture_poll") {
		return poll_profiler_capture(p_params);
	}
	if (p_command == "profiler_capture_stop") {
		return stop_profiler_capture(p_params);
	}
	Dictionary err;
	err["ok"] = false;
	err["error"] = "Unknown perf command: " + p_command;
	return err;
}

void JustAMCPPerfCollector::record_crash_service_response(const String &p_id, bool p_ok, int p_status_code, const String &p_message) {
	MutexLock lock(g_telemetry_resp_mutex);
	g_last_crash_response.clear();
	g_last_crash_response["attempted"] = true;
	g_last_crash_response["ok"] = p_ok;
	g_last_crash_response["report_id"] = p_id;
	g_last_crash_response["status_code"] = p_status_code;
	g_last_crash_response["message"] = p_message;
	g_last_crash_response["timestamp"] = _now_unix();
}

void JustAMCPPerfCollector::record_analytics_service_response(bool p_ok, int p_sent_count, const String &p_message) {
	MutexLock lock(g_telemetry_resp_mutex);
	g_last_analytics_response.clear();
	g_last_analytics_response["attempted"] = true;
	g_last_analytics_response["ok"] = p_ok;
	g_last_analytics_response["sent_count"] = p_sent_count;
	g_last_analytics_response["message"] = p_message;
	g_last_analytics_response["timestamp"] = _now_unix();
}

Dictionary JustAMCPPerfCollector::get_last_crash_service_response() {
	MutexLock lock(g_telemetry_resp_mutex);
	if (g_last_crash_response.is_empty()) {
		Dictionary none;
		none["attempted"] = false;
		return none;
	}
	return g_last_crash_response.duplicate();
}

Dictionary JustAMCPPerfCollector::get_last_analytics_service_response() {
	MutexLock lock(g_telemetry_resp_mutex);
	if (g_last_analytics_response.is_empty()) {
		Dictionary none;
		none["attempted"] = false;
		return none;
	}
	return g_last_analytics_response.duplicate();
}

#ifdef TESTS_ENABLED
void JustAMCPPerfCollector::test_reset() {
	{
		MutexLock lock(g_perf_mutex);
		if (g_capture.script_profiling_started) {
			_stop_script_profiling();
		}
		g_capture = CaptureState();
		g_capture_active.store(false, std::memory_order_release);
		g_pending_input_usec.store(0, std::memory_order_release);
		g_last_seen_input_usec.store(0, std::memory_order_release);
		g_last_frame_ms = 0.0;
		g_last_process_ms = 0.0;
		g_last_physics_ms = 0.0;
		g_input_latency_count = 0;
		g_input_latency_next = 0;
		g_input_latency_last_ms = 0.0;
		for (int i = 0; i < k_input_latency_ring_cap; i++) {
			g_input_latency_ring[i] = 0.0;
		}
	}
	{
		MutexLock lock(g_telemetry_resp_mutex);
		g_last_crash_response.clear();
		g_last_analytics_response.clear();
	}
	g_test_headless_override = -1;
	g_test_process_role_override = String();
}

void JustAMCPPerfCollector::test_set_headless_override(int p_mode) {
	g_test_headless_override = p_mode;
}

void JustAMCPPerfCollector::test_set_process_role_override(const String &p_role) {
	g_test_process_role_override = p_role;
}

void JustAMCPPerfCollector::test_record_synthetic_frame(double p_frame_ms, double p_process_ms, double p_physics_ms, const String &p_scene, const Array &p_script_functions, const Array &p_errors) {
	MutexLock lock(g_perf_mutex);
	g_last_frame_ms = p_frame_ms;
	g_last_process_ms = p_process_ms;
	g_last_physics_ms = p_physics_ms;
	if (!g_capture.active || g_capture.finished) {
		return;
	}
	_record_frame_into_capture_locked(g_capture, p_frame_ms, p_process_ms, p_physics_ms, 0.0, p_scene, p_script_functions, p_errors);
}
#endif
