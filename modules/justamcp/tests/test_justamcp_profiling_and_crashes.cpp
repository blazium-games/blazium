/**************************************************************************/
/*  test_justamcp_profiling_and_crashes.cpp                               */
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

#if defined(TESTS_ENABLED) && defined(TOOLS_ENABLED)

#include "../justamcp_perf_collector.h"
#include "../tools/justamcp_agent_gap_tools.h"
#include "../tools/justamcp_profiling_tools.h"
#include "../tools/justamcp_prompt_executor.h"
#include "../tools/justamcp_readonly_tools.h"
#include "../tools/justamcp_tool_executor.h"

#include "core/debugger/engine_debugger.h"
#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "core/io/json.h"
#include "core/object/script_language.h"
#include "core/os/os.h"
#include "tests/test_macros.h"

#include "modules/modules_enabled.gen.h"

#ifdef MODULE_GDSCRIPT_ENABLED
#include "modules/gdscript/gdscript.h"
#endif

namespace {

struct MockGameTransportState {
	bool running = true;
	bool headless = false;
	bool close_mid_capture = false;
	bool provide_partial_on_close = false;
	double game_fps = 120.0;
	double game_frame_ms = 8.33;
	int game_draw_calls = 42;
	String game_scene = "res://levels/arena.tscn";
	String last_command;
	Dictionary partial_progress;
	Dictionary prebuilt_capture_reply;
	int poll_calls = 0;
};

static bool _mock_is_running(void *p_userdata) {
	MockGameTransportState *st = static_cast<MockGameTransportState *>(p_userdata);
	return st && st->running;
}

static Dictionary _mock_progress(const String &p_capture_id, void *p_userdata) {
	(void)p_capture_id;
	MockGameTransportState *st = static_cast<MockGameTransportState *>(p_userdata);
	if (!st || !st->provide_partial_on_close || st->partial_progress.is_empty()) {
		return Dictionary();
	}
	Dictionary entry;
	entry["capture_id"] = p_capture_id;
	entry["partial"] = st->partial_progress.duplicate(true);
	entry["is_final"] = false;
	return entry;
}

static bool _mock_send_cmd(const String &p_command, const Dictionary &p_params, int p_timeout_ms, Dictionary &r_reply, String &r_error, bool *r_disconnected, void *p_userdata) {
	(void)p_timeout_ms;
	MockGameTransportState *st = static_cast<MockGameTransportState *>(p_userdata);
	if (!st || !st->running) {
		if (r_disconnected) {
			*r_disconnected = true;
		}
		r_error = "No active game debug session.";
		return false;
	}
	st->last_command = p_command;

	if (p_command == "performance") {
		Dictionary monitors;
		monitors["fps"] = st->game_fps;
		monitors["frame_time_msec"] = st->game_frame_ms;
		monitors["physics_frame_time_msec"] = 2.1;
		monitors["navigation_process_msec"] = 0.2;
		monitors["memory_static"] = 64.0 * 1024.0 * 1024.0;
		monitors["memory_static_max"] = 96.0 * 1024.0 * 1024.0;
		monitors["object_count"] = 512;
		monitors["object_resource_count"] = 64;
		monitors["object_node_count"] = 180;
		monitors["object_orphan_node_count"] = 0;
		monitors["render_total_objects_in_frame"] = 120;
		monitors["render_total_primitives_in_frame"] = 24000;
		monitors["render_total_draw_calls_in_frame"] = st->game_draw_calls;
		monitors["render_video_mem_used"] = 128.0 * 1024.0 * 1024.0;

		r_reply["ok"] = true;
		r_reply["measured_process"] = "game";
		r_reply["headless"] = st->headless;
		r_reply["scene"] = st->game_scene;
		r_reply["monitors"] = monitors;
		return true;
	}

	if (p_command == "feel_metrics") {
		r_reply = JustAMCPPerfCollector::execute_runtime_perf_command("feel_metrics", p_params);
		r_reply["measured_process"] = "game";
		return true;
	}

	if (p_command == "perf_capture_start" || p_command == "profiler_capture_start") {
		if (!st->prebuilt_capture_reply.is_empty()) {
			r_reply = st->prebuilt_capture_reply.duplicate(true);
			r_reply["ok"] = true;
			r_reply["finished"] = true;
			return true;
		}
		if (st->close_mid_capture) {
			r_reply["ok"] = true;
			r_reply["capture_id"] = "cap_mid_close_1";
			r_reply["finished"] = false;
			r_reply["measured_process"] = "game";
			return true;
		}
		r_reply = JustAMCPPerfCollector::execute_runtime_perf_command(p_command, p_params);
		return true;
	}

	if (p_command == "perf_capture_poll" || p_command == "perf_capture_stop" || p_command == "profiler_capture_poll" || p_command == "profiler_capture_stop") {
		st->poll_calls++;
		if (st->close_mid_capture) {
			st->running = false;
			if (r_disconnected) {
				*r_disconnected = true;
			}
			r_error = "Running game closed mid-capture.";
			return false;
		}
		r_reply = JustAMCPPerfCollector::execute_runtime_perf_command(p_command, p_params);
		return true;
	}

	r_error = "Unknown mock command: " + p_command;
	return false;
}

static void _write_file_string(const String &p_path, const String &p_content) {
	Ref<FileAccess> f = FileAccess::open(p_path, FileAccess::WRITE);
	REQUIRE(f.is_valid());
	f->store_string(p_content);
}

static void _remove_dir_files(const String &p_dir) {
	Ref<DirAccess> d = DirAccess::open(p_dir);
	if (d.is_null()) {
		return;
	}
	d->list_dir_begin();
	String name = d->get_next();
	while (!name.is_empty()) {
		if (name != "." && name != ".." && !d->current_is_dir()) {
			d->remove(name);
		}
		name = d->get_next();
	}
	d->list_dir_end();
	Ref<DirAccess> parent = DirAccess::open(p_dir.get_base_dir());
	if (parent.is_valid()) {
		parent->remove(p_dir.get_file());
	}
}

struct ScopedProfilingTestReset {
	ScopedProfilingTestReset() {
		JustAMCPPerfCollector::test_reset();
		JustAMCPProfilingTools::test_clear_overrides();
		JustAMCPProfilingTools::test_clear_capture_history();
	}
	~ScopedProfilingTestReset() {
		JustAMCPPerfCollector::test_reset();
		JustAMCPProfilingTools::test_clear_overrides();
		JustAMCPProfilingTools::test_clear_capture_history();
	}
};

} // namespace

