/**************************************************************************/
/*  test_performance_metrics.cpp                                          */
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

#include "test_performance_metrics.h"

#include "analytics_test_server.h"

#include "core/config/project_settings.h"
#include "core/config/telemetry_consent.h"
#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "core/io/json.h"
#include "core/io/stream_peer_tcp.h"
#include "core/io/tcp_server.h"
#include "core/object/callable_mp.h"
#include "core/object/worker_thread_pool.h"
#include "core/os/os.h"

#include "modules/analytics/analytics.h"
#include "modules/analytics/analytics_http.h"
#include "modules/analytics/analytics_queue.h"
#include "modules/analytics/performance_metrics.h"
#include "modules/modules_enabled.gen.h"

#ifdef MODULE_CRASH_REPORTER_ENABLED
#include "modules/crash_reporter/crash_reporter.h"
#endif

static constexpr uint64_t FRAME_USEC = 16667;

void test_performance_statistics() {
	// The same values as the service's own bucket function.
	CHECK(PerformanceHistogram::bucket_of(0.0) == 0);
	CHECK(PerformanceHistogram::bucket_of(1.0) == 80);
	CHECK(PerformanceHistogram::bucket_of(12.0) == 109);
	CHECK(PerformanceHistogram::bucket_of(16.0) == 112);
	CHECK(PerformanceHistogram::bucket_of(1e13) == 401);
	for (int i = 1; i <= 400; i++) {
		CHECK(PerformanceHistogram::bucket_of(PerformanceHistogram::upper(i)) == i);
	}

	// A planned 300 ms freeze is found in every one of 100 runs.
	for (int run = 0; run < 100; run++) {
		PerformanceFrameGate gate;
		PerformanceHistogram frames;
		uint64_t now = 1000;
		gate.step(now, 1);
		for (int i = 0; i < 1000; i++) {
			now += i == run * 9 ? 300000 : FRAME_USEC;
			const PerformanceFrameGate::Result step = gate.step(now, 1);
			REQUIRE(step.kind == PerformanceFrameGate::FRAME);
			frames.add(step.msec);
		}
		CHECK(frames.value.highest == doctest::Approx(300.0));
		CHECK(frames.buckets[PerformanceHistogram::bucket_of(300.0)] == 1);
	}

	PerformanceFrameGate gate;
	CHECK(gate.step(10, 7).kind == PerformanceFrameGate::SCENE_CHANGED);
	CHECK(gate.step(20, 7).kind == PerformanceFrameGate::FRAME);
	CHECK(gate.step(400020, 0).kind == PerformanceFrameGate::LOADING);
	const PerformanceFrameGate::Result loaded = gate.step(500020, 8);
	CHECK(loaded.kind == PerformanceFrameGate::SCENE_CHANGED);
	CHECK(loaded.msec == doctest::Approx(500.0));
	gate.set_background(true);
	CHECK(gate.step(600000, 8).kind == PerformanceFrameGate::SKIPPED);
	gate.set_background(false);
	CHECK(gate.step(90600000, 8).kind == PerformanceFrameGate::SKIPPED);
	CHECK(gate.step(90610000, 8).kind == PerformanceFrameGate::FRAME);

	PerformanceByteBudget budget;
	CHECK(budget.take(0, 100, 150));
	CHECK(!budget.take(1000, 60, 150));
	CHECK(budget.take(1000, 50, 150));
	CHECK(!budget.take(59 * 60000, 1, 150));
	CHECK(!budget.take(60 * 60000, 1, 150));
	CHECK(budget.take(61 * 60000, 150, 150));

	// Another reader may reset ENet's counters between two samples.
	CHECK(performance_counter_growth(10, 25) == 15);
	CHECK(performance_counter_growth(100, 5) == 5);
}

void test_performance_names() {
	CHECK(PerformanceMetrics::gpu_family("NVIDIA GeForce RTX 4070 Ti") == "rtx 40");
	CHECK(PerformanceMetrics::gpu_family("NVIDIA GeForce GTX 1060 6GB/PCIe/SSE2") == "gtx 10");
	CHECK(PerformanceMetrics::gpu_family("AMD Radeon RX 6800 XT") == "radeon rx 6");
	CHECK(PerformanceMetrics::gpu_family("Adreno (TM) 740") == "adreno 7");
	CHECK(PerformanceMetrics::gpu_family("Mali-G78") == "mali g 7");
	CHECK(PerformanceMetrics::gpu_family("Apple M2 Pro") == "apple m 2");
	CHECK(PerformanceMetrics::gpu_family("Intel(R) UHD Graphics 630") == "uhd graphics");
	CHECK(PerformanceMetrics::gpu_family("Something New 9000") == "other");
	CHECK(PerformanceMetrics::gpu_family("").is_empty());

	// OpenGL, Vulkan and Direct3D word the same driver in their own way.
	CHECK(PerformanceMetrics::driver_version("3.3.0 NVIDIA 560.94", "NVIDIA GeForce RTX 4070", true) == "560.94");
	CHECK(PerformanceMetrics::driver_version("560.94", "NVIDIA GeForce RTX 4070", false) == "560.94");
	CHECK(PerformanceMetrics::driver_version("31.0.15.6094", "NVIDIA GeForce RTX 4070", false) == "560.94");
	CHECK(PerformanceMetrics::driver_version("32.0.15.9186", "NVIDIA GeForce RTX 4070", false) == "591.86");
	CHECK(PerformanceMetrics::driver_version("3.3.0 - Build 31.0.101.2115", "Intel(R) UHD Graphics 630", true) == "31.0.101.2115");
	CHECK(PerformanceMetrics::driver_version("4.6 (Core Profile) Mesa 24.2.8-1ubuntu1~24.04.1", "AMD Radeon RX 6800 XT", true) == "24.2.8");
	CHECK(PerformanceMetrics::driver_version("Mesa 24.2.8-1ubuntu1~24.04.1", "AMD Radeon RX 6800 XT", false) == "24.2.8");
	CHECK(PerformanceMetrics::driver_version("OpenGL ES 3.2 v1.r32p1-01eac0.0123456789abcdef", "Mali-G78", true) == "r32p1");
	CHECK(PerformanceMetrics::driver_version("OpenGL ES 3.2 V@0502.0 (GIT@193b2ee, I593c16c433)", "Adreno (TM) 640", true) == "0502.0");
	CHECK(PerformanceMetrics::driver_version("OpenGL ES 3.0.0 (ANGLE 2.1.1 git hash: abc)", "ANGLE (NVIDIA)", true).is_empty());
	CHECK(PerformanceMetrics::driver_version("OpenGL ES 3.0 (WebGL 2.0 (OpenGL ES 3.0 Chromium))", "WebKit WebGL", true).is_empty());
	CHECK(PerformanceMetrics::driver_version("3.3.0", "", true).is_empty());
	CHECK(PerformanceMetrics::driver_version("", "", false).is_empty());

	CHECK(PerformanceMetrics::metrics_endpoint("https://api.example.com/api/v1/public/events") == "https://api.example.com/api/v1/public/metrics");
	CHECK(PerformanceMetrics::metrics_endpoint("http://127.0.0.1:8080/v1/events") == "http://127.0.0.1:8080/v1/metrics");
	CHECK(PerformanceMetrics::metrics_endpoint("https://stats.example.com/") == "https://stats.example.com/v1/metrics");
	CHECK(PerformanceMetrics::metrics_endpoint("https://stats.example.com/v1/events?key=1") == "https://stats.example.com/v1/metrics?key=1");
	CHECK(PerformanceMetrics::metrics_endpoint("https://stats.example.com/collect").is_empty());
}

