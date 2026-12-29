/**************************************************************************/
/*  performance_metrics.cpp                                               */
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

#include "performance_metrics.h"

#include "analytics.h"
#include "analytics_http.h"
#include "analytics_queue.h"
#include "process_memory.h"

#include "core/config/app_identity.h"
#include "core/config/engine.h"
#include "core/config/project_settings.h"
#include "core/config/telemetry_consent.h"
#include "core/crypto/crypto_core.h"
#include "core/debugger/engine_debugger.h"
#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "core/io/json.h"
#include "core/math/math_funcs.h"
#include "core/object/object.h"
#include "core/os/os.h"
#include "core/os/time.h"
#include "main/performance.h"
#include "scene/main/multiplayer_api.h"
#include "scene/main/multiplayer_peer.h"
#include "scene/main/node.h"
#include "scene/main/scene_tree.h"
#include "scene/main/window.h"
#include "servers/display/display_server.h"
#include "servers/rendering/rendering_server.h"

#ifdef RD_ENABLED
#include "servers/rendering/rendering_device.h"
#endif

#include "modules/modules_enabled.gen.h"

#ifdef MODULE_CRASH_REPORTER_ENABLED
#include "modules/crash_reporter/crash_reporter.h"
#endif

static constexpr uint64_t SECOND = 1000000;
static constexpr uint64_t SEND_INTERVAL = 120 * SECOND;
static constexpr int MAX_WINDOWS_PER_MINUTE = 30;
static constexpr int MAX_METRICS_PER_WINDOW = 200;
static constexpr int MAX_ATTRIBUTES = 8;
static constexpr double MAX_CUSTOM_VALUE = 1e15;
static constexpr double HITCH_MSEC[3] = { 50.0, 100.0, 500.0 };
// V-Sync never gives frames of exactly the same length. Only a frame that is
// clearly too long counts as over budget.
static constexpr double BUDGET_TOLERANCE = 1.2;

static const char *CUSTOM_TYPES[3] = { "counter", "gauge", "distribution" };
static const char *HITCH_NAMES[3] = { "frame_hitch_50ms", "frame_hitch_100ms", "frame_hitch_500ms" };

static String _random_id() {
	uint8_t bytes[16];
	if (CryptoCore::generate_random(bytes, sizeof(bytes)) != OK) {
		return String();
	}
	return String::hex_encode_buffer(bytes, sizeof(bytes));
}

// Six digits are far more than the service needs, and keep a window small.
static double _rounded(double p_value) {
	if (p_value == 0.0) {
		return 0.0;
	}
	const double step = Math::pow(10.0, Math::floor(Math::log(Math::abs(p_value)) / Math::log(10.0)) - 5.0);
	return step >= 1.0 ? Math::round(p_value / step) * step : Math::round(p_value / step) / Math::round(1.0 / step);
}

// Starts with a letter, then lowercase letters, digits, underscores and what
// p_extra allows. The service refuses every other name.
static bool _is_plain_name(const String &p_text, int p_length, char32_t p_extra) {
	if (p_text.is_empty() || p_text.length() > p_length || !is_ascii_lower_case(p_text[0])) {
		return false;
	}
	for (int i = 1; i < p_text.length(); i++) {
		const char32_t c = p_text[i];
		if (!is_ascii_lower_case(c) && !is_digit(c) && c != '_' && (c != p_extra || p_extra == 0)) {
			return false;
		}
	}
	return true;
}

static bool _is_unit(const String &p_text) {
	if (p_text.is_empty() || p_text.length() > 24) {
		return false;
	}
	for (int i = 0; i < p_text.length(); i++) {
		const char32_t c = p_text[i];
		if (!is_ascii_lower_case(c) && !is_digit(c) && c != '%' && c != '/' && c != '_') {
			return false;
		}
	}
	return true;
}

static int64_t _nearest(int64_t p_value, std::initializer_list<int> p_steps) {
	int64_t best = 0;
	for (int step : p_steps) {
		if (best == 0 || Math::abs(step - p_value) < Math::abs(best - p_value)) {
			best = step;
		}
	}
	return best;
}

static bool _is_headless() {
	return !DisplayServer::get_singleton() || DisplayServer::get_singleton()->get_name() == "headless";
}

PerformanceMetrics::~PerformanceMetrics() {
	_stop_writer();
	cancel_send();
}

String PerformanceMetrics::get_directory() const {
	const String base = analytics->get_queue_directory();
	return base.is_empty() ? String() : base.path_join("performance");
}

String PerformanceMetrics::metrics_endpoint(const String &p_endpoint) {
	const String events = AnalyticsHTTP::normalize_endpoint(p_endpoint);
	const int query = events.find("?");
	const String address = query < 0 ? events : events.substr(0, query);
	// An own server with another path takes events only.
	if (!address.ends_with("/v1/events") && !address.ends_with("/v1/public/events")) {
		return String();
	}
	return address.trim_suffix("events") + "metrics" + (query < 0 ? String() : events.substr(query));
}