void test_justamcp_unknown_profiling_tool_returns_error() {
	ScopedProfilingTestReset reset;
	JustAMCPProfilingTools tools;
	Dictionary res = tools.execute_tool("definitely_not_a_profiling_tool", Dictionary());
	CHECK(!res.is_empty());
	CHECK(res.has("ok"));
	CHECK(!bool(res.get("ok", true)));
	CHECK(res.has("error"));
	Dictionary err = res.get("error", Dictionary());
	CHECK(int(err.get("code", 0)) == -32601);
	CHECK(String(err.get("message", "")).contains("Method not found"));
}

void test_justamcp_performance_monitors_target_game_vs_editor() {
	ScopedProfilingTestReset reset;
	MockGameTransportState state;
	state.running = true;
	state.game_fps = 120.0;
	state.game_frame_ms = 8.33;
	state.game_draw_calls = 42;
	JustAMCPProfilingTools::test_set_game_transport(&_mock_is_running, &_mock_send_cmd, &_mock_progress, &state);

	JustAMCPProfilingTools tools;

	// Default while game runs -> targets running game process.
	Dictionary game_res = tools.execute_tool("get_performance_monitors", Dictionary());
	CHECK(bool(game_res.get("ok", false)));
	CHECK(String(game_res.get("target", "")) == "game");
	CHECK(String(game_res.get("measured_process", "")) == "game");
	CHECK(state.last_command == "performance");
	Dictionary game_monitors = game_res.get("monitors", Dictionary());
	CHECK(double(game_monitors.get("fps", 0.0)) == doctest::Approx(120.0));
	CHECK(int(game_monitors.get("render_total_draw_calls_in_frame", 0)) == 42);

	// Explicit target="editor" -> reads editor process, never forwards to game.
	state.last_command = String();
	Dictionary ed_args;
	ed_args["target"] = "editor";
	Dictionary ed_res = tools.execute_tool("get_performance_monitors", ed_args);
	CHECK(bool(ed_res.get("ok", false)));
	CHECK(String(ed_res.get("target", "")) == "editor");
	CHECK(String(ed_res.get("measured_process", "")) == "editor");
	CHECK(state.last_command.is_empty());

	// get_editor_performance defaults to editor even while a game runs.
	Dictionary ed_perf = tools.execute_tool("get_editor_performance", Dictionary());
	CHECK(bool(ed_perf.get("ok", false)));
	CHECK(String(ed_perf.get("measured_process", "")) == "editor");

	// profiling_detect_bottlenecks defaults to game while running and detects game bottlenecks.
	state.game_draw_calls = 2500;
	state.game_fps = 24.0;
	Dictionary bottlenecks = tools.execute_tool("profiling_detect_bottlenecks", Dictionary());
	CHECK(bool(bottlenecks.get("ok", false)));
	CHECK(String(bottlenecks.get("measured_process", "")) == "game");
	CHECK(String(bottlenecks.get("overall_status", "")) == "critical");
	CHECK(int(bottlenecks.get("issue_count", 0)) >= 2);

	// profiling_monitor defaults to game and alerts against game FPS.
	Dictionary mon_args;
	mon_args["fps_min"] = 60.0;
	Dictionary mon = tools.execute_tool("profiling_monitor", mon_args);
	CHECK(bool(mon.get("ok", false)));
	CHECK(String(mon.get("measured_process", "")) == "game");
	CHECK(int(mon.get("alert_count", 0)) >= 1);

	// Invalid target rejected.
	Dictionary bad_args;
	bad_args["target"] = "invalid_target";
	Dictionary bad = tools.execute_tool("get_performance_monitors", bad_args);
	CHECK(!bool(bad.get("ok", true)));
	CHECK(int(Dictionary(bad.get("error", Dictionary())).get("code", 0)) == -32602);

	// When no game runs: target="game" returns a clear error; default falls back to editor with measured_process="editor".
	state.running = false;
	Dictionary game_only;
	game_only["target"] = "game";
	Dictionary no_game = tools.execute_tool("get_performance_monitors", game_only);
	CHECK(!bool(no_game.get("ok", true)));
	Dictionary no_game_err = no_game.get("error", Dictionary());
	CHECK(String(Dictionary(no_game_err.get("data", Dictionary())).get("measured_process", "")) == "none");

	Dictionary default_stopped = tools.execute_tool("get_performance_monitors", Dictionary());
	CHECK(bool(default_stopped.get("ok", false)));
	CHECK(String(default_stopped.get("measured_process", "")) == "editor");
	CHECK(!bool(default_stopped.get("game_running", true)));
}