#ifdef ANALYTICS_ENABLED
static const char *GROUPS[] = { "frame", "cpu_gpu", "rendering", "memory", "network", "loading", "custom" };

// Every test drives a collector of its own with a made-up clock.
struct PerformanceFixture {
	PerformanceMetrics metrics;
	uint64_t now = 5000000;

	static void set(const String &p_name, const Variant &p_value) {
		ProjectSettings::get_singleton()->set("application/analytics/" + p_name, p_value);
	}

	PerformanceFixture(const String &p_name, bool p_accept) :
			metrics(Analytics::get_singleton()) {
		const String dir = OS::get_singleton()->get_cache_path().path_join("analytics_module_test").path_join(p_name);
		OS::get_singleton()->set_environment("BLAZIUM_ANALYTICS_QUEUE_DIR", dir);
		DirAccess::make_dir_recursive_absolute(dir);
		DirAccess::remove_absolute(dir.path_join("telemetry_consent.json"));
		TelemetryConsent::clear_runtime_cache();
		set("enabled", true);
		set("app_id", "analytics-unit-test");
		set("build_id", "test");
		set("endpoint", String());
		for (const char *group : GROUPS) {
			set("performance/" + String(group), true);
		}
		if (p_accept) {
			REQUIRE(TelemetryConsent::set_category(TelemetryConsent::CATEGORY_PERFORMANCE, TelemetryConsent::STATE_ACCEPTED) == OK);
		}
		AnalyticsQueue::clear(metrics.get_directory());
	}

	~PerformanceFixture() {
		TelemetryConsent::set_category(TelemetryConsent::CATEGORY_PERFORMANCE, TelemetryConsent::STATE_DECLINED);
		metrics.refresh(now);
		for (const char *group : GROUPS) {
			set("performance/" + String(group), false);
		}
		set("enabled", false);
		set("endpoint", String());
	}

	void frames(int p_count, uint64_t p_scene, uint64_t p_usec = FRAME_USEC) {
		for (int i = 0; i < p_count; i++) {
			now += p_usec;
			metrics.process(now, p_scene);
		}
	}

	TypedArray<Dictionary> rows() {
		metrics.wait_for_write();
		return AnalyticsQueue::load(metrics.get_directory());
	}

	static Dictionary find(const Dictionary &p_row, const String &p_name) {
		const Array windows = JSON::parse_string("[" + String(p_row["windows"]) + "]");
		CHECK(windows.size() == int(p_row["count"]));
		for (int i = 0; i < windows.size(); i++) {
			const Dictionary window = windows[i];
			if (String(window["name"]) == p_name) {
				return window;
			}
		}
		return Dictionary();
	}
};

static Variant _rename_scene(Dictionary p_window) {
	p_window["scene"] = "renamed";
	p_window["session_id"] = "changed";
	return p_window;
}

static Variant _drop_window(Dictionary p_window) {
	return Variant();
}
#endif