// Keeps only the version from what the graphics API says about the driver, such as
// "3.3.0 NVIDIA 560.94", "Mesa 24.2.8-1ubuntu1" or "31.0.15.6094".
String PerformanceMetrics::driver_version(const String &p_text, const String &p_adapter, bool p_opengl) {
	// These name themselves, not the driver below them.
	if (p_text.contains("ANGLE") || p_text.contains("WebGL")) {
		return String();
	}
	bool api_version = p_opengl; // OpenGL puts its own version first.
	const int length = p_text.length();
	for (int i = 0; i < length;) {
		if (!is_digit(p_text[i])) {
			i++;
			continue;
		}
		const int start = i;
		while (i < length && (is_digit(p_text[i]) || (p_text[i] == '.' && i + 1 < length && is_digit(p_text[i + 1])))) {
			i++;
		}
		String version = p_text.substr(start, i - start);
		// Mali drivers are called r32p1.
		if (start > 0 && p_text[start - 1] == 'r' && i + 1 < length && p_text[i] == 'p' && is_digit(p_text[i + 1])) {
			int end = i + 1;
			while (end < length && is_digit(p_text[end])) {
				end++;
			}
			return p_text.substr(start - 1, end - start + 1).left(32);
		}
		if (!version.contains_char('.')) {
			continue;
		}
		if (api_version) {
			api_version = false;
			continue;
		}
		// Windows calls NVIDIA's 560.94 "31.0.15.6094".
		const PackedStringArray parts = version.split(".");
		if (parts.size() == 4 && p_adapter.containsn("nvidia")) {
			const String digits = (parts[2] + parts[3].lpad(4, "0")).right(5);
			if (digits.length() == 5) {
				version = digits.left(3) + "." + digits.right(2);
			}
		}
		return version.left(32);
	}
	return String();
}

// A card's full name says more about a player than a developer needs. Cards of
// one generation behave alike, and the service takes 64 families for a game.
String PerformanceMetrics::gpu_family(const String &p_adapter) {
	const String name = p_adapter.to_lower().replace("(r)", "").replace("(tm)", "").replace("-", " ");
	if (name.strip_edges().is_empty()) {
		return String();
	}
	// The number that follows a series name, such as 4070 in "RTX 4070 Ti".
	auto series = [&name](const char *p_label, const char *p_family, int p_keep) -> String {
		const int at = name.find(p_label);
		if (at < 0) {
			return String();
		}
		int i = at + strlen(p_label);
		while (i < name.length() && !is_digit(name[i])) {
			i++;
		}
		String digits;
		while (i < name.length() && is_digit(name[i])) {
			digits += name[i++];
		}
		return digits.is_empty() ? String(p_family) : String(p_family) + " " + digits.left(MAX(digits.length() - p_keep, 1));
	};
	struct Family {
		const char *label;
		const char *family;
		int dropped_digits;
	};
	static const Family families[] = {
		{ "rtx a", "nvidia workstation", 99 },
		{ "rtx", "rtx", 2 },
		{ "gtx", "gtx", 2 },
		{ "geforce mx", "geforce mx", 2 },
		{ "radeon rx", "radeon rx", 3 },
		{ "adreno", "adreno", 2 },
		{ "mali g", "mali g", 1 },
		{ "mali t", "mali t", 2 },
		{ "xclipse", "xclipse", 2 },
		{ "apple m", "apple m", 0 },
		{ "apple a", "apple a", 0 },
		{ "powervr", "powervr", 99 },
	};
	for (const Family &family : families) {
		const String found = series(family.label, family.family, family.dropped_digits);
		if (!found.is_empty()) {
			return family.dropped_digits == 99 ? String(family.family) : found;
		}
	}
	for (const char *known : { "steam deck", "vangogh", "llvmpipe", "swiftshader", "microsoft basic render", "intel arc", "iris", "uhd graphics", "hd graphics", "radeon", "quadro", "nvidia", "amd", "intel", "apple", "mali", "adreno" }) {
		if (name.contains(known)) {
			return known;
		}
	}
	return "other";
}

void PerformanceMetrics::_forget() {
	// What is not on disk yet must not get there any more.
	{
		MutexLock lock(rows_mutex);
		closed_rows.clear();
	}
	// A write that is still running would bring the file back.
	wait_for_write();
	cancel_send();
	_measure_viewport(false);
	_restart(0, true);
	loading.clear();
	gate.reset();
	retries = 0;
	const String dir = get_directory();
	if (!dir.is_empty() && DirAccess::dir_exists_absolute(dir)) {
		AnalyticsQueue::clear(dir);
		// Another program can hold the file. Try again on the next refresh.
		started = DirAccess::remove_absolute(dir) == OK;
		if (FileAccess::exists(AnalyticsQueue::events_path(dir))) {
			MutexLock lock(rows_mutex);
			forget_dir = dir;
			forget_left.set();
		}
	}
}

void PerformanceMetrics::refresh(uint64_t p_now) {
	int wanted = 0;
#ifdef ANALYTICS_ENABLED
	const bool in_editor = Engine::get_singleton() && Engine::get_singleton()->is_editor_hint();
	// A player who has not chosen has not agreed, whatever the project asks for.
	if (!in_editor && !stopped && !refused && bool(GLOBAL_GET("application/analytics/enabled")) &&
			TelemetryConsent::is_category_allowed(TelemetryConsent::CATEGORY_PERFORMANCE, true)) {
		struct Switch {
			const char *setting;
			Group group;
		};
		static const Switch switches[] = {
			{ "application/analytics/performance/frame", GROUP_FRAME },
			{ "application/analytics/performance/cpu_gpu", GROUP_CPU_GPU },
			{ "application/analytics/performance/rendering", GROUP_RENDERING },
			{ "application/analytics/performance/memory", GROUP_MEMORY },
			{ "application/analytics/performance/network", GROUP_NETWORK },
			{ "application/analytics/performance/loading", GROUP_LOADING },
			{ "application/analytics/performance/custom", GROUP_CUSTOM },
		};
		for (const Switch &item : switches) {
			wanted |= bool(GLOBAL_GET(item.setting)) ? int(item.group) : 0;
		}
		if (_is_headless()) {
			wanted &= GROUP_MEMORY | GROUP_NETWORK | GROUP_LOADING | GROUP_CUSTOM;
		}
	}
#endif
	if (wanted == groups && started) {
		refresh_session(p_now);
		return;
	}
	started = true;
	const int before = groups;
	groups = wanted;
	// What happened while a group was off must not count once it is on again.
	last_sample = 0;
	last_compilations = -1.0;
	last_peer = ObjectID();
	if (!groups) {
		_forget();
		return;
	}
	if (!before) {
		_restart(p_now, true);
		session_id = _random_id();
		shared_session = String();
		refresh_session(p_now);
		next_send = p_now + 10 * SECOND; // What the last run left behind.
	}
	_measure_viewport(groups & GROUP_CPU_GPU);
}