void test_justamcp_runtime_perf_capture_300ms_freeze_and_isolation() {
	ScopedProfilingTestReset reset;
	JustAMCPPerfCollector::test_set_process_role_override("game");
	JustAMCPPerfCollector::test_set_headless_override(0);

	// Run a real capture inside the simulated game collector with 20 smooth frames + 1 deliberate 300ms freeze.
	Dictionary start_params;
	start_params["duration_ms"] = 5000;
	start_params["hitch_threshold_ms"] = 50.0;
	start_params["budget_ms"] = 16.6667;
	start_params["profile_scripts"] = false;
	start_params["label"] = "freeze_300ms_before";

	Dictionary started = JustAMCPPerfCollector::start_perf_capture(start_params);
	CHECK(bool(started.get("ok", false)));

	for (int i = 0; i < 20; i++) {
		JustAMCPPerfCollector::test_record_synthetic_frame(16.4, 6.2, 1.8, "res://levels/boss_room.tscn");
	}

	Dictionary freeze_fn;
	freeze_fn["signature"] = "res://scripts/boss_ai.gd::42::_process";
	freeze_fn["script"] = "res://scripts/boss_ai.gd";
	freeze_fn["line"] = 42;
	freeze_fn["function"] = "_process";
	freeze_fn["calls"] = 1;
	freeze_fn["self_time_ms"] = 301.5;
	freeze_fn["total_time_ms"] = 302.1;
	Array freeze_fns;
	freeze_fns.push_back(freeze_fn);

	Array freeze_errs;
	freeze_errs.push_back("ResourceLoader: synchronous load stalled on heavy_mesh.tres");

	JustAMCPPerfCollector::test_record_synthetic_frame(305.0, 303.2, 1.8, "res://levels/boss_room.tscn", freeze_fns, freeze_errs);

	Dictionary stopped = JustAMCPPerfCollector::stop_perf_capture(Dictionary());
	CHECK(bool(stopped.get("ok", false)));

	// Forward that exact game capture through JustAMCPProfilingTools::execute_tool("runtime_perf_capture").
	MockGameTransportState state;
	state.running = true;
	state.prebuilt_capture_reply = stopped;
	JustAMCPProfilingTools::test_set_game_transport(&_mock_is_running, &_mock_send_cmd, &_mock_progress, &state);

	// Even if editor process has completely different frame counts / timings, capture must reflect ONLY the game's 21 frames.
	JustAMCPPerfCollector::test_set_process_role_override("editor");
	JustAMCPProfilingTools tools;
	Dictionary cap_args;
	cap_args["duration_sec"] = 1.0;
	Dictionary cap = tools.execute_tool("runtime_perf_capture", cap_args);

	CHECK(bool(cap.get("ok", false)));
	CHECK(String(cap.get("measured_process", "")) == "game");
	CHECK(int(cap.get("frame_count", 0)) == 21);
	CHECK(double(cap.get("p50_ms", 0.0)) == doctest::Approx(16.4).epsilon(0.5));
	CHECK(double(cap.get("max_ms", 0.0)) >= 300.0);

	Array hitches = cap.get("hitches", Array());
	REQUIRE(hitches.size() == 1);
	Dictionary hitch = hitches[0];
	CHECK(double(hitch.get("frame_time_ms", 0.0)) >= 300.0);
	CHECK(String(hitch.get("scene", "")) == "res://levels/boss_room.tscn");
	CHECK(hitch.has("timestamp"));
	CHECK(hitch.has("offset_ms"));

	Array h_fns = hitch.get("script_functions", Array());
	REQUIRE(h_fns.size() == 1);
	CHECK(String(Dictionary(h_fns[0]).get("script", "")) == "res://scripts/boss_ai.gd");
	CHECK(String(Dictionary(h_fns[0]).get("function", "")) == "_process");
	CHECK(int(Dictionary(h_fns[0]).get("line", 0)) == 42);

	Array h_errs = hitch.get("nearby_errors", Array());
	REQUIRE(h_errs.size() == 1);
	CHECK(String(Dictionary(h_errs[0]).get("correlation", "")) == "timing_only");
	CHECK(String(Dictionary(h_errs[0]).get("message", "")).contains("heavy_mesh.tres"));

	// Check #210/#211 metric window & histogram buckets shape.
	Dictionary hist = cap.get("histogram", Dictionary());
	CHECK(int(hist.get("bucket_count", 0)) == 402);
	CHECK(int(hist.get("count", 0)) == 21);
	Array buckets = hist.get("buckets", Array());
	CHECK(buckets.size() >= 2);
	Dictionary win = cap.get("metric_window", Dictionary());
	CHECK(String(win.get("name", "")) == "frame_time");
	CHECK(String(win.get("type", "")) == "distribution");
	CHECK(String(win.get("unit", "")) == "ms");
}