void test_performance_windows() {
#ifdef ANALYTICS_ENABLED
	PerformanceFixture test("performance_windows", true);
	test.frames(100, 1);
	test.frames(1, 1, 300000);
	CHECK(test.rows().is_empty());
	test.frames(3700, 1);
	REQUIRE(test.rows().size() == 1);
	const Dictionary row = test.rows()[0];
	const Dictionary frame_time = PerformanceFixture::find(row, "frame_time");
	REQUIRE(!frame_time.is_empty());
	CHECK(double(frame_time["max"]) == doctest::Approx(300.0));
	CHECK(int(PerformanceFixture::find(row, "frame_hitch_50ms")["sum"]) == 1);
	CHECK(int(PerformanceFixture::find(row, "frame_hitch_100ms")["sum"]) == 1);
	CHECK(PerformanceFixture::find(row, "frame_hitch_500ms").is_empty());
	CHECK(int(PerformanceFixture::find(row, "frame_over_budget")["sum"]) == 1);
	CHECK(!PerformanceFixture::find(row, "time_to_first_frame").is_empty());
	const Array buckets = frame_time["buckets"];
	int total = 0;
	for (int i = 0; i < buckets.size(); i++) {
		total += int(Array(buckets[i])[1]);
	}
	CHECK(total == int(frame_time["count"]));

	// Whole numbers must not become decimals on their way through the file.
	const String text = row["windows"];
	CHECK(text.contains("\"count\":" + itos(total) + ","));
	const Dictionary batch = JSON::parse_string(String(row["batch"]) + "}");
	CHECK(String(batch["session_id"]).length() == 32);
	CHECK(Dictionary(batch["attributes"]).has("vsync"));
	CHECK(Dictionary(batch["attributes"]).has("max_fps"));
	CHECK(Dictionary(batch["attributes"]).size() <= 8);

	// The frame that swapped the scene is a loading time, not a hitch.
	test.frames(60, 1);
	test.frames(1, 2, 700000);
	CHECK(test.rows().size() == 2);
	test.frames(60, 2);
	const uint64_t before = test.now;
	test.metrics.set_background(true, test.now);
	REQUIRE(test.rows().size() == 3);
	const Dictionary second = test.rows()[2];
	CHECK(double(PerformanceFixture::find(second, "scene_load_time")["max"]) == doctest::Approx(700.0));
	CHECK(double(PerformanceFixture::find(second, "frame_time")["max"]) < 20.0);
	CHECK(!PerformanceFixture::find(second, "process_memory").is_empty());

	// Nothing is measured in the background, nor the frame that spans it.
	test.frames(100, 2);
	test.now = before + 3600000000ull;
	test.metrics.set_background(false, test.now);
	test.frames(100, 2);
	test.metrics.close_window(test.now, true);
	REQUIRE(test.rows().size() == 4);
	const Dictionary third = PerformanceFixture::find(test.rows()[3], "frame_time");
	CHECK(int(third["count"]) == 99);
	CHECK(double(third["max"]) < 20.0);
#else
	CHECK(Analytics::get_singleton() != nullptr);
#endif
}

void test_performance_filter() {
#ifdef ANALYTICS_ENABLED
	PerformanceFixture test("performance_filter", true);
	test.metrics.set_filter(callable_mp_static(&_rename_scene));
	test.frames(100, 1);
	test.metrics.close_window(test.now, true);
	REQUIRE(test.rows().size() == 1);
	const Dictionary row = test.rows()[0];
	const Dictionary batch = JSON::parse_string(String(row["batch"]) + "}");
	CHECK(String(batch["scene"]) == "renamed");
	CHECK(String(batch["session_id"]) != "changed");

	test.metrics.set_filter(callable_mp_static(&_drop_window));
	test.frames(100, 1);
	test.metrics.close_window(test.now, true);
	CHECK(test.rows().size() == 1);

	// A filter whose object is gone must not let windows through unseen.
	Object *owner = memnew(Object);
	test.metrics.set_filter(Callable(owner, "get_meta"));
	memdelete(owner);
	test.frames(100, 1);
	test.metrics.close_window(test.now, true);
	CHECK(test.rows().size() == 1);
#else
	CHECK(Analytics::get_singleton() != nullptr);
#endif
}

void test_performance_headless() {
#ifdef ANALYTICS_ENABLED
	PerformanceFixture test("performance_headless", true);
	test.frames(200, 0);
	CHECK(test.metrics.get_groups() == (PerformanceMetrics::GROUP_MEMORY | PerformanceMetrics::GROUP_NETWORK | PerformanceMetrics::GROUP_LOADING | PerformanceMetrics::GROUP_CUSTOM));
	test.metrics.close_window(test.now, true);
	REQUIRE(test.rows().size() == 1);
	const Dictionary row = test.rows()[0];
	CHECK(PerformanceFixture::find(row, "frame_time").is_empty());
	CHECK(PerformanceFixture::find(row, "draw_calls").is_empty());
	CHECK(!PerformanceFixture::find(row, "process_memory").is_empty());
	CHECK(!String(row["batch"]).contains("gpu_family"));
#else
	CHECK(Analytics::get_singleton() != nullptr);
#endif
}