void PerformanceMetrics::refresh_session(uint64_t p_now) {
	String crash_session;
#ifdef MODULE_CRASH_REPORTER_ENABLED
	// The same number in a crash report leads from a slow window to its crash.
	if (CrashReporter::get_singleton()) {
		crash_session = CrashReporter::get_singleton()->get_session_id();
	}
#endif
	use_session(p_now, analytics->get_performance_session_id(crash_session));
}

void PerformanceMetrics::use_session(uint64_t p_now, const String &p_shared) {
	if (!groups || p_shared == shared_session) {
		return;
	}
	// Changed first, because the filter of the window can lead back to here.
	shared_session = p_shared;
	const String next = p_shared.is_empty() ? _random_id() : p_shared;
	close_window(p_now, true);
	if (shared_session == p_shared) {
		session_id = next;
	}
}

void PerformanceMetrics::forget_unsent(uint64_t p_now) {
	_forget();
	session_id = _random_id();
	shared_session = String();
	if (!groups) {
		return;
	}
	last_sample = 0;
	last_compilations = -1.0;
	last_peer = ObjectID();
	_restart(p_now, true);
	_measure_viewport(groups & GROUP_CPU_GPU);
	refresh_session(p_now);
}

void PerformanceMetrics::_measure_viewport(bool p_enable) {
	if (p_enable == measuring_viewport || !RenderingServer::get_singleton() || !SceneTree::get_singleton()) {
		return;
	}
	Window *root = SceneTree::get_singleton()->get_root();
	if (root) {
		RenderingServer::get_singleton()->viewport_set_measure_render_time(root->get_viewport_rid(), p_enable);
		measuring_viewport = p_enable;
	}
}

void PerformanceMetrics::_restart(uint64_t p_now, bool p_levels) {
	frames.clear();
	memset(hitches, 0, sizeof(hitches));
	over_budget = 0;
	frame_start = p_now;
	if (p_levels) {
		levels.clear();
		custom.clear();
		level_start = p_now;
	}
}

void PerformanceMetrics::process(uint64_t p_now, uint64_t p_scene) {
	if (stopped) {
		return;
	}
	if (request) {
		_poll_request(p_now);
	}
	const bool first = !first_frame_seen;
	first_frame_seen = true;
	const bool tick = p_now >= next_tick;
	if (tick) {
		next_tick = p_now + SECOND;
		refresh(p_now);
	}
	if (!groups) {
		return;
	}
	const PerformanceFrameGate::Result step = gate.step(p_now, p_scene);
	switch (step.kind) {
		case PerformanceFrameGate::FRAME: {
			if (groups & GROUP_FRAME) {
				frames.add(step.msec);
				for (int i = 0; i < 3; i++) {
					hitches[i] += step.msec > HITCH_MSEC[i];
				}
				over_budget += step.msec > budget_msec * BUDGET_TOLERANCE;
			}
		} break;
		case PerformanceFrameGate::SCENE_CHANGED: {
			close_window(p_now, true);
			const Node *scene = ObjectDB::get_instance<Node>(ObjectID(p_scene));
			// Only a path inside the project. A game can set any text here, and a
			// path on the player's disk can hold their name.
			scene_path = scene && scene->get_scene_file_path().begins_with("res://") ? scene->get_scene_file_path().left(128) : String();
			if ((groups & GROUP_LOADING) && step.msec > 0.0) {
				PerformanceHistogram value;
				value.add(step.msec);
				loading.push_back(_distribution("scene_load_time", "ms", p_now, p_now, value));
			}
		} break;
		default:
			break;
	}
	if (first && (groups & GROUP_LOADING)) {
		PerformanceHistogram value;
		value.add(p_now / 1000.0);
		loading.push_back(_distribution("time_to_first_frame", "ms", p_now, p_now, value));
	}
	if (!tick || gate.is_background()) {
		return;
	}
	_sample(p_now);
	const uint64_t frame_window = uint64_t(MAX(int(GLOBAL_GET("application/analytics/performance/frame_window_sec")), 10)) * SECOND;
	const uint64_t level_window = uint64_t(MAX(int(GLOBAL_GET("application/analytics/performance/level_window_sec")), 10)) * SECOND;
	if (p_now - level_start >= level_window) {
		close_window(p_now, true);
	} else if (p_now - frame_start >= frame_window) {
		close_window(p_now, false);
	}
	if (!request && p_now >= next_send && !is_writing()) {
		send(p_now);
	}
}

void PerformanceMetrics::_level(const char *p_name, const char *p_unit, double p_value, bool p_counter) {
	Level *level = levels.getptr(p_name);
	if (!level) {
		Level fresh;
		fresh.unit = p_unit;
		fresh.counter = p_counter;
		level = &levels.insert(p_name, fresh)->value;
	}
	level->value.add(p_value);
}