void test_justamcp_runtime_perf_capture_edge_cases() {
	ScopedProfilingTestReset reset;
	MockGameTransportState state;
	JustAMCPProfilingTools::test_set_game_transport(&_mock_is_running, &_mock_send_cmd, &_mock_progress, &state);
	JustAMCPProfilingTools tools;

	// 1) No game running -> clear error, never falls back to editor.
	state.running = false;
	Dictionary no_game = tools.execute_tool("runtime_perf_capture", Dictionary());
	CHECK(!bool(no_game.get("ok", true)));
	CHECK(String(Dictionary(no_game.get("error", Dictionary())).get("message", "")).contains("No running game"));
	CHECK(String(Dictionary(Dictionary(no_game.get("error", Dictionary())).get("data", Dictionary())).get("measured_process", "")) == "none");

	Dictionary no_game_prof = tools.execute_tool("profiler_capture", Dictionary());
	CHECK(!bool(no_game_prof.get("ok", true)));

	// Passing target="editor" explicitly must also refuse editor fallback.
	state.running = true;
	Dictionary ed_target;
	ed_target["target"] = "editor";
	Dictionary refused = tools.execute_tool("runtime_perf_capture", ed_target);
	CHECK(!bool(refused.get("ok", true)));

	// 2) Game closes mid-capture WITH partial progress -> returns partial frames cleanly without hanging.
	state.running = true;
	state.close_mid_capture = true;
	state.provide_partial_on_close = true;
	Dictionary partial;
	partial["capture_id"] = "cap_mid_close_1";
	partial["frame_count"] = 12;
	partial["p50_ms"] = 16.5;
	partial["p95_ms"] = 20.1;
	partial["p99_ms"] = 24.0;
	partial["max_ms"] = 24.0;
	state.partial_progress = partial;

	Dictionary short_args;
	short_args["duration_ms"] = 200;
	const uint64_t t0 = OS::get_singleton()->get_ticks_msec();
	Dictionary partial_res = tools.execute_tool("runtime_perf_capture", short_args);
	const uint64_t elapsed_partial = OS::get_singleton()->get_ticks_msec() - t0;
	CHECK(elapsed_partial < 1500);
	CHECK(bool(partial_res.get("ok", false)));
	CHECK(bool(partial_res.get("partial", false)));
	CHECK(!bool(partial_res.get("completed", true)));
	CHECK(bool(partial_res.get("game_closed_mid_capture", false)));
	CHECK(int(partial_res.get("frame_count", 0)) == 12);
	CHECK(String(partial_res.get("measured_process", "")) == "game");

	// 3) Game closes mid-capture with ZERO collected frames -> returns clear error promptly, never hangs.
	state.running = true;
	state.close_mid_capture = true;
	state.provide_partial_on_close = false;
	state.partial_progress.clear();
	const uint64_t t1 = OS::get_singleton()->get_ticks_msec();
	Dictionary closed_err = tools.execute_tool("runtime_perf_capture", short_args);
	const uint64_t elapsed_err = OS::get_singleton()->get_ticks_msec() - t1;
	CHECK(elapsed_err < 1500);
	CHECK(!bool(closed_err.get("ok", true)));
	CHECK(bool(Dictionary(Dictionary(closed_err.get("error", Dictionary())).get("data", Dictionary())).get("game_closed_mid_capture", false)));

	// 4) Headless game run -> frame times useful, GPU counters flagged unavailable.
	JustAMCPPerfCollector::test_reset();
	JustAMCPPerfCollector::test_set_process_role_override("game");
	JustAMCPPerfCollector::test_set_headless_override(1);
	Dictionary h_start = JustAMCPPerfCollector::start_perf_capture(Dictionary());
	CHECK(bool(h_start.get("ok", false)));
	for (int i = 0; i < 10; i++) {
		JustAMCPPerfCollector::test_record_synthetic_frame(12.0 + double(i) * 0.5, 8.0, 2.0, "res://headless_sim.tscn");
	}
	Dictionary h_stop = JustAMCPPerfCollector::stop_perf_capture(Dictionary());
	CHECK(bool(h_stop.get("ok", false)));
	CHECK(bool(h_stop.get("headless", false)));
	CHECK(!bool(h_stop.get("gpu_counters_available", true)));
	CHECK(h_stop.has("headless_note"));
	CHECK(double(h_stop.get("p50_ms", 0.0)) > 10.0);
}

void test_justamcp_histogram_and_perf_compare() {
	ScopedProfilingTestReset reset;

	// Verify #210/#211 402-bucket log2 histogram boundaries.
	CHECK(JustAMCPMetricHistogram::BUCKET_COUNT == 402);
	CHECK(JustAMCPMetricHistogram::bucket_of(0.0) == 0);
	CHECK(JustAMCPMetricHistogram::bucket_of(0.0005) == 0);
	CHECK(JustAMCPMetricHistogram::bucket_of(1.0) == 80); // 2^(80/8 - 10) = 2^0 = 1.0
	CHECK(JustAMCPMetricHistogram::bucket_of(16.0) == 112); // 2^(112/8 - 10) = 2^4 = 16.0
	CHECK(JustAMCPMetricHistogram::bucket_of(1e15) == JustAMCPMetricHistogram::OVERFLOW_BUCKET);

	JustAMCPMetricHistogram h;
	for (int i = 0; i < 90; i++) {
		h.add_sample(16.0);
	}
	for (int i = 0; i < 10; i++) {
		h.add_sample(64.0);
	}
	CHECK(h.get_count() == 100);
	CHECK(h.percentile(50) <= 17.5);
	CHECK(h.percentile(95) >= 58.0);
	Array wire = h.to_wire_buckets();
	CHECK(wire.size() == 2);

	// Build two captures (before with 300ms hitch, after smooth) and compare via runtime_perf_compare by capture_id.
	MockGameTransportState state;
	state.running = true;
	JustAMCPProfilingTools::test_set_game_transport(&_mock_is_running, &_mock_send_cmd, &_mock_progress, &state);
	JustAMCPProfilingTools tools;

	Dictionary before_cap;
	before_cap["capture_id"] = "cap_before_test";
	before_cap["label"] = "before";
	before_cap["measured_process"] = "game";
	before_cap["frame_count"] = 60;
	before_cap["p50_ms"] = 18.0;
	before_cap["p95_ms"] = 48.0;
	before_cap["p99_ms"] = 120.0;
	before_cap["max_ms"] = 310.0;
	before_cap["mean_ms"] = 24.5;
	before_cap["hitch_count"] = 4;
	before_cap["hitches_50ms"] = 4;
	before_cap["hitches_100ms"] = 2;
	before_cap["hitches_500ms"] = 0;
	before_cap["over_budget_pct"] = 25.0;

	state.prebuilt_capture_reply = before_cap;
	Dictionary stored_before = tools.execute_tool("runtime_perf_capture", Dictionary());
	CHECK(bool(stored_before.get("ok", false)));

	Dictionary after_cap;
	after_cap["capture_id"] = "cap_after_test";
	after_cap["label"] = "after";
	after_cap["measured_process"] = "game";
	after_cap["frame_count"] = 60;
	after_cap["p50_ms"] = 15.8;
	after_cap["p95_ms"] = 17.2;
	after_cap["p99_ms"] = 18.5;
	after_cap["max_ms"] = 20.1;
	after_cap["mean_ms"] = 16.0;
	after_cap["hitch_count"] = 0;
	after_cap["hitches_50ms"] = 0;
	after_cap["hitches_100ms"] = 0;
	after_cap["hitches_500ms"] = 0;
	after_cap["over_budget_pct"] = 3.0;

	state.prebuilt_capture_reply = after_cap;
	Dictionary stored_after = tools.execute_tool("runtime_perf_capture", Dictionary());
	CHECK(bool(stored_after.get("ok", false)));

	Dictionary cmp_args;
	cmp_args["before"] = "cap_before_test";
	cmp_args["after"] = "cap_after_test";
	Dictionary cmp = tools.execute_tool("runtime_perf_compare", cmp_args);
	CHECK(bool(cmp.get("ok", false)));
	CHECK(String(cmp.get("verdict", "")) == "improved");
	CHECK(bool(cmp.get("same_process", false)));
	Dictionary deltas = cmp.get("deltas", Dictionary());
	CHECK(double(deltas.get("p95_ms", 0.0)) < -25.0);
	CHECK(double(deltas.get("max_ms", 0.0)) < -250.0);
	CHECK(int(deltas.get("hitch_count", 0)) == -4);

	// Reverse comparison must detect regression when passing direct dictionaries.
	Dictionary reg_args;
	reg_args["before"] = after_cap;
	reg_args["after"] = before_cap;
	Dictionary reg = tools.execute_tool("runtime_perf_compare", reg_args);
	CHECK(bool(reg.get("ok", false)));
	CHECK(String(reg.get("verdict", "")) == "regressed");
	CHECK(double(Dictionary(reg.get("deltas", Dictionary())).get("p95_ms", 0.0)) > 25.0);
}