void test_performance_consent() {
#ifdef ANALYTICS_ENABLED
	Ref<TCPServer> server;
	server.instantiate();
	REQUIRE(server->listen(0, IPAddress("127.0.0.1")) == OK);

	PerformanceFixture test("performance_consent", false);
	PerformanceFixture::set("endpoint", vformat("http://127.0.0.1:%d/v1/events", server->get_local_port()));
	// Not chosen yet. The project setting cannot stand in for the player.
	PerformanceFixture::set("require_user_consent", false);
	test.frames(20000, 1);
	CHECK(test.metrics.get_groups() == 0);
	CHECK(!DirAccess::dir_exists_absolute(test.metrics.get_directory()));
	PerformanceFixture::set("require_user_consent", true);
	TelemetryConsent::set_category(TelemetryConsent::CATEGORY_PERFORMANCE, TelemetryConsent::STATE_DECLINED);
	test.frames(20000, 1);
	CHECK(!DirAccess::dir_exists_absolute(test.metrics.get_directory()));
	OS::get_singleton()->delay_usec(50000);
	CHECK(!server->is_connection_available());

	// Accepted: the window is sent to the metrics route.
	TelemetryConsent::set_category(TelemetryConsent::CATEGORY_PERFORMANCE, TelemetryConsent::STATE_ACCEPTED);
	test.metrics.refresh(test.now);
	test.frames(100, 1);
	test.metrics.close_window(test.now, true);
	REQUIRE(test.rows().size() == 1);
	test.metrics.send(test.now);
	Ref<StreamPeerTCP> peer;
	String head;
	for (int i = 0; i < 500 && !head.contains("\r\n"); i++) {
		test.frames(1, 1);
		if (peer.is_null() && server->is_connection_available()) {
			peer = server->take_connection();
		}
		if (peer.is_valid()) {
			peer->poll();
			const int available = peer->get_available_bytes();
			if (available > 0) {
				Vector<uint8_t> data;
				data.resize(available);
				int received = 0;
				peer->get_partial_data(data.ptrw(), available, received);
				head += String::utf8((const char *)data.ptr(), received);
			}
		}
		OS::get_singleton()->delay_usec(5000);
	}
	CHECK(head.begins_with("POST /v1/metrics HTTP/1.1"));

	// Withdrawn: the request ends, and the file goes with it.
	TelemetryConsent::set_category(TelemetryConsent::CATEGORY_PERFORMANCE, TelemetryConsent::STATE_DECLINED);
	test.metrics.refresh(test.now);
	CHECK(test.metrics.get_groups() == 0);
	CHECK(!DirAccess::dir_exists_absolute(test.metrics.get_directory()));
	server->stop();

	// Accepted again: nothing from before or in between comes back, not even
	// the copy that an interrupted rewrite left.
	test.frames(100, 1);
	const String leftover = AnalyticsQueue::events_path(test.metrics.get_directory()) + ".new";
	DirAccess::make_dir_recursive_absolute(test.metrics.get_directory());
	FileAccess::open(leftover, FileAccess::WRITE)->store_line("{}");
	PerformanceFixture::set("performance/memory", false);
	TelemetryConsent::set_category(TelemetryConsent::CATEGORY_PERFORMANCE, TelemetryConsent::STATE_ACCEPTED);
	test.metrics.refresh(test.now);
	TelemetryConsent::set_category(TelemetryConsent::CATEGORY_PERFORMANCE, TelemetryConsent::STATE_DECLINED);
	test.metrics.refresh(test.now);
	CHECK(!FileAccess::exists(leftover));
	TelemetryConsent::set_category(TelemetryConsent::CATEGORY_PERFORMANCE, TelemetryConsent::STATE_ACCEPTED);
	test.metrics.refresh(test.now);
	test.frames(100, 1);
	test.metrics.close_window(test.now, true);
	REQUIRE(test.rows().size() == 1);
	CHECK(int(PerformanceFixture::find(test.rows()[0], "frame_time")["count"]) <= 100);
#else
	CHECK(Analytics::get_singleton() != nullptr);
#endif
}

void test_performance_session() {
#ifdef ANALYTICS_ENABLED
	PerformanceFixture test("performance_session", true);
	const String first = String("a1").repeat(16);
	const String second = String("b2").repeat(16);
	// Less than a second in all, because each second the player's choice is read again.
	test.frames(10, 1);
	test.metrics.use_session(test.now, first);
	test.frames(10, 1);
	test.metrics.use_session(test.now, first); // The same one again closes nothing.
	test.frames(10, 1);
	test.metrics.use_session(test.now, second);
	test.frames(10, 1);
	test.metrics.use_session(test.now, String());
	test.frames(10, 1);
	test.metrics.close_window(test.now, true);
	const TypedArray<Dictionary> rows = test.rows();
	REQUIRE(rows.size() == 4);
	String ids[4];
	for (int i = 0; i < 4; i++) {
		const Dictionary batch = JSON::parse_string(String(Dictionary(rows[i])["batch"]) + "}");
		ids[i] = batch["session_id"];
		CHECK(ids[i].length() == 32);
	}
	CHECK(ids[0] != first);
	CHECK(ids[1] == first);
	CHECK(ids[2] == second);
	CHECK(ids[3] != second);
	CHECK(ids[3] != ids[0]);

	// An answer without the text that names it: the next look takes the number away.
	test.metrics.use_session(test.now, first);
	test.metrics.refresh(test.now);
	test.frames(10, 1);
	test.metrics.close_window(test.now, true);
	REQUIRE(test.rows().size() == 5);
	const Dictionary last = JSON::parse_string(String(Dictionary(test.rows()[4])["batch"]) + "}");
	CHECK(String(last["session_id"]) != first);
#else
	CHECK(Analytics::get_singleton() != nullptr);
#endif
}