// Once a second. Asking the renderer more often can make it wait.
void PerformanceMetrics::_sample(uint64_t p_now) {
	const double seconds = last_sample != 0 && p_now > last_sample ? (p_now - last_sample) / double(SECOND) : 0.0;
	last_sample = p_now;
	if (groups & GROUP_FRAME) {
		const int limit = Engine::get_singleton()->get_max_fps();
		const DisplayServer *display = DisplayServer::get_singleton();
		const float refresh_rate = !_is_headless() && int(display->window_get_vsync_mode(DisplayServerEnums::MAIN_WINDOW_ID)) != 0 ? display->screen_get_refresh_rate() : 0.0f;
		budget_msec = 1000.0 / (limit > 0 ? double(limit) : (refresh_rate > 1.0f ? double(refresh_rate) : 60.0));
	}
	const Performance *monitors = Performance::get_singleton();
	if (monitors && (groups & GROUP_CPU_GPU)) {
		// The longest of the last second, as the engine's own monitors show it.
		_level("process_time", "ms", monitors->get_monitor(Performance::TIME_PROCESS) * 1000.0);
		_level("physics_time", "ms", monitors->get_monitor(Performance::TIME_PHYSICS_PROCESS) * 1000.0);
		_measure_viewport(true);
		if (measuring_viewport && SceneTree::get_singleton() && SceneTree::get_singleton()->get_root()) {
			RenderingServer *rendering = RenderingServer::get_singleton();
			const RID viewport = SceneTree::get_singleton()->get_root()->get_viewport_rid();
			_level("render_cpu_time", "ms", rendering->viewport_get_measured_render_time_cpu(viewport) + rendering->get_frame_setup_time_cpu());
			const double gpu = rendering->viewport_get_measured_render_time_gpu(viewport);
			// Zero means not measured. A minute for one frame is a broken clock.
			if (gpu > 0.0 && gpu < 60000.0) {
				_level("gpu_time", "ms", gpu);
			}
		}
	}
	if (monitors && (groups & GROUP_RENDERING) && RenderingServer::get_singleton()) {
		_level("draw_calls", "count", monitors->get_monitor(Performance::RENDER_TOTAL_DRAW_CALLS_IN_FRAME));
		_level("primitives", "count", monitors->get_monitor(Performance::RENDER_TOTAL_PRIMITIVES_IN_FRAME));
		_level("objects_drawn", "count", monitors->get_monitor(Performance::RENDER_TOTAL_OBJECTS_IN_FRAME));
		_level("video_memory", "bytes", monitors->get_monitor(Performance::RENDER_VIDEO_MEM_USED));
		_level("texture_memory", "bytes", monitors->get_monitor(Performance::RENDER_TEXTURE_MEM_USED));
		_level("buffer_memory", "bytes", monitors->get_monitor(Performance::RENDER_BUFFER_MEM_USED));
		double compilations = 0.0;
		for (Performance::Monitor monitor : { Performance::PIPELINE_COMPILATIONS_CANVAS, Performance::PIPELINE_COMPILATIONS_MESH, Performance::PIPELINE_COMPILATIONS_SURFACE, Performance::PIPELINE_COMPILATIONS_DRAW, Performance::PIPELINE_COMPILATIONS_SPECIALIZATION }) {
			compilations += monitors->get_monitor(monitor);
		}
		if (last_compilations >= 0.0 && compilations > last_compilations) {
			_level("shader_compiles", "count", compilations - last_compilations, true);
		}
		last_compilations = compilations;
	}
	if (groups & GROUP_MEMORY) {
		const uint64_t used = get_process_memory();
		if (used) {
			_level("process_memory", "bytes", double(used));
		}
	}
	if (monitors && (groups & GROUP_MEMORY)) {
		struct Item {
			const char *name;
			const char *unit;
			double value;
		};
		const Item items[] = {
			{ "static_memory", "bytes", monitors->get_monitor(Performance::MEMORY_STATIC) },
			{ "static_memory_peak", "bytes", monitors->get_monitor(Performance::MEMORY_STATIC_MAX) },
			{ "object_count", "count", monitors->get_monitor(Performance::OBJECT_COUNT) },
			{ "node_count", "count", monitors->get_monitor(Performance::OBJECT_NODE_COUNT) },
#ifdef DEBUG_ENABLED
			{ "orphan_nodes", "count", monitors->get_monitor(Performance::OBJECT_ORPHAN_NODE_COUNT) },
#endif
		};
		for (const Item &item : items) {
			// Release builds do not count static memory. Zero would look like a measurement.
			if (item.value > 0.0 || strcmp(item.unit, "count") == 0) {
				_level(item.name, item.unit, item.value);
			}
		}
	}
	if (groups & GROUP_NETWORK) {
		_sample_network(seconds);
	}
}