void test_justamcp_profiler_capture_and_gdscript_freeze() {
	ScopedProfilingTestReset reset;
	JustAMCPPerfCollector::test_set_process_role_override("game");
	JustAMCPPerfCollector::test_set_headless_override(0);

	// Real GDScript script profiler check with an actual 300ms OS.delay_msec(300) call.
#ifdef MODULE_GDSCRIPT_ENABLED
	if (GDScriptLanguage::get_singleton()) {
		const bool needs_lang_init = !GDScriptLanguage::get_singleton()->get_global_map().has(SNAME("RefCounted"));
		if (needs_lang_init) {
			GDScriptLanguage::get_singleton()->init();
		}
		{
			Ref<GDScript> script;
			script.instantiate();
			script->set_path("res://test_freeze_probe.gd", true);
			script->set_source_code(
					"extends RefCounted\n"
					"func trigger_freeze():\n"
					"\tOS.delay_msec(300)\n"
					"\treturn 42\n");
			// GDScriptCompiler records profiling signatures when EngineDebugger is active (true in running games).
			const bool needs_debugger_for_compile = !EngineDebugger::is_active();
			if (needs_debugger_for_compile) {
				EngineDebugger::initialize("local://", true, true, Vector<String>(), nullptr);
			}
			const Error compile_err = script->reload(false);
			if (needs_debugger_for_compile && EngineDebugger::get_singleton()) {
				// Delete only the temporary LocalDebugger without clearing module-registered profilers.
				memdelete(EngineDebugger::get_singleton());
			}
			CHECK(compile_err == OK);

			Ref<RefCounted> obj;
			obj.instantiate();
			obj->set_script(script);

			Dictionary start_p;
			start_p["duration_ms"] = 5000;
			start_p["hitch_threshold_ms"] = 50.0;
			start_p["top_n"] = 10;
			Dictionary started = JustAMCPPerfCollector::start_profiler_capture(start_p);
			CHECK(bool(started.get("ok", false)));

			// Normal fast frame first.
			GDScriptLanguage::get_singleton()->frame();
			JustAMCPPerfCollector::on_frame(16000, 6000, 2000, 0, 1.0 / 60.0);

			// Deliberate 300ms freeze inside GDScript function.
			const uint64_t t0 = OS::get_singleton()->get_ticks_usec();
			Variant rv = obj->call("trigger_freeze");
			const uint64_t elapsed_usec = OS::get_singleton()->get_ticks_usec() - t0;
			CHECK(int(rv) == 42);
			CHECK(elapsed_usec >= 250000ULL);

			GDScriptLanguage::get_singleton()->frame();
			JustAMCPPerfCollector::on_frame(elapsed_usec, elapsed_usec, 0, 0, 1.0 / 60.0);

			Dictionary prof = JustAMCPPerfCollector::stop_profiler_capture(Dictionary());
			CHECK(bool(prof.get("ok", false)));
			CHECK(String(prof.get("measured_process", "")) == "game");
			CHECK(double(prof.get("max_ms", 0.0)) >= 250.0);

			Array top_fns = prof.get("top_functions", Array());
			bool found_trigger_freeze = false;
			for (int i = 0; i < top_fns.size(); i++) {
				Dictionary fn = top_fns[i];
				if (String(fn.get("function", "")) == "trigger_freeze") {
					found_trigger_freeze = true;
					CHECK(double(fn.get("total_time_ms", 0.0)) >= 250.0);
					break;
				}
			}
			CHECK(found_trigger_freeze);

			Array slowest = prof.get("slowest_frames", Array());
			REQUIRE(slowest.size() >= 1);
			CHECK(double(Dictionary(slowest[0]).get("frame_time_ms", 0.0)) >= 250.0);

			// Forward through JustAMCPProfilingTools::execute_tool("profiler_capture").
			MockGameTransportState state;
			state.running = true;
			state.prebuilt_capture_reply = prof;
			JustAMCPProfilingTools::test_set_game_transport(&_mock_is_running, &_mock_send_cmd, &_mock_progress, &state);
			JustAMCPProfilingTools tools;
			Dictionary via_tool = tools.execute_tool("profiler_capture", Dictionary());
			CHECK(bool(via_tool.get("ok", false)));
			CHECK(String(via_tool.get("measured_process", "")) == "game");
			CHECK(Array(via_tool.get("top_functions", Array())).size() >= 1);
		}
		if (needs_lang_init) {
			GDScriptLanguage::get_singleton()->finish();
		}
	}
#endif
}