void test_performance_session_without_context() {
#ifdef ANALYTICS_ENABLED
	Analytics *a = Analytics::get_singleton();
	REQUIRE(a != nullptr);
	const Variant asked = GLOBAL_GET("application/analytics/require_user_consent");
	PerformanceFixture::set("require_user_consent", true);
	{
		PerformanceFixture test("performance_without_context", true);
		a->_reset_for_testing();
		// With capture_context off, which is the default, a crash report has no number of the run.
#ifdef MODULE_CRASH_REPORTER_ENABLED
		REQUIRE(!bool(GLOBAL_GET("application/crash_reporter/capture_context")));
		if (CrashReporter::get_singleton()) {
			REQUIRE(CrashReporter::get_singleton()->get_session_id().is_empty());
		}
#endif
		const auto answer = [&](bool p_usage, bool p_performance) {
			Dictionary choices;
			choices[TelemetryConsent::CATEGORY_USAGE] = p_usage;
			choices[TelemetryConsent::CATEGORY_PERFORMANCE] = p_performance;
			CHECK(a->set_consent_from_window(choices, TelemetryConsent::WINDOW_TEXT) == OK);
			test.metrics.refresh(test.now);
		};

		// Measured before the yes to usage events, after it, and after a later no.
		answer(false, true);
		test.frames(10, 1);
		answer(true, true);
		a->start_session();
		const String session = a->get_session_id();
		test.metrics.refresh_session(test.now);
		test.frames(10, 1);
		answer(false, true);
		test.frames(10, 1);
		test.metrics.close_window(test.now, true);

		// The collector of the engine writes to the same folder, but measures no frames here.
		Array batches;
		const TypedArray<Dictionary> rows = test.rows();
		for (int i = 0; i < rows.size(); i++) {
			const Dictionary row = rows[i];
			if (String(row["windows"]).contains("\"frame_time\"")) {
				batches.push_back(JSON::parse_string(String(row["batch"]) + "}"));
			}
		}
		REQUIRE(batches.size() == 3);
		Dictionary before = batches[0];
		Dictionary during = batches[1];
		Dictionary after = batches[2];
		CHECK(String(before["session_id"]).length() == 32);
		CHECK(String(before["session_id"]) != session);
		CHECK(String(during["session_id"]) == session);
		CHECK(String(after["session_id"]).length() == 32);
		CHECK(String(after["session_id"]) != session);
		CHECK(String(after["session_id"]) != String(before["session_id"]));

		// Nothing else comes along with the number.
		before.erase("session_id");
		during.erase("session_id");
		CHECK((during == before));
		for (const char *name : { "install_id", "breadcrumbs", "tags", "metrics", "locale", "cpu", "window_size", "uptime_ms" }) {
			CHECK(!during.has(name));
		}
#ifdef MODULE_CRASH_REPORTER_ENABLED
		if (CrashReporter::get_singleton()) {
			CHECK(CrashReporter::get_singleton()->get_session_id().is_empty());
		}
#endif

		// It takes both answers.
		for (const bool usage : { false, true }) {
			for (const bool performance : { false, true }) {
				answer(usage, performance);
				if (usage) {
					a->start_session();
				}
				const String shared = a->get_performance_session_id(String());
				CHECK(shared == (usage && performance ? a->get_session_id() : String()));
				CHECK((test.metrics.get_groups() != 0) == performance);
			}
		}
		const String run = String("c3").repeat(16);
		answer(true, false);
		CHECK(a->get_performance_session_id(run).is_empty());
		answer(false, false);
		CHECK(a->get_performance_session_id(run).is_empty());
		a->_reset_for_testing();
	}
	PerformanceFixture::set("require_user_consent", asked);
#else
	CHECK(Analytics::get_singleton() != nullptr);
#endif
}

#ifdef ANALYTICS_ENABLED
// A play session that the player agreed to, measured by the collector of Analytics itself.
struct PerformanceSessionFixture {
	Analytics *analytics = Analytics::get_singleton();
	Variant asked = GLOBAL_GET("application/analytics/require_user_consent");
	PerformanceFixture test;
	PerformanceMetrics *own = nullptr;
	String session;

	PerformanceSessionFixture(const String &p_name, bool p_context) :
			test(p_name, true) {
		PerformanceFixture::set("require_user_consent", true);
		analytics->_reset_for_testing();
		own = analytics->_swap_performance_for_testing(&test.metrics);
		Dictionary choices;
		choices[TelemetryConsent::CATEGORY_USAGE] = true;
		choices[TelemetryConsent::CATEGORY_PERFORMANCE] = true;
		CHECK(analytics->set_consent_from_window(choices, TelemetryConsent::WINDOW_TEXT) == OK);
		set_crash_session(p_context ? analytics->get_session_id() : String());
		analytics->start_session();
		session = analytics->get_session_id();
	}

	~PerformanceSessionFixture() {
		set_crash_session(String());
		analytics->_swap_performance_for_testing(own);
		Dictionary choices;
		choices[TelemetryConsent::CATEGORY_USAGE] = false;
		choices[TelemetryConsent::CATEGORY_PERFORMANCE] = false;
		analytics->set_telemetry_consent(choices);
		analytics->_reset_for_testing();
		PerformanceFixture::set("require_user_consent", asked);
	}

	static void set_crash_session(const String &p_session) {
#ifdef MODULE_CRASH_REPORTER_ENABLED
		if (CrashReporter::get_singleton()) {
			CrashReporter::get_singleton()->_set_context_session_for_testing(p_session);
		}
#endif
	}

	static String get_crash_session() {
#ifdef MODULE_CRASH_REPORTER_ENABLED
		if (CrashReporter::get_singleton()) {
			return CrashReporter::get_singleton()->get_session_id();
		}
#endif
		return String();
	}

	// With the real clock, because Analytics uses it too.
	void measure() {
		for (int i = 0; i < 10; i++) {
			OS::get_singleton()->delay_usec(1000);
			test.now = OS::get_singleton()->get_ticks_usec();
			test.metrics.process(test.now, 1);
		}
	}

	// The number of each stored window with frame times.
	Vector<String> numbers() {
		Vector<String> out;
		const TypedArray<Dictionary> rows = test.rows();
		for (int i = 0; i < rows.size(); i++) {
			const Dictionary row = rows[i];
			if (String(row["windows"]).contains("\"frame_time\"")) {
				const Dictionary batch = JSON::parse_string(String(row["batch"]) + "}");
				out.push_back(String(batch["session_id"]));
			}
		}
		return out;
	}
};
#endif

void test_performance_reset_install_id() {
#ifdef ANALYTICS_ENABLED
	REQUIRE(Analytics::get_singleton() != nullptr);
	for (const bool context : { false, true }) {
		PerformanceSessionFixture run("performance_reset", context);
		run.measure();
		run.test.metrics.close_window(run.test.now, true);
		REQUIRE(run.numbers().size() == 1); // One waits on disk, and the next is still open.
		CHECK(run.numbers()[0] == run.session);
		run.measure();
		CHECK(run.analytics->reset_install_id() == OK);
		CHECK(run.get_crash_session() != run.session);
		// The new install ID would be sent with the old number otherwise.
		CHECK(run.test.rows().is_empty());

		CHECK(run.test.metrics.get_groups() != 0);
		run.measure();
		run.test.metrics.close_window(run.test.now, true);
		const Vector<String> numbers = run.numbers();
		REQUIRE(numbers.size() == 1);
		CHECK(numbers[0].length() == 32);
		CHECK(numbers[0] != run.session);
	}
#else
	CHECK(Analytics::get_singleton() != nullptr);
#endif
}