void PerformanceMetrics::_sample_network(double p_seconds) {
	SceneTree *tree = SceneTree::get_singleton();
	if (!tree) {
		return;
	}
	const Ref<MultiplayerAPI> multiplayer = tree->get_multiplayer();
	const Ref<MultiplayerPeer> peer = multiplayer.is_valid() ? multiplayer->get_multiplayer_peer() : Ref<MultiplayerPeer>();
	if (peer.is_null() || peer->is_class("OfflineMultiplayerPeer") || peer->get_connection_status() != MultiplayerPeer::CONNECTION_CONNECTED) {
		last_peer = ObjectID();
		return;
	}
	_level("network_peers", "count", multiplayer->get_peer_ids().size());
	MultiplayerPeer::NetworkStatistics now;
	if (!peer->get_network_statistics(now)) {
		return;
	}
	for (const MultiplayerPeer::NetworkStatistics::Remote &remote : now.remotes) {
		_level("ping", "ms", remote.ping_msec);
		_level("packet_loss", "percent", remote.packet_loss * 100.0);
	}
	const uint32_t traffic[4] = { now.bytes_sent, now.bytes_received, now.packets_sent, now.packets_received };
	static const char *names[4] = { "bytes_sent", "bytes_received", "packets_sent", "packets_received" };
	// A mesh adds up its hosts, so the totals jump when one joins or leaves.
	if (last_peer == peer->get_instance_id() && last_hosts == now.hosts && p_seconds > 0.0) {
		for (int i = 0; i < 4; i++) {
			// The totals are only read. Another reader may reset them.
			_level(names[i], i < 2 ? "bytes/s" : "packets/s", performance_counter_growth(last_traffic[i], traffic[i]) / p_seconds);
		}
	}
	last_peer = peer->get_instance_id();
	last_hosts = now.hosts;
	memcpy(last_traffic, traffic, sizeof(traffic));
}

Dictionary PerformanceMetrics::_metric(const String &p_name, const char *p_type, const char *p_unit, uint64_t p_start, uint64_t p_now, const PerformanceValue &p_value) const {
	const int64_t end = int64_t(Time::get_singleton()->get_unix_time_from_system());
	Dictionary metric;
	metric["id"] = _random_id();
	metric["name"] = p_name;
	metric["type"] = p_type;
	metric["unit"] = p_unit;
	metric["start"] = end - int64_t((p_now - MIN(p_start, p_now)) / SECOND);
	metric["end"] = end;
	metric["count"] = int64_t(p_value.count);
	metric["sum"] = _rounded(p_value.sum);
	metric["min"] = _rounded(p_value.lowest);
	metric["max"] = _rounded(p_value.highest);
	return metric;
}

Dictionary PerformanceMetrics::_distribution(const String &p_name, const char *p_unit, uint64_t p_start, uint64_t p_now, const PerformanceHistogram &p_values) const {
	Dictionary metric = _metric(p_name, "distribution", p_unit, p_start, p_now, p_values.value);
	Array buckets;
	for (int i = 0; i < PerformanceHistogram::BUCKET_COUNT; i++) {
		if (p_values.buckets[i]) {
			Array pair;
			pair.push_back(i);
			pair.push_back(int64_t(p_values.buckets[i]));
			buckets.push_back(pair);
		}
	}
	metric["buckets"] = buckets;
	return metric;
}

// The service keeps eight attribute names for a game, each with a few values.
// Steps instead of exact sizes also make a player's computer less unique.
Dictionary PerformanceMetrics::_attributes() const {
	Dictionary out;
	const OS *os = OS::get_singleton();
	out["cpu_cores"] = _nearest(os->get_processor_count(), { 1, 2, 4, 6, 8, 12, 16, 24, 32, 64 });
	const int64_t memory = int64_t(os->get_memory_info().get("physical", -1));
	if (memory > 0) {
		out["ram_gb"] = _nearest((memory + (1 << 29)) >> 30, { 1, 2, 3, 4, 6, 8, 12, 16, 24, 32, 48, 64, 128 });
	}
	if (!quality.is_empty()) {
		out["quality"] = quality;
	}
	if (_is_headless()) {
		return out;
	}
	const DisplayServer *display = DisplayServer::get_singleton();
	const Size2i size = display->window_get_size();
	out["resolution"] = itos(_nearest(MIN(size.x, size.y), { 360, 480, 540, 600, 720, 768, 800, 900, 1080, 1200, 1440, 1600, 2160 })) + "p";
	static const char *vsync[] = { "off", "on", "adaptive", "mailbox" };
	const int mode = int(display->window_get_vsync_mode(DisplayServerEnums::MAIN_WINDOW_ID));
	out["vsync"] = mode >= 0 && mode < 4 ? vsync[mode] : "other";
	out["max_fps"] = Engine::get_singleton()->get_max_fps();
	out["renderer"] = os->get_current_rendering_method();
	out["driver"] = os->get_current_rendering_driver_name();
	// A yes to the older words of the window did not name the driver version.
	if (bool(GLOBAL_GET("application/analytics/performance/gpu_driver")) &&
			TelemetryConsent::get_window_text(TelemetryConsent::CATEGORY_PERFORMANCE) >= 2 && RenderingServer::get_singleton()) {
		const RenderingServer *rendering = RenderingServer::get_singleton();
		String text = rendering->get_video_adapter_api_version();
		bool opengl = true;
#ifdef RD_ENABLED // Web builds have no RenderingDevice.
		if (const RenderingDevice *device = RenderingDevice::get_singleton()) {
			text = device->get_device_driver_version();
			opengl = false;
		}
#endif
		const String version = driver_version(text, rendering->get_video_adapter_name(), opengl);
		if (!version.is_empty()) {
			out["gpu_driver"] = version;
		}
	}
	return out;
}

// Says each problem once, because a value can come in every frame.
bool PerformanceMetrics::_custom_problem(const String &p_text) {
	if (custom_problems.size() < 50 && !custom_problems.has(p_text)) {
		custom_problems.insert(p_text);
		WARN_PRINT("Analytics: metric " + p_text + ".");
	}
	return false;
}