void test_justamcp_feel_metrics_real_input_latency() {
	ScopedProfilingTestReset reset;

	// Before any input event is observed, input_latency_available is accurately false.
	Dictionary before = JustAMCPPerfCollector::get_feel_metrics_snapshot();
	CHECK(!bool(before.get("input_latency_available", true)));
	CHECK(String(before.get("input_latency_reason", "")) == "no_input_events_observed");

	// Record an input event 5 ms ago and tick on_frame.
	const uint64_t now_usec = OS::get_singleton()->get_ticks_usec();
	const uint64_t input_usec = now_usec > 5000ULL ? (now_usec - 5000ULL) : 1ULL;
	JustAMCPPerfCollector::note_input_received(input_usec);
	JustAMCPPerfCollector::on_frame(16000, 6000, 2000, 0, 1.0 / 60.0);

	Dictionary after = JustAMCPPerfCollector::get_feel_metrics_snapshot();
	CHECK(bool(after.get("input_latency_available", false)));
	CHECK(int(after.get("input_latency_samples", 0)) >= 1);
	CHECK(double(after.get("input_latency_ms", -1.0)) >= 0.0);

	// Via JustAMCPAgentGapTools::execute("runtime_feel_metrics") targeting running game.
	MockGameTransportState state;
	state.running = true;
	JustAMCPProfilingTools::test_set_game_transport(&_mock_is_running, &_mock_send_cmd, &_mock_progress, &state);

	Dictionary via_gap = JustAMCPAgentGapTools::execute("runtime_feel_metrics", Dictionary());
	CHECK(bool(via_gap.get("ok", false)));
	CHECK(String(via_gap.get("measured_process", "")) == "game");
	Dictionary m = via_gap.get("metrics", Dictionary());
	CHECK(bool(m.get("input_latency_available", false)));
	CHECK(String(m.get("measured_process", "")) == "game");
}