void test_performance_delete_my_data() {
#ifdef ANALYTICS_ENABLED
	REQUIRE(Analytics::get_singleton() != nullptr);
	for (const bool context : { false, true }) {
		PerformanceSessionFixture run("performance_delete", context);
		run.measure();
		run.test.metrics.close_window(run.test.now, true);
		REQUIRE(run.numbers().size() == 1); // One waits on disk, and the next is still open.
		CHECK(run.numbers()[0] == run.session);
		run.measure();
		CHECK(run.analytics->delete_my_data() == OK);
		CHECK(run.get_crash_session() != run.session);
		CHECK(run.test.rows().is_empty());

		// Measuring goes on, and nothing leads back to the deleted session.
		CHECK(run.test.metrics.get_groups() != 0);
		run.measure();
		run.test.metrics.close_window(run.test.now, true);
		const Vector<String> numbers = run.numbers();
		REQUIRE(numbers.size() == 1);
		CHECK(numbers[0].length() == 32);
		CHECK(numbers[0] != run.session);
	}
#else
	CHECK(Analytics::get_singleton() != nullptr);
#endif
}

void test_performance_delete_held_file() {
	// Only Windows refuses to delete a file that is open.
#if defined(ANALYTICS_ENABLED) && defined(WINDOWS_ENABLED)
	REQUIRE(Analytics::get_singleton() != nullptr);
	Ref<TCPServer> server;
	server.instantiate();
	REQUIRE(server->listen(0, IPAddress("127.0.0.1")) == OK);
	PerformanceSessionFixture run("performance_held", false);
	run.measure();
	run.test.metrics.close_window(run.test.now, true);
	REQUIRE(run.numbers().size() == 1);
	const String path = AnalyticsQueue::events_path(run.test.metrics.get_directory());
	Ref<FileAccess> held = FileAccess::open(path, FileAccess::READ);
	REQUIRE(held.is_valid());
	ERR_PRINT_OFF;
	CHECK(run.analytics->delete_my_data() == OK);
	REQUIRE(FileAccess::exists(path));

	// Nothing is added to the old file, and nothing is sent from it.
	PerformanceFixture::set("endpoint", vformat("http://127.0.0.1:%d/v1/events", server->get_local_port()));
	REQUIRE(run.analytics->get_endpoint().begins_with("http://127.0.0.1:"));
	run.measure();
	run.test.metrics.close_window(run.test.now, true);
	CHECK(run.numbers().size() == 1);
	run.test.metrics.send(run.test.now);
	OS::get_singleton()->delay_usec(50000);
	CHECK(!server->is_connection_available());
	ERR_PRINT_ON;
	PerformanceFixture::set("endpoint", String());

	// Once the file is free, it goes before the next window is stored.
	held.unref();
	run.measure();
	run.test.metrics.close_window(run.test.now, true);
	const Vector<String> numbers = run.numbers();
	REQUIRE(numbers.size() == 1);
	CHECK(numbers[0].length() == 32);
	CHECK(numbers[0] != run.session);
	server->stop();
#else
	CHECK(Analytics::get_singleton() != nullptr);
#endif
}

void test_performance_refused() {
#ifdef ANALYTICS_ENABLED
	for (int code : { 400, 401, 403, 404, 410, 413 }) {
		CHECK(AnalyticsHTTP::is_final_refusal(code));
	}
	for (int code : { 0, 202, 302, 408, 425, 429, 500, 503 }) {
		CHECK(!AnalyticsHTTP::is_final_refusal(code));
	}

	Ref<TCPServer> server;
	server.instantiate();
	REQUIRE(server->listen(0, IPAddress("127.0.0.1")) == OK);
	PerformanceFixture test("performance_refused", true);
	PerformanceFixture::set("endpoint", vformat("http://127.0.0.1:%d/v1/events", server->get_local_port()));
	// A build with a fixed endpoint must not send test data there.
	REQUIRE(Analytics::get_singleton()->get_endpoint().begins_with("http://127.0.0.1:"));
	test.metrics.refresh(test.now);
	test.frames(100, 1);
	test.metrics.close_window(test.now, true);
	REQUIRE(test.rows().size() == 1);

	// A limit passes, so the window waits for another try.
	const auto step = [&test]() {
		test.frames(1, 1);
		return test.metrics.get_groups() == 0;
	};
	test.metrics.send(test.now);
	CHECK(analytics_answer_once(server, "429 Too Many Requests", step).begins_with("POST /v1/metrics HTTP/1.1"));
	CHECK(test.metrics.get_groups() != 0);
	CHECK(test.rows().size() == 1);

	// 403 stays the same: a school project does not become another one.
	test.metrics.cancel_send();
	test.metrics.send(test.now);
	ERR_PRINT_OFF;
	CHECK(analytics_answer_once(server, "403 Forbidden", step).begins_with("POST /v1/metrics HTTP/1.1"));
	ERR_PRINT_ON;
	CHECK(test.metrics.get_groups() == 0);
	CHECK(!DirAccess::dir_exists_absolute(test.metrics.get_directory()));

	// Nothing starts again in this run, even if the player chooses again.
	TelemetryConsent::set_category(TelemetryConsent::CATEGORY_PERFORMANCE, TelemetryConsent::STATE_DECLINED);
	test.metrics.refresh(test.now);
	TelemetryConsent::set_category(TelemetryConsent::CATEGORY_PERFORMANCE, TelemetryConsent::STATE_ACCEPTED);
	test.frames(20000, 1);
	CHECK(test.metrics.get_groups() == 0);
	CHECK(!DirAccess::dir_exists_absolute(test.metrics.get_directory()));
	OS::get_singleton()->delay_usec(50000);
	CHECK(!server->is_connection_available());
	server->stop();
#else
	CHECK(Analytics::get_singleton() != nullptr);
#endif
}