String PerformanceMetrics::_attribute_problem(const Dictionary &p_attributes) {
	const Array keys = p_attributes.keys();
	for (int i = 0; i < keys.size(); i++) {
		if (!_is_plain_name(keys[i], 32, 0)) {
			return "an attribute name starts with a letter and has only a-z, 0-9 and _";
		}
		const Variant value = p_attributes[keys[i]];
		const Variant::Type type = value.get_type();
		const bool number = type == Variant::FLOAT && Math::is_finite(double(value));
		if (!number && type != Variant::BOOL && type != Variant::INT && type != Variant::STRING && type != Variant::STRING_NAME) {
			return "an attribute is text, a number, true or false";
		}
	}
	return String();
}

bool PerformanceMetrics::set_custom_attributes(const Dictionary &p_attributes) {
	String problem = _attribute_problem(p_attributes);
	if (problem.is_empty() && p_attributes.size() > MAX_ATTRIBUTES) {
		problem = vformat("attributes: at most %d can go with every value", MAX_ATTRIBUTES);
	}
	if (!problem.is_empty()) {
		return _custom_problem(problem);
	}
	custom_attributes = p_attributes.duplicate();
	return true;
}

bool PerformanceMetrics::add_custom(uint64_t p_now, CustomType p_type, const String &p_name, double p_value, const String &p_unit, const Dictionary &p_attributes) {
	if (!started) {
		refresh(p_now); // An autoload can measure before the first frame.
	}
	if (!(groups & GROUP_CUSTOM) || gate.is_background()) {
		return false;
	}
	if (!_is_plain_name(p_name, 64, '.')) {
		return _custom_problem(p_name.left(64) + ": a name starts with a letter and has only a-z, 0-9, dots and _");
	}
	if (!_is_unit(p_unit)) {
		return _custom_problem(p_name + ": a unit has 1 to 24 characters such as ms, bytes or count");
	}
	if (!Math::is_finite(p_value) || Math::abs(p_value) > MAX_CUSTOM_VALUE) {
		return _custom_problem(p_name + ": the value is not an ordinary number");
	}
	if (p_type != CUSTOM_GAUGE && p_value < 0.0) {
		return _custom_problem(p_name + ": only gauge() takes a value below zero");
	}
	const String kind = String(CUSTOM_TYPES[p_type]) + " in " + p_unit;
	const String *known = custom_kinds.getptr(p_name);
	if (known && *known != kind) {
		return _custom_problem(vformat("%s: it is already a %s, so it cannot be a %s", p_name, *known, kind));
	}
	const String problem = _attribute_problem(p_attributes);
	if (!problem.is_empty()) {
		return _custom_problem(p_name + ": " + problem);
	}
	Dictionary attributes = custom_attributes.duplicate();
	attributes.merge(p_attributes, true);
	if (attributes.size() > MAX_ATTRIBUTES) {
		return _custom_problem(vformat("%s: it has more than %d attributes", p_name, MAX_ATTRIBUTES));
	}
	const String key = p_name + JSON::stringify(attributes);
	Custom *row = custom.getptr(key);
	if (!row) {
		if (custom.size() >= MAX_CUSTOM) {
			return _custom_problem(p_name + ": there are too many different attribute values, so some are left out");
		}
		Custom fresh;
		fresh.name = p_name;
		fresh.unit = p_unit;
		fresh.type = p_type;
		fresh.attributes = attributes;
		row = &custom.insert(key, fresh)->value;
	}
	custom_kinds[p_name] = kind;
	if (Math::abs(row->values.value.sum + p_value) > MAX_CUSTOM_VALUE) {
		return false;
	}
	if (p_type == CUSTOM_DISTRIBUTION) {
		row->values.add(p_value);
	} else {
		row->values.value.add(p_value, true);
	}
	return true;
}