void test_justamcp_local_crashes_separation_and_redaction() {
	ScopedProfilingTestReset reset;

	const String base = OS::get_singleton()->get_cache_path().path_join("justamcp_crash_test_" + String::num_uint64(OS::get_singleton()->get_ticks_usec()));
	const String proj_dir = base.path_join("project_crashes");
	const String ed_dir = base.path_join("editor_crashes");

	Ref<DirAccess> da = DirAccess::create(DirAccess::ACCESS_FILESYSTEM);
	REQUIRE(da.is_valid());
	REQUIRE(da->make_dir_recursive(proj_dir) == OK);
	REQUIRE(da->make_dir_recursive(ed_dir) == OK);

	JustAMCPProfilingTools::test_set_crash_dirs(proj_dir, ed_dir);

	// Write a waiting project crash report.
	const String proj_dmp = proj_dir.path_join("proj-crash-001.dmp");
	const String proj_json = proj_dir.path_join("proj-crash-001.json");
	const String proj_log = proj_dir.path_join("proj-crash-001.log");
	const String proj_state = proj_dir.path_join("proj-crash-001.state");
	_write_file_string(proj_dmp, "MDMP_SECRET_BINARY_PAYLOAD_DO_NOT_RETURN");
	_write_file_string(proj_state, "pending");

	Dictionary proj_meta;
	proj_meta["id"] = "proj-crash-001";
	proj_meta["app_id"] = "demo-game";
	proj_meta["app_version"] = "1.2.3";
	proj_meta["build_id"] = "build-42";
	proj_meta["timestamp"] = "2026-12-24T06:00:00Z";
	Dictionary proj_details;
	proj_details["kind"] = "native";
	Dictionary proj_ctx;
	proj_ctx["scene"] = "res://levels/boss.tscn";
	proj_ctx["note"] = "contact dev@example.com at C:\\Users\\AliceDev\\save.dat";
	proj_details["context"] = proj_ctx;
	proj_meta["metadata"] = proj_details;
	_write_file_string(proj_json, JSON::stringify(proj_meta, "\t"));

	const String raw_log =
			"INFO Booting game from C:\\Users\\AliceDev\\projects\\demo\n"
			"INFO Home /home/bobdev/.config/blazium\n"
			"WARN Auth header Bearer supersecret_token_12345 failed\n"
			"WARN JWT eyJhbGciOiJIUzI1NiJ9.eyJzdWIiOiIxMjM0NTY3ODkwIn0.sig123456\n"
			"WARN Key bgames_live_secretkey999\n"
			"WARN Email player@example.com steam=76561198012345678 discord_id=998877665544332211\n"
			"ERROR Crash triggered in res://levels/boss.tscn\n";
	_write_file_string(proj_log, raw_log);

	// Write a waiting editor crash report in the separate editor crash dir.
	const String ed_dmp = ed_dir.path_join("ed-crash-002.dmp");
	const String ed_json = ed_dir.path_join("ed-crash-002.json");
	const String ed_state = ed_dir.path_join("ed-crash-002.state");
	_write_file_string(ed_dmp, "MDMP_EDITOR_BINARY_BYTES");
	_write_file_string(ed_state, "pending");

	Dictionary ed_meta;
	ed_meta["id"] = "ed-crash-002";
	ed_meta["app_id"] = "blazium-editor";
	ed_meta["build_id"] = "editor-dev-99";
	ed_meta["timestamp"] = "2026-12-24T06:05:00Z";
	Dictionary ed_details;
	ed_details["kind"] = "hang";
	ed_meta["metadata"] = ed_details;
	_write_file_string(ed_json, JSON::stringify(ed_meta, "\t"));

	JustAMCPProfilingTools tools;

	// Path traversal must always be rejected regardless of module configuration.
	Dictionary trav_args;
	trav_args["id"] = "../editor_crashes/ed-crash-002";
	trav_args["source"] = "project";
	Dictionary trav = tools.execute_tool("crash_read_local", trav_args);
	CHECK(!bool(trav.get("ok", true)));
	CHECK(int(Dictionary(trav.get("error", Dictionary())).get("code", 0)) == -32602);

#ifdef MODULE_CRASH_REPORTER_ENABLED
	// Project crash listed ONLY under "project", NEVER under "editor".
	Dictionary list_proj_args;
	list_proj_args["source"] = "project";
	Dictionary list_proj = tools.execute_tool("crash_list_local", list_proj_args);
	CHECK(bool(list_proj.get("ok", false)));
	CHECK(bool(list_proj.get("crash_reporter_built_in", false)));
	CHECK(String(list_proj.get("source", "")) == "project");
	Array proj_reports = list_proj.get("reports", Array());
	REQUIRE(proj_reports.size() == 1);
	Dictionary pr = proj_reports[0];
	CHECK(String(pr.get("id", "")) == "proj-crash-001");
	CHECK(String(pr.get("kind", "")) == "native");
	CHECK(String(pr.get("build", "")) == "build-42");
	CHECK(String(pr.get("scene", "")) == "res://levels/boss.tscn");
	CHECK(String(pr.get("date", "")) == "2026-12-24T06:00:00Z");
	CHECK(String(pr.get("state", "")) == "pending");

	// Editor crash listed ONLY under "editor", NEVER under "project".
	Dictionary list_ed_args;
	list_ed_args["source"] = "editor";
	Dictionary list_ed = tools.execute_tool("crash_list_local", list_ed_args);
	CHECK(bool(list_ed.get("ok", false)));
	Array ed_reports = list_ed.get("reports", Array());
	REQUIRE(ed_reports.size() == 1);
	CHECK(String(Dictionary(ed_reports[0]).get("id", "")) == "ed-crash-002");
	CHECK(String(Dictionary(ed_reports[0]).get("kind", "")) == "hang");

	// Cross-source read must NOT find project crash under "editor".
	Dictionary cross_args;
	cross_args["id"] = "proj-crash-001";
	cross_args["source"] = "editor";
	Dictionary cross = tools.execute_tool("crash_read_local", cross_args);
	CHECK(!bool(cross.get("ok", true)));

	// Reading the project crash returns redacted metadata + redacted log tail, NO dump bytes, NO auto-upload.
	Dictionary read_args;
	read_args["id"] = "proj-crash-001";
	read_args["source"] = "project";
	Dictionary read = tools.execute_tool("crash_read_local", read_args);
	CHECK(bool(read.get("ok", false)));
	CHECK(!bool(read.get("dump_included", true)));
	CHECK(!bool(read.get("auto_uploaded", true)));
	CHECK(bool(read.get("log_redacted", false)));

	const String log_tail = String(read.get("log_tail", ""));
	CHECK(log_tail.contains("Crash triggered in res://levels/boss.tscn"));
	CHECK(!log_tail.contains("supersecret_token_12345"));
	CHECK(!log_tail.contains("eyJhbGci"));
	CHECK(!log_tail.contains("bgames_live_secretkey999"));
	CHECK(!log_tail.contains("player@example.com"));
	CHECK(!log_tail.contains("76561198012345678"));
	CHECK(!log_tail.contains("998877665544332211"));
	CHECK(!log_tail.contains("AliceDev"));
	CHECK(!log_tail.contains("bobdev"));
	CHECK(!log_tail.contains("MDMP_SECRET_BINARY_PAYLOAD"));

	const String full_json = JSON::stringify(read);
	CHECK(!full_json.contains("MDMP_SECRET_BINARY_PAYLOAD"));
	CHECK(!full_json.contains("dev@example.com"));
	CHECK(!full_json.contains("AliceDev"));
#else
	// On platforms where crash_reporter is not built in (e.g. macOS), report cleanly.
	Dictionary list_proj_args;
	list_proj_args["source"] = "project";
	Dictionary list_proj = tools.execute_tool("crash_list_local", list_proj_args);
	CHECK(bool(list_proj.get("ok", false)));
	CHECK(!bool(list_proj.get("crash_reporter_built_in", true)));
	CHECK(String(list_proj.get("source", "")) == "project");
	CHECK(int(list_proj.get("count", -1)) == 0);
	CHECK(Array(list_proj.get("reports", Array())).is_empty());

	Dictionary list_ed_args;
	list_ed_args["source"] = "editor";
	Dictionary list_ed = tools.execute_tool("crash_list_local", list_ed_args);
	CHECK(bool(list_ed.get("ok", false)));
	CHECK(!bool(list_ed.get("crash_reporter_built_in", true)));
	CHECK(int(list_ed.get("count", -1)) == 0);

	Dictionary read_args;
	read_args["id"] = "proj-crash-001";
	read_args["source"] = "project";
	Dictionary read = tools.execute_tool("crash_read_local", read_args);
	CHECK(!bool(read.get("ok", true)));
	CHECK(int(Dictionary(read.get("error", Dictionary())).get("code", 0)) == -32603);

	const String redacted = JustAMCPProfilingTools::redact_local_text(raw_log);
	CHECK(!redacted.contains("AliceDev"));
	CHECK(!redacted.contains("bobdev"));
#endif

	// Verify state file was untouched (no auto-upload).
	CHECK(FileAccess::get_file_as_string(proj_state).strip_edges() == "pending");

	// Cleanup temporary files.
	_remove_dir_files(proj_dir);
	_remove_dir_files(ed_dir);
	_remove_dir_files(base);
}