void test_performance_cost() {
#ifdef ANALYTICS_ENABLED
	PerformanceFixture test("performance_cost", true);
	constexpr int count = 3600 * 60;
	const uint64_t start = OS::get_singleton()->get_ticks_usec();
	for (int i = 0; i < count; i++) {
		// Uneven frames fill more buckets than a steady game would.
		test.frames(1, 1 + i / (count / 4), 9000 + (i * 7919ull) % 16000 + (i % 1000 == 0 ? 120000 : 0));
	}
	const double usec = double(OS::get_singleton()->get_ticks_usec() - start) / count;
	test.metrics.close_window(test.now, true);
	const TypedArray<Dictionary> rows = test.rows();
	int bytes = 0;
	for (int i = 0; i < rows.size(); i++) {
		// Counts the shared part for each window, although one request carries several.
		const Dictionary row = rows[i];
		bytes += String(row["batch"]).utf8().length() + String(row["windows"]).utf8().length() + 16;
	}
	MESSAGE(vformat("%.3f usec per frame, %d bytes in %d windows for one hour.", usec, bytes, rows.size()).utf8().get_data());
	CHECK(rows.size() >= 60);
	CHECK(bytes < PerformanceMetrics::MAX_BYTES_PER_HOUR);
	CHECK(usec < 50.0);
#else
	CHECK(Analytics::get_singleton() != nullptr);
#endif
}

void test_performance_custom() {
#ifdef ANALYTICS_ENABLED
	PerformanceFixture test("performance_custom", true);
	for (const char *group : { "frame", "cpu_gpu", "rendering", "memory", "network", "loading" }) {
		PerformanceFixture::set("performance/" + String(group), false);
	}
	const auto add = [&test](PerformanceMetrics::CustomType p_type, const String &p_name, double p_value, const String &p_unit = "count", const Dictionary &p_attributes = Dictionary()) {
		return test.metrics.add_custom(test.now, p_type, p_name, p_value, p_unit, p_attributes);
	};
	Dictionary shared;
	shared["difficulty"] = "hard";
	shared["level"] = 1;
	Dictionary own;
	own["level"] = 7;

	// The first value comes before the first frame.
	CHECK(test.metrics.set_custom_attributes(shared));
	CHECK(add(PerformanceMetrics::CUSTOM_COUNTER, "shots", 1234567.0, "count", own));
	CHECK(add(PerformanceMetrics::CUSTOM_COUNTER, "shots", 2.0, "count", own));
	CHECK(add(PerformanceMetrics::CUSTOM_GAUGE, "height", -4.0, "m"));
	CHECK(add(PerformanceMetrics::CUSTOM_GAUGE, "height", 10.5, "m"));
	for (const double value : { 12.0, 15.0, 18.0, 21.0 }) {
		CHECK(add(PerformanceMetrics::CUSTOM_DISTRIBUTION, "load_time", value, "ms"));
	}
	test.metrics.close_window(test.now, true);
	REQUIRE(test.rows().size() == 1);
	CHECK(int(Dictionary(test.rows()[0])["count"]) == 3);
	const Dictionary shots = PerformanceFixture::find(test.rows()[0], "shots");
	CHECK(String(shots["type"]) == "counter");
	CHECK(int(shots["count"]) == 2);
	CHECK(double(shots["sum"]) == 1234569.0);
	CHECK(int(Dictionary(shots["attributes"])["level"]) == 7);
	CHECK(String(Dictionary(shots["attributes"])["difficulty"]) == "hard");
	CHECK(Dictionary(shots["attributes"]).size() == 2);
	const Dictionary height = PerformanceFixture::find(test.rows()[0], "height");
	CHECK(String(height["type"]) == "gauge");
	CHECK(double(height["min"]) == -4.0);
	CHECK(double(height["max"]) == 10.5);
	CHECK(double(height["sum"]) == 6.5);
	const Dictionary load_time = PerformanceFixture::find(test.rows()[0], "load_time");
	CHECK(String(load_time["unit"]) == "ms");
	CHECK(Array(load_time["buckets"]).size() == 4);

	// The service would refuse these.
	ERR_PRINT_OFF;
	CHECK(!add(PerformanceMetrics::CUSTOM_COUNTER, "Shots", 1.0));
	CHECK(!add(PerformanceMetrics::CUSTOM_COUNTER, "", 1.0));
	CHECK(!add(PerformanceMetrics::CUSTOM_COUNTER, "a", -1.0));
	CHECK(!add(PerformanceMetrics::CUSTOM_COUNTER, "a", 1.0, "Big Unit"));
	CHECK(!add(PerformanceMetrics::CUSTOM_GAUGE, "a", NAN));
	CHECK(!add(PerformanceMetrics::CUSTOM_GAUGE, "a", 1e16));
	CHECK(!add(PerformanceMetrics::CUSTOM_GAUGE, "shots", 1.0));
	CHECK(!add(PerformanceMetrics::CUSTOM_COUNTER, "shots", 1.0, "ms"));
	Dictionary wrong;
	wrong["Bad Key"] = 1;
	CHECK(!add(PerformanceMetrics::CUSTOM_GAUGE, "a", 1.0, "count", wrong));
	wrong.clear();
	wrong["list"] = Array();
	CHECK(!add(PerformanceMetrics::CUSTOM_GAUGE, "a", 1.0, "count", wrong));
	wrong.clear();
	for (int i = 0; i < 9; i++) {
		wrong["k" + itos(i)] = i;
	}
	CHECK(!add(PerformanceMetrics::CUSTOM_GAUGE, "a", 1.0, "count", wrong));
	CHECK(!test.metrics.set_custom_attributes(wrong));

	// Many different attributes go into several rows that each fit a request.
	AnalyticsQueue::clear(test.metrics.get_directory());
	int kept = 0;
	for (int i = 0; i < 100; i++) {
		Dictionary attributes;
		attributes["text"] = String("x").repeat(1000) + itos(i);
		kept += add(PerformanceMetrics::CUSTOM_GAUGE, "many", i, "count", attributes);
	}
	ERR_PRINT_ON;
	CHECK(kept == PerformanceMetrics::MAX_CUSTOM);
	test.metrics.close_window(test.now, true);
	int stored = 0;
	CHECK(test.rows().size() > 1);
	for (int i = 0; i < test.rows().size(); i++) {
		const Dictionary row = test.rows()[i];
		stored += int(row["count"]);
		CHECK(String(row["windows"]).utf8().length() < PerformanceMetrics::MAX_BATCH_BYTES / 2);
	}
	CHECK(stored == kept);

	// A no deletes everything, and the switch in the project counts too.
	CHECK(add(PerformanceMetrics::CUSTOM_COUNTER, "shots", 1.0));
	TelemetryConsent::set_category(TelemetryConsent::CATEGORY_PERFORMANCE, TelemetryConsent::STATE_DECLINED);
	test.metrics.refresh(test.now);
	CHECK(!add(PerformanceMetrics::CUSTOM_COUNTER, "shots", 1.0));
	CHECK(!DirAccess::dir_exists_absolute(test.metrics.get_directory()));
	TelemetryConsent::set_category(TelemetryConsent::CATEGORY_PERFORMANCE, TelemetryConsent::STATE_ACCEPTED);
	PerformanceFixture::set("performance/custom", false);
	test.metrics.refresh(test.now);
	CHECK(!add(PerformanceMetrics::CUSTOM_COUNTER, "shots", 1.0));
#else
	CHECK(Analytics::get_singleton() != nullptr);
#endif
}