void PerformanceMetrics::close_window(uint64_t p_now, bool p_all, bool p_wait) {
	Array windows = loading;
	loading = Array();
	if (frames.value.count) {
		windows.push_back(_distribution("frame_time", "ms", frame_start, p_now, frames));
		PerformanceValue share;
		share.count = frames.value.count;
		share.sum = over_budget;
		share.lowest = over_budget == share.count ? 1.0 : 0.0;
		share.highest = over_budget ? 1.0 : 0.0;
		windows.push_back(_metric("frame_over_budget", "counter", "count", frame_start, p_now, share));
		for (int i = 0; i < 3; i++) {
			if (hitches[i]) {
				PerformanceValue hitch;
				hitch.count = hitches[i];
				hitch.sum = hitches[i];
				hitch.lowest = 1.0;
				hitch.highest = 1.0;
				windows.push_back(_metric(HITCH_NAMES[i], "counter", "count", frame_start, p_now, hitch));
			}
		}
	}
	if (p_all) {
		for (const KeyValue<String, Level> &level : levels) {
			if (level.value.value.count) {
				windows.push_back(_metric(level.key, level.value.counter ? "counter" : "gauge", level.value.unit, level_start, p_now, level.value.value));
			}
		}
		for (const KeyValue<String, Custom> &item : custom) {
			const Custom &row = item.value;
			const CharString unit = row.unit.utf8();
			Dictionary window = row.type == CUSTOM_DISTRIBUTION ? _distribution(row.name, unit.get_data(), level_start, p_now, row.values) : _metric(row.name, CUSTOM_TYPES[row.type], unit.get_data(), level_start, p_now, row.values.value);
			// What the game counts has to add up to the last digit.
			window["sum"] = row.values.value.sum;
			// Only the game's own. They replace those of the batch, such as the renderer.
			window["attributes"] = row.attributes;
			windows.push_back(window);
		}
	}
	_restart(p_now, p_all);
	if (windows.is_empty() || !groups) {
		return;
	}
	// A game that changes its scene all the time must not write a file each time.
	const uint64_t minute = p_now / (60 * SECOND);
	if (minute != closed_minute) {
		closed_minute = minute;
		closed_in_minute = 0;
	}
	if (++closed_in_minute > MAX_WINDOWS_PER_MINUTE) {
		return;
	}

	Dictionary batch;
	batch["session_id"] = session_id;
	batch["os"] = OS::get_singleton()->get_name();
	batch["arch"] = Engine::get_singleton()->get_architecture_name();
	batch["channel"] = analytics->get_release_channel();
	batch["editor"] = EngineDebugger::is_active() || OS::get_singleton()->has_feature("editor");
	batch["debug_build"] = OS::get_singleton()->has_feature("debug");
	if (AppIdentity::is_own_computer(analytics->get_app_id())) {
		batch["origin"] = "developer";
	}
	batch["scene"] = scene_path;
	if (!_is_headless() && RenderingServer::get_singleton()) {
		batch["gpu_family"] = gpu_family(RenderingServer::get_singleton()->get_video_adapter_name());
	}
	batch["attributes"] = _attributes();
	if (!filter.is_null()) {
		Dictionary offered = batch.duplicate(true);
		offered["windows"] = windows;
		const Variant argument = offered;
		const Variant *arguments = &argument;
		Variant answer;
		Callable::CallError error;
		// A filter that is gone or fails cannot say what may be sent.
		if (!filter.is_valid()) {
			return;
		}
		filter.callp(&arguments, 1, answer, error);
		if (error.error != Callable::CallError::CALL_OK || answer.get_type() != Variant::DICTIONARY) {
			return;
		}
		const Dictionary edited = answer;
		const Variant kept = edited.get("windows", Variant());
		if (kept.get_type() != Variant::ARRAY) {
			return;
		}
		windows = kept;
		for (const char *key : { "scene", "gpu_family", "attributes" }) {
			if (edited.has(key)) {
				batch[key] = edited[key];
			} else {
				batch.erase(key);
			}
		}
	}
	// The filter may have withdrawn the player's consent.
	if (!groups || windows.is_empty() || windows.size() > MAX_METRICS_PER_WINDOW) {
		return;
	}
	// A row takes half of MAX_BATCH_BYTES at most, so many metrics become several rows.
	String rows;
	int count = 0;
	const int shared = JSON::stringify(batch, "", false).utf8().length();
	int bytes = shared;
	for (int i = 0; i < windows.size(); i++) {
		const String window = JSON::stringify(windows[i], "", false);
		const int size = window.utf8().length() + 1;
		if (count && bytes + size > MAX_BATCH_BYTES / 2) {
			_store(batch, rows, count);
			rows = String();
			count = 0;
			bytes = shared;
		}
		rows += (count ? "," : "") + window;
		bytes += size;
		count++;
	}
	_store(batch, rows, count);
	_write_closed(p_wait);
}

void PerformanceMetrics::_store(const Dictionary &p_batch, const String &p_windows, int p_count) {
	Dictionary row;
	row["event_id"] = _random_id();
	row["client_time"] = int64_t(Time::get_singleton()->get_unix_time_from_system());
	row["app_id"] = analytics->get_app_id();
	row["build_id"] = analytics->get_build_id();
	row["count"] = p_count;
	// Kept as text: reading numbers back from JSON would turn counts into decimals.
	row["batch"] = JSON::stringify(p_batch, "", false).trim_suffix("}");
	row["windows"] = p_windows;
	if (String(row["event_id"]).is_empty() || String(row["windows"]).utf8().length() + String(row["batch"]).utf8().length() > MAX_BATCH_BYTES / 2) {
		return;
	}
	const String dir = get_directory();
	MutexLock lock(rows_mutex);
	rows_dir = dir;
	closed_rows.push_back(row);
}

// Takes all rows that are left. The file lock is held from before that until they
// are on disk, so whoever gets the lock next finds the file complete.
void PerformanceMetrics::_write_rows() {
	MutexLock file_lock(file_mutex);
	if (forget_left.is_set()) {
		String left;
		{
			MutexLock lock(rows_mutex);
			left = forget_dir;
		}
		AnalyticsQueue::clear(left);
		if (FileAccess::exists(AnalyticsQueue::events_path(left))) {
			// New windows are dropped, so that they do not pile up in memory.
			MutexLock lock(rows_mutex);
			closed_rows.clear();
			return;
		}
		forget_left.clear();
	}
	TypedArray<Dictionary> rows;
	String dir;
	{
		MutexLock lock(rows_mutex);
		rows = closed_rows;
		closed_rows = TypedArray<Dictionary>();
		dir = rows_dir;
	}
	for (int i = 0; i < rows.size(); i++) {
		if (AnalyticsQueue::append(dir, rows[i], MAX_QUEUE_BYTES) != OK) {
			WARN_PRINT_ONCE("Analytics: could not store performance metrics.");
		}
	}
}

void PerformanceMetrics::_writer(void *p_self) {
	PerformanceMetrics *self = static_cast<PerformanceMetrics *>(p_self);
	Thread::set_name("Performance metrics");
	while (true) {
		self->write_wanted.wait();
		if (self->write_stop.is_set()) {
			return;
		}
		self->_write_rows();
	}
}