void test_justamcp_telemetry_status_schemas_readonly_and_prompt() {
	ScopedProfilingTestReset reset;

	// Record synthetic service answers and verify telemetry_status reports them accurately.
	JustAMCPPerfCollector::record_crash_service_response("rep-7", true, 201, "accepted");
	JustAMCPPerfCollector::record_analytics_service_response(false, 0, "network_timeout");

	JustAMCPProfilingTools tools;
	Dictionary st = tools.execute_tool("telemetry_status", Dictionary());
	CHECK(bool(st.get("ok", false)));
	CHECK(st.has("crash_reporter_built_in"));
	CHECK(st.has("analytics_built_in"));
	CHECK(st.has("consent"));
	CHECK(st.has("upload_mode"));
	CHECK(st.has("queue_size"));
	CHECK(st.has("missing_settings"));

	Dictionary last_resp = st.get("last_service_response", Dictionary());
	Dictionary cr_resp = last_resp.get("crash_reporter", Dictionary());
	CHECK(bool(cr_resp.get("attempted", false)));
	CHECK(bool(cr_resp.get("ok", false)));
	CHECK(int(cr_resp.get("status_code", 0)) == 201);
	Dictionary an_resp = last_resp.get("analytics", Dictionary());
	CHECK(bool(an_resp.get("attempted", false)));
	CHECK(!bool(an_resp.get("ok", true)));
	CHECK(String(an_resp.get("message", "")) == "network_timeout");

	// Verify all new tools are registered in schemas under profiling_tools.
	Array schemas = JustAMCPToolExecutor::get_tool_schemas(false, true, false, true);
	const char *expected_tools[] = {
		"blazium_get_performance_monitors",
		"blazium_get_editor_performance",
		"blazium_profiling_detect_bottlenecks",
		"blazium_profiling_monitor",
		"blazium_crash_list_local",
		"blazium_crash_read_local",
		"blazium_telemetry_status",
		"blazium_runtime_perf_capture",
		"blazium_runtime_perf_compare",
		"blazium_profiler_capture",
		"blazium_runtime_feel_metrics",
		nullptr,
	};
	for (int i = 0; expected_tools[i] != nullptr; i++) {
		bool found = false;
		for (int j = 0; j < schemas.size(); j++) {
			Dictionary s = schemas[j];
			if (String(s.get("name", "")) == expected_tools[i]) {
				found = true;
				break;
			}
		}
		CHECK_MESSAGE(found, "Missing tool schema: ", expected_tools[i]);
	}

	// Verify reading tools are marked readonly.
	CHECK(JustAMCPReadonlyTools::is_readonly_tool("get_performance_monitors"));
	CHECK(JustAMCPReadonlyTools::is_readonly_tool("get_editor_performance"));
	CHECK(JustAMCPReadonlyTools::is_readonly_tool("profiling_detect_bottlenecks"));
	CHECK(JustAMCPReadonlyTools::is_readonly_tool("profiling_monitor"));
	CHECK(JustAMCPReadonlyTools::is_readonly_tool("crash_list_local"));
	CHECK(JustAMCPReadonlyTools::is_readonly_tool("crash_read_local"));
	CHECK(JustAMCPReadonlyTools::is_readonly_tool("telemetry_status"));
	CHECK(JustAMCPReadonlyTools::is_readonly_tool("runtime_perf_compare"));
	CHECK(JustAMCPReadonlyTools::is_readonly_tool("runtime_feel_metrics"));

	// Verify reproduce_slow_build prompt is registered and returns guidance.
	JustAMCPPromptExecutor prompt_exec;
	Dictionary listed = prompt_exec.list_prompts("", true);
	Array prompts = listed.get("prompts", Array());
	bool found_prompt = false;
	for (int i = 0; i < prompts.size(); i++) {
		Dictionary p = prompts[i];
		if (String(p.get("name", "")) == "reproduce_slow_build") {
			found_prompt = true;
			break;
		}
	}
	CHECK(found_prompt);

	Dictionary p_args;
	p_args["scene_path"] = "res://levels/boss.tscn";
	p_args["build_id"] = "build-42";
	Dictionary prompt_res = prompt_exec.get_prompt("reproduce_slow_build", p_args);
	CHECK(bool(prompt_res.get("ok", false)));
	Array msgs = prompt_res.get("messages", Array());
	REQUIRE(msgs.size() >= 1);
	Dictionary first_msg = msgs[0];
	Dictionary content = first_msg.get("content", Dictionary());
	const String text = String(content.get("text", ""));
	CHECK(text.contains("runtime_perf_capture"));
	CHECK(text.contains("profiler_capture"));
	CHECK(text.contains("runtime_perf_compare"));
	CHECK(text.contains("res://levels/boss.tscn"));
}

#endif