void test_performance_write() {
#ifdef ANALYTICS_ENABLED
	PerformanceFixture test("performance_write", true);
	// The player says no while a closed window may still be on its way to the disk.
	test.frames(100, 1);
	test.metrics.close_window(test.now, true);
	TelemetryConsent::set_category(TelemetryConsent::CATEGORY_PERFORMANCE, TelemetryConsent::STATE_DECLINED);
	test.metrics.refresh(test.now);
	CHECK(!DirAccess::dir_exists_absolute(test.metrics.get_directory()));

	// Two windows close right after each other and the game quits. Nothing is lost.
	TelemetryConsent::set_category(TelemetryConsent::CATEGORY_PERFORMANCE, TelemetryConsent::STATE_ACCEPTED);
	test.metrics.refresh(test.now);
	test.frames(100, 1);
	test.metrics.close_window(test.now, true);
	test.frames(100, 1);
	test.metrics.shutdown(test.now);
	// Read without waiting: shutdown() returns when everything is on disk.
	CHECK(AnalyticsQueue::load(test.metrics.get_directory()).size() == 2);
	AnalyticsQueue::clear(test.metrics.get_directory());
#endif
}

#if defined(ANALYTICS_ENABLED) && defined(THREADS_ENABLED)
struct BusyWorkers {
	SafeFlag release;
	SafeNumeric<int> gave_up;

	// Ends by itself after a while, so that a fault fails the test and does not hang it.
	static void work(void *p_self) {
		BusyWorkers *self = static_cast<BusyWorkers *>(p_self);
		const uint64_t end = OS::get_singleton()->get_ticks_msec() + 20000;
		while (!self->release.is_set()) {
			if (OS::get_singleton()->get_ticks_msec() > end) {
				self->gave_up.increment();
				return;
			}
			OS::get_singleton()->delay_usec(1000);
		}
	}
};
#endif

void test_performance_busy_workers() {
#if defined(ANALYTICS_ENABLED) && defined(THREADS_ENABLED)
	PerformanceFixture test("performance_busy_workers", true);
	// The game keeps every place for low priority tasks busy, and more of them wait.
	BusyWorkers busy;
	Vector<WorkerThreadPool::TaskID> tasks;
	for (int i = 0; i < WorkerThreadPool::get_singleton()->get_thread_count(); i++) {
		tasks.push_back(WorkerThreadPool::get_singleton()->add_native_task(&BusyWorkers::work, &busy, false, "Busy game"));
	}

	for (int i = 0; i < 3; i++) {
		test.frames(100, 1);
		test.metrics.close_window(test.now, true);
	}
	// They reach the disk by themselves.
	const uint64_t end = OS::get_singleton()->get_ticks_msec() + 10000;
	while (test.metrics.is_writing() && OS::get_singleton()->get_ticks_msec() < end) {
		OS::get_singleton()->delay_usec(1000);
	}
	REQUIRE(!test.metrics.is_writing());
	CHECK(AnalyticsQueue::load(test.metrics.get_directory()).size() == 3);

	// Nor does a withdrawn consent or the end of the game wait for the game's tasks.
	test.frames(100, 1);
	test.metrics.close_window(test.now, true);
	TelemetryConsent::set_category(TelemetryConsent::CATEGORY_PERFORMANCE, TelemetryConsent::STATE_DECLINED);
	test.metrics.refresh(test.now);
	CHECK(!DirAccess::dir_exists_absolute(test.metrics.get_directory()));
	TelemetryConsent::set_category(TelemetryConsent::CATEGORY_PERFORMANCE, TelemetryConsent::STATE_ACCEPTED);
	test.metrics.refresh(test.now);
	test.frames(100, 1);
	test.metrics.shutdown(test.now);
	CHECK(AnalyticsQueue::load(test.metrics.get_directory()).size() == 1);
	AnalyticsQueue::clear(test.metrics.get_directory());

	CHECK(busy.gave_up.get() == 0);
	busy.release.set();
	for (const WorkerThreadPool::TaskID task : tasks) {
		WorkerThreadPool::get_singleton()->wait_for_task_completion(task);
	}
#endif
}