void PerformanceMetrics::_write_closed(bool p_wait) {
#ifdef THREADS_ENABLED
	if (!p_wait) {
		if (!write_thread.is_started()) {
			write_thread.start(_writer, this);
		}
		write_wanted.post();
		return;
	}
#endif
	_write_rows();
}

bool PerformanceMetrics::is_writing() const {
	if (!file_mutex.try_lock()) {
		return true;
	}
	bool left = false;
	{
		MutexLock lock(rows_mutex);
		left = !closed_rows.is_empty();
	}
	file_mutex.unlock();
	return left;
}

void PerformanceMetrics::wait_for_write() {
	// Writes what the thread has not started with, so this never waits for more
	// than the write that is running.
	_write_rows();
}

void PerformanceMetrics::_stop_writer() {
	wait_for_write();
	if (write_thread.is_started()) {
		write_stop.set();
		write_wanted.post();
		write_thread.wait_to_finish();
		write_stop.clear();
	}
}

void PerformanceMetrics::set_background(bool p_background, uint64_t p_now) {
	if (p_background == gate.is_background()) {
		return;
	}
	// A phone may end the game at any moment from here on.
	if (p_background && groups) {
		close_window(p_now, true, true);
	}
	gate.set_background(p_background);
	last_sample = 0;
	last_peer = ObjectID();
	_restart(p_now, true);
}

void PerformanceMetrics::cancel_send() {
	if (request) {
		memdelete(request);
		request = nullptr;
	}
	sending_ids.clear();
}

void PerformanceMetrics::_retry(uint64_t p_now) {
	cancel_send();
	const uint64_t delay = (30 * SECOND) << MIN(retries, 6);
	retries++;
	next_send = p_now + delay + Math::rand() % (delay / 2);
}

void PerformanceMetrics::_poll_request(uint64_t p_now) {
	if (!request->poll()) {
		return;
	}
	const int code = request->get_code();
	if (AnalyticsHTTP::is_final_refusal(code)) {
		refused = true;
		WARN_PRINT(vformat("Analytics: the service refused performance metrics (HTTP %d). They are off until the next start.", code));
		refresh(p_now); // Stops measuring and deletes what is waiting.
		return;
	}
	if (request->get_accepted() < 0) {
		_retry(p_now);
		return;
	}
	wait_for_write(); // Both change the same file.
	if (AnalyticsQueue::acknowledge(get_directory(), sending_ids) != OK) {
		_retry(p_now);
		return;
	}
	cancel_send();
	retries = 0;
	next_send = AnalyticsQueue::load(get_directory(), 1).is_empty() ? p_now + SEND_INTERVAL : p_now;
}

void PerformanceMetrics::send(uint64_t p_now) {
	if (request || stopped || !groups) {
		return;
	}
	next_send = p_now + SEND_INTERVAL;
	wait_for_write();
	if (forget_left.is_set()) {
		return;
	}
	const String endpoint = metrics_endpoint(analytics->get_endpoint());
	const TypedArray<Dictionary> rows = AnalyticsQueue::load(get_directory(), 50);
	if (analytics->get_endpoint().strip_edges().is_empty() || endpoint.is_empty() || rows.is_empty()) {
		return;
	}
	const String app = analytics->get_app_id();
	String build;
	String batch;
	String windows;
	int count = 0;
	int bytes = 0;
	for (int i = 0; i < rows.size(); i++) {
		const Dictionary row = rows[i];
		const String id = row.get("event_id", String());
		const String row_batch = row.get("batch", String());
		const String row_build = row.get("build_id", String());
		const String row_windows = row.get("windows", String());
		const int row_count = row.get("count", 0);
		if (String(row.get("app_id", String())) != app || row_batch.is_empty() || row_windows.is_empty() || row_count < 1) {
			sending_ids[id] = true;
			continue;
		}
		const int size = row_windows.utf8().length() + 1;
		if (count && (row_batch != batch || row_build != build || count + row_count > MAX_METRICS_PER_WINDOW || bytes + size > MAX_BATCH_BYTES)) {
			break;
		}
		if (!count) {
			batch = row_batch;
			build = row_build;
			bytes = batch.utf8().length() + 128;
		} else {
			windows += ",";
		}
		windows += row_windows;
		bytes += size;
		count += row_count;
		sending_ids[id] = true;
	}
	if (!count) {
		AnalyticsQueue::acknowledge(get_directory(), sending_ids);
		sending_ids.clear();
		return;
	}
	// The install ID exists only when the player also allowed usage data. It is
	// added here, so that it is never written to the queue.
	const String install = analytics->get_install_id();
	const Vector<uint8_t> body = (batch + (install.is_empty() ? String() : ",\"install_id\":\"" + install + "\"") + ",\"windows\":[" + windows + "]}").to_utf8_buffer();
	if (app.is_empty() || build.is_empty() || app.contains("\r") || app.contains("\n") || build.contains("\r") || build.contains("\n") ||
			!bytes_sent.take(p_now / 1000, body.size(), MAX_BYTES_PER_HOUR)) {
		sending_ids.clear();
		return;
	}
	request = memnew(AnalyticsHTTP);
	request->start(endpoint, app, build, body, count, int(GLOBAL_GET("application/analytics/timeout_sec")), bool(GLOBAL_GET("application/analytics/verify_tls")));
}

void PerformanceMetrics::shutdown(uint64_t p_now) {
	if (stopped) {
		return;
	}
	cancel_send();
	if (groups) {
		close_window(p_now, true, true);
	}
	_stop_writer();
	stopped = true;
	filter = Callable();
}
