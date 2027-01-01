/**************************************************************************/
/*  test_analytics.cpp                                                    */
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

#include "test_analytics.h"

#include "modules/analytics/analytics.h"
#include "modules/analytics/analytics_http.h"
#include "modules/analytics/analytics_queue.h"
#include "modules/analytics/telemetry_consent_dialog.h"

#ifdef MODULE_CRASH_REPORTER_ENABLED
#include "modules/crash_reporter/crash_reporter.h"
#endif

#include "core/config/app_identity.h"
#include "core/config/project_settings.h"
#include "core/config/telemetry_consent.h"
#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "core/io/json.h"
#include "core/io/stream_peer_tcp.h"
#include "core/io/tcp_server.h"
#include "core/os/os.h"
#include "core/os/time.h"
#include "core/templates/hash_set.h"
#include "core/version.h"
#include "scene/2d/node_2d.h"
#include "scene/gui/button.h"
#include "scene/gui/label.h"
#include "scene/gui/scroll_container.h"
#include "scene/main/scene_tree.h"
#include "scene/main/window.h"

#ifdef TOOLS_ENABLED
#include "core/io/zip_io.h"
#include "core/templates/pair.h"
#include "editor/export/editor_export_platform_pc.h"

#include "modules/analytics/analytics_debugger_plugin.h"
#include "modules/analytics/analytics_editor_export_plugin.h"
#endif

static String _analytics_test_dir(const String &p_suffix) {
	return OS::get_singleton()->get_cache_path().path_join("analytics_module_test").path_join(p_suffix);
}

static void _reset_queue_dir(const String &p_dir) {
	OS::get_singleton()->set_environment("BLAZIUM_ANALYTICS_QUEUE_DIR", p_dir);
	OS::get_singleton()->set_environment("BLAZIUM_TELEMETRY_CONSENT_PATH", String());
	Ref<DirAccess> da = DirAccess::create(DirAccess::ACCESS_FILESYSTEM);
	REQUIRE(da.is_valid());
	da->make_dir_recursive(p_dir);
	AnalyticsQueue::clear(p_dir);
	for (const char *name : { "telemetry_consent.json", "telemetry_consent.json.tmp", "install_id", "pending_crash.json", "counters.json", "session_state.json" }) {
		const String path = p_dir.path_join(name);
		if (FileAccess::exists(path)) {
			DirAccess::remove_absolute(path);
		}
	}
	TelemetryConsent::clear_runtime_cache();
	if (Analytics::get_singleton()) {
		Analytics::get_singleton()->_reset_for_testing();
		Analytics::get_singleton()->reload_consent();
	}
}

#ifdef ANALYTICS_ENABLED
static void _enable_game_analytics(bool p_require_consent) {
	if (!ProjectSettings::get_singleton()) {
		return;
	}
	ProjectSettings::get_singleton()->set("application/analytics/enabled", true);
	ProjectSettings::get_singleton()->set("application/analytics/require_user_consent", p_require_consent);
	ProjectSettings::get_singleton()->set("application/analytics/anonymous", true);
	ProjectSettings::get_singleton()->set("application/analytics/install_health", false);
	ProjectSettings::get_singleton()->set("application/analytics/endpoint", String());
	ProjectSettings::get_singleton()->set("application/analytics/app_id", "analytics-unit-test");
	ProjectSettings::get_singleton()->set("application/analytics/build_id", "test");
	ProjectSettings::get_singleton()->set("application/crash_reporter/app_id", String());
	ProjectSettings::get_singleton()->set("application/crash_reporter/build_id", String());
}

// Helper to serve one local HTTP request while driving Analytics::process_frame().
static bool _serve_one_http_request(Ref<TCPServer> &p_server, Analytics *p_analytics, const String &p_status_line, const String &p_extra_headers, const String &p_response_body, String &r_received_request) {
	r_received_request = String();
	const uint64_t deadline = OS::get_singleton()->get_ticks_msec() + 5000;
	Ref<StreamPeerTCP> peer;
	while (OS::get_singleton()->get_ticks_msec() < deadline) {
		p_analytics->process_frame();
		if (p_server->is_connection_available()) {
			peer = p_server->take_connection();
			break;
		}
		OS::get_singleton()->delay_usec(2000);
	}
	if (peer.is_null()) {
		return false;
	}
	Vector<uint8_t> raw;
	int header_end = -1;
	int content_length = 0;
	while (OS::get_singleton()->get_ticks_msec() < deadline) {
		peer->poll();
		p_analytics->process_frame();
		const int avail = peer->get_available_bytes();
		if (avail > 0) {
			Vector<uint8_t> chunk;
			chunk.resize(avail);
			if (peer->get_data(chunk.ptrw(), avail) == OK) {
				raw.append_array(chunk);
			}
			const String text = String::utf8((const char *)raw.ptr(), raw.size());
			if (header_end < 0) {
				const int idx = text.find("\r\n\r\n");
				if (idx >= 0) {
					header_end = idx + 4;
					const Vector<String> hlines = text.substr(0, idx).split("\r\n");
					for (int i = 0; i < hlines.size(); i++) {
						if (hlines[i].to_lower().begins_with("content-length:")) {
							content_length = int(hlines[i].substr(15).strip_edges().to_int());
						}
					}
				}
			}
			if (header_end >= 0 && raw.size() >= header_end + content_length) {
				r_received_request = text;
				break;
			}
		}
		OS::get_singleton()->delay_usec(2000);
	}
	const CharString body_utf8 = p_response_body.utf8();
	String resp = "HTTP/1.1 " + p_status_line + "\r\n";
	resp += "Content-Type: application/json\r\n";
	if (!p_extra_headers.is_empty()) {
		resp += p_extra_headers;
	}
	resp += vformat("Content-Length: %d\r\nConnection: close\r\n\r\n", body_utf8.length());
	resp += p_response_body;
	const CharString resp_utf8 = resp.utf8();
	peer->put_data((const uint8_t *)resp_utf8.get_data(), resp_utf8.length());
	peer->poll();
	OS::get_singleton()->delay_usec(5000);
	peer->disconnect_from_host();
	return !r_received_request.is_empty();
}
#endif

void test_analytics_queue_roundtrip() {
	const String dir = _analytics_test_dir("queue");
	_reset_queue_dir(dir);
	Dictionary ev;
	ev["app_id"] = "queue-test";
	ev["event"] = "ping";
	ev["anonymous"] = true;
	CHECK(AnalyticsQueue::append(dir, ev) == OK);
	CHECK(AnalyticsQueue::size(dir) == 1);
	const TypedArray<Dictionary> loaded = AnalyticsQueue::load(dir);
	REQUIRE(loaded.size() == 1);
	const Dictionary row = loaded[0];
	CHECK(String(row.get("app_id", String())) == "queue-test");
	CHECK(String(row.get("event", String())) == "ping");
	CHECK(AnalyticsQueue::clear(dir) == OK);
	CHECK(AnalyticsQueue::size(dir) == 0);
}

void test_analytics_queue_delivery() {
	const String dir = _analytics_test_dir("delivery");
	_reset_queue_dir(dir);
	const int64_t now = Time::get_singleton()->get_unix_time_from_system();
	Dictionary row;
	row["event"] = "quit";
	row["event_id"] = "expired";
	row["client_time"] = now - 8 * 86400;
	CHECK(AnalyticsQueue::append(dir, row) == OK);
	CHECK(AnalyticsQueue::size(dir) == 0);
	row["client_time"] = now;
	row["event_id"] = "sent";
	CHECK(AnalyticsQueue::append(dir, row) == OK);
	Dictionary completed;
	completed["sent"] = true;
	row["event_id"] = "later";
	CHECK(AnalyticsQueue::append(dir, row) == OK);
	CHECK(AnalyticsQueue::acknowledge(dir, completed) == OK);
	const TypedArray<Dictionary> kept = AnalyticsQueue::load(dir);
	REQUIRE(kept.size() == 1);
	CHECK(String(Dictionary(kept[0]).get("event_id", String())) == "later");
	CHECK(AnalyticsQueue::clear(dir) == OK);

	// The queue evicts whole oldest rows, including during an outstanding send.
	row["data"] = String("x").repeat(210000);
	for (int i = 0; i < 26; i++) {
		row["event_id"] = itos(i);
		REQUIRE(AnalyticsQueue::append(dir, row) == OK);
	}
	CHECK(FileAccess::get_file_as_bytes(AnalyticsQueue::events_path(dir)).size() <= AnalyticsQueue::MAX_BYTES);
	CHECK(AnalyticsQueue::acknowledge(dir, completed) == OK);
	const TypedArray<Dictionary> full = AnalyticsQueue::load(dir);
	REQUIRE(full.size() == 24);
	CHECK(String(Dictionary(full[0]).get("event_id", String())) == "2");
	CHECK(String(Dictionary(full[23]).get("event_id", String())) == "25");
	CHECK(AnalyticsQueue::clear(dir) == OK);

	CHECK(AnalyticsHTTP::accepted_count(R"({"ok":true,"count":1,"rejected":[{"index":1,"code":4158,"message":"invalid"}]})", 2) == 1);
	CHECK(AnalyticsHTTP::accepted_count(R"({"ok":true,"count":2,"rejected":[]})", 2) == 2);
	CHECK(AnalyticsHTTP::accepted_count(R"({"ok":true,"count":1,"rejected":[]})", 2) < 0);
	CHECK(AnalyticsHTTP::accepted_count(R"({"ok":true,"count":1,"rejected":[{"index":2,"code":4158,"message":"invalid"}]})", 2) < 0);
	CHECK(AnalyticsHTTP::accepted_count(R"({"ok":true,"count":0,"rejected":[{"index":1,"code":4158,"message":"invalid"},{"index":1,"code":4158,"message":"duplicate"}]})", 2) < 0);
	CHECK(AnalyticsHTTP::accepted_count(R"({"ok":true,"count":0})", 2) < 0);
	CHECK(AnalyticsHTTP::accepted_count("{", 2) < 0);
}

void test_analytics_consent_and_identity() {
#ifdef ANALYTICS_ENABLED
	Analytics *a = Analytics::get_singleton();
	REQUIRE(a != nullptr);
	_enable_game_analytics(true);
	const String dir = _analytics_test_dir("consent");
	_reset_queue_dir(dir);
	a->set_consent(false);
	a->set_anonymous(true);
	const int before = a->get_queue_size();
	a->track("should_not_queue");
	CHECK(a->get_queue_size() == before);
	a->set_consent(true);
	a->track("should_queue");
	CHECK(a->get_queue_size() == before + 1);
	CHECK(a->is_available());
	CHECK(a->get_consent() == "accepted");
#else
	CHECK(Analytics::get_singleton() != nullptr);
#endif
}

void test_analytics_anonymous_omits_device_uid() {
#ifdef ANALYTICS_ENABLED
	Analytics *a = Analytics::get_singleton();
	REQUIRE(a != nullptr);
	_enable_game_analytics(true);
	const String dir = _analytics_test_dir("anon");
	_reset_queue_dir(dir);
	a->set_consent(true);
	a->set_anonymous(true);
	a->identify("player-1");
	a->track("anon_event");
	const TypedArray<Dictionary> loaded = AnalyticsQueue::load(dir);
	REQUIRE(loaded.size() >= 1);
	const Dictionary row = loaded[loaded.size() - 1];
	CHECK(bool(row.get("anonymous", false)) == true);
	CHECK(!row.has("device_uid"));
	CHECK(a->get_device_uid().is_empty());
	const Dictionary props = row.get("properties", Dictionary());
	CHECK(!props.has("user_id"));
#else
	CHECK(Analytics::get_singleton() != nullptr);
#endif
}

void test_analytics_identified_install_privacy() {
#ifdef ANALYTICS_ENABLED
	Analytics *a = Analytics::get_singleton();
	REQUIRE(a != nullptr);
	_enable_game_analytics(true);
	const String dir = _analytics_test_dir("identified");
	_reset_queue_dir(dir);
	a->set_consent(true);
	a->set_anonymous(false);
	a->track("id_event");
	const TypedArray<Dictionary> loaded = AnalyticsQueue::load(dir);
	REQUIRE(loaded.size() >= 1);
	const Dictionary row = loaded[loaded.size() - 1];
	CHECK(bool(row.get("anonymous", true)) == false);
	CHECK(!row.has("device_uid"));
	CHECK(!row.has("install_id"));
	CHECK(!row.has("_install_health"));
	CHECK(a->get_device_uid().is_empty());
	const String path = dir.path_join("install_id");
	CHECK(a->reset_install_id() == OK);
	CHECK(!FileAccess::exists(path));
	a->track("unrelated");
	ProjectSettings::get_singleton()->set("application/analytics/install_health", true);
	a->track("boot_ok");
	REQUIRE(FileAccess::exists(path));
	CHECK(a->get_queue_size() == 2);
	const String first = FileAccess::get_file_as_string(path);
	CHECK(first.length() == 32);
	CHECK(first.is_valid_hex_number(false));
	CHECK(!FileAccess::get_file_as_string(AnalyticsQueue::events_path(dir)).contains(first));
	a->track("first_input");
	CHECK(first == FileAccess::get_file_as_string(path));
	CHECK(a->reset_install_id() == OK);
	CHECK(a->get_queue_size() == 0);
	CHECK(!FileAccess::exists(path));
	a->set_anonymous(true);
	a->track("boot_ok");
	CHECK(first != FileAccess::get_file_as_string(path));
	a->set_consent(false);
	CHECK(!FileAccess::exists(path));
	CHECK(a->get_queue_size() == 0);
	ProjectSettings::get_singleton()->set("application/analytics/install_health", false);
	a->set_consent(true);
#else
	CHECK(Analytics::get_singleton() != nullptr);
#endif
}

void test_analytics_payload_shape() {
#ifdef ANALYTICS_ENABLED
	Analytics *a = Analytics::get_singleton();
	REQUIRE(a != nullptr);
	_enable_game_analytics(true);
	const String dir = _analytics_test_dir("shape");
	_reset_queue_dir(dir);
	a->set_consent(true);
	a->set_anonymous(true);
	Dictionary extra;
	extra["level"] = 3;
	a->track("level_complete", extra);
	const TypedArray<Dictionary> loaded = AnalyticsQueue::load(dir);
	REQUIRE(loaded.size() >= 1);
	const Dictionary row = loaded[loaded.size() - 1];
	CHECK(row.has("app_id"));
	CHECK(row.has("build_id"));
	CHECK(row.has("engine_version"));
	CHECK(row.has("sdk_name"));
	CHECK(String(row.get("sdk_name", String())) == "blazium-engine");
	CHECK(row.has("sdk_version"));
	CHECK(row.has("platform"));
	CHECK(row.has("os_version"));
	CHECK(row.has("language"));
	CHECK(row.has("session_id"));
	CHECK(row.has("anonymous"));
	CHECK(String(row.get("event", String())) == "level_complete");
	CHECK(row.has("timestamp"));
	CHECK(int64_t(row.get("client_time", 0)) > 0);
	CHECK(String(row.get("event_id", String())).length() == 32);
	CHECK(row["event_id"] != row["session_id"]);
	CHECK(row.has("properties"));
	CHECK(!row.has("device_uid"));
	CHECK(int(row.get("level", 0)) == 3);
	const Dictionary props = row.get("properties", Dictionary());
	CHECK(int(props.get("level", 0)) == 3);
	const Dictionary cfg = a->get_resolved_config();
	CHECK(cfg.has("app_id"));
	CHECK(cfg.has("build_id"));
	CHECK(cfg.has("endpoint"));
	CHECK(cfg.has("queue_dir"));
	CHECK(!cfg.has("api_key"));
#else
	CHECK(Analytics::get_singleton() != nullptr);
#endif
}

void test_analytics_shared_identity() {
#ifdef ANALYTICS_ENABLED
	Analytics *a = Analytics::get_singleton();
	REQUIRE(a != nullptr);
	if (ProjectSettings::get_singleton()) {
		ProjectSettings::get_singleton()->set("application/analytics/app_id", String());
		ProjectSettings::get_singleton()->set("application/analytics/build_id", String());
		ProjectSettings::get_singleton()->set("application/crash_reporter/app_id", "crash-ns-app");
		ProjectSettings::get_singleton()->set("application/crash_reporter/build_id", "crash-ns-build");
	}
	CHECK(AppIdentity::editor_fallback_app_id() == "custom_blazium_engine");
	CHECK(AppIdentity::editor_fallback_build_id() == String(GODOT_VERSION_HASH));
	CHECK(AppIdentity::resolve_app_id(String(), "fallback") == "crash-ns-app");
	CHECK(AppIdentity::resolve_build_id(String(), "fallback") == "crash-ns-build");
	if (ProjectSettings::get_singleton()) {
		ProjectSettings::get_singleton()->set("application/crash_reporter/app_id", String());
		ProjectSettings::get_singleton()->set("application/crash_reporter/build_id", String());
		ProjectSettings::get_singleton()->set("application/analytics/app_id", "analytics-ns-app");
		ProjectSettings::get_singleton()->set("application/analytics/build_id", "analytics-ns-build");
	}
	CHECK(AppIdentity::resolve_app_id(String(), "fallback") == "analytics-ns-app");
	CHECK(AppIdentity::resolve_build_id(String(), "fallback") == "analytics-ns-build");
	CHECK(AppIdentity::resolve_app_id("baked-app", "fallback") == "baked-app");
	CHECK(AppIdentity::resolve_build_id("baked-build", "fallback") == "baked-build");
	if (ProjectSettings::get_singleton()) {
		ProjectSettings::get_singleton()->set("application/analytics/endpoint", "https://project.example/v1/events");
	}
	CHECK(AppIdentity::resolve_endpoint(String(), "application/analytics/endpoint") == "https://project.example/v1/events");
	CHECK(AppIdentity::resolve_endpoint("https://baked.example/v1/events", "application/analytics/endpoint") == "https://baked.example/v1/events");
	if (ProjectSettings::get_singleton()) {
		ProjectSettings::get_singleton()->set("application/analytics/endpoint", String());
	}
#ifdef MODULE_CRASH_REPORTER_ENABLED
	CrashReporter *cr = CrashReporter::get_singleton();
	REQUIRE(cr != nullptr);
	CHECK(String(a->get_app_id()) == String(cr->get_app_id()));
	CHECK(String(a->get_build_id()) == String(cr->get_build_id()));
	CHECK(!cr->get_resolved_config().has("api_key"));
#endif
	CHECK(!a->get_resolved_config().has("api_key"));
#else
	CHECK(Analytics::get_singleton() != nullptr);
#endif
}

void test_analytics_four_choices_persist_across_restart() {
#ifdef ANALYTICS_ENABLED
	Analytics *a = Analytics::get_singleton();
	REQUIRE(a != nullptr);
	_enable_game_analytics(true);
	const String dir = _analytics_test_dir("four_choices_restart");
	_reset_queue_dir(dir);

	CHECK(!a->has_consent_choice());
	CHECK(a->get_category_consent("crashes") == "unset");
	CHECK(a->get_category_consent("errors") == "unset");
	CHECK(a->get_category_consent("performance") == "unset");
	CHECK(a->get_category_consent("usage") == "unset");
	CHECK(!a->is_category_allowed("crashes"));
	CHECK(!a->is_category_allowed("errors"));
	CHECK(!a->is_category_allowed("performance"));
	CHECK(!a->is_category_allowed("usage"));

	// Nothing written before a player makes a choice.
	a->track("session_start");
	a->track("perf_sample");
	CHECK(!FileAccess::exists(AnalyticsQueue::events_path(dir)));
	CHECK(!FileAccess::exists(dir.path_join("install_id")));

	Dictionary choices;
	choices["crashes"] = true;
	choices["errors"] = false;
	choices["performance"] = true;
	choices["usage"] = false;
	a->set_consent(choices); // Variant overload accepts Dictionary directly!
	CHECK(a->has_consent_choice());
	CHECK(FileAccess::exists(TelemetryConsent::consent_file_path()));

	// Usage declined, performance accepted: performance events queue independently.
	a->track("usage_blocked");
	CHECK(a->get_queue_size() == 0);
	a->track("perf_sample");
	CHECK(a->get_queue_size() == 1);

	// Simulate process restart by dropping runtime cache and reloading from disk.
	TelemetryConsent::clear_runtime_cache();
	a->reload_consent();
	CHECK(a->has_consent_choice());
	CHECK(a->get_category_consent("crashes") == "accepted");
	CHECK(a->get_category_consent("errors") == "declined");
	CHECK(a->get_category_consent("performance") == "accepted");
	CHECK(a->get_category_consent("usage") == "declined");
	CHECK(a->get_consent() == "declined");

	// Declining performance immediately deletes its queued events.
	CHECK(a->set_category_consent("performance", false) == OK);
	CHECK(a->get_queue_size() == 0);
	CHECK(!FileAccess::exists(AnalyticsQueue::events_path(dir)));
#else
	CHECK(Analytics::get_singleton() != nullptr);
#endif
}

void test_analytics_zero_network_and_files_when_declined() {
#ifdef ANALYTICS_ENABLED
	Analytics *a = Analytics::get_singleton();
	REQUIRE(a != nullptr);
	_enable_game_analytics(true);
	const String dir = _analytics_test_dir("zero_network_declined");
	_reset_queue_dir(dir);

	Ref<TCPServer> server;
	server.instantiate();
	REQUIRE(server->listen(0, IPAddress("127.0.0.1")) == OK);
	const int port = server->get_local_port();
	REQUIRE(port > 0);

	ProjectSettings::get_singleton()->set("application/analytics/endpoint", vformat("http://127.0.0.1:%d/api/v1/public/events", port));
	ProjectSettings::get_singleton()->set("application/analytics/install_health", true);

	// Case 1: unset (before choice) with require_user_consent=true -> zero files, zero connections.
	a->track("session_start");
	a->track("perf_sample");
	a->flush();
	CHECK(!server->is_connection_available());
	CHECK(!FileAccess::exists(AnalyticsQueue::events_path(dir)));
	CHECK(!FileAccess::exists(dir.path_join("install_id")));

	// Case 2: explicitly declined across all 4 categories -> zero files, zero connections.
	Dictionary all_off;
	all_off["crashes"] = false;
	all_off["errors"] = false;
	all_off["performance"] = false;
	all_off["usage"] = false;
	CHECK(a->set_telemetry_consent(all_off) == OK);
	a->track("session_start");
	a->track("perf_sample");
	a->flush();
	CHECK(!server->is_connection_available());
	CHECK(!FileAccess::exists(AnalyticsQueue::events_path(dir)));
	CHECK(!FileAccess::exists(dir.path_join("install_id")));
	CHECK(a->get_install_id().is_empty());

	server->stop();
	ProjectSettings::get_singleton()->set("application/analytics/endpoint", String());
	ProjectSettings::get_singleton()->set("application/analytics/install_health", false);
#else
	CHECK(Analytics::get_singleton() != nullptr);
#endif
}

void test_analytics_restricted_session_blocks_all() {
#ifdef ANALYTICS_ENABLED
	Analytics *a = Analytics::get_singleton();
	REQUIRE(a != nullptr);
	_enable_game_analytics(true);
	const String dir = _analytics_test_dir("restricted_session");
	_reset_queue_dir(dir);
	ProjectSettings::get_singleton()->set("application/analytics/install_health", true);

	Dictionary all_on;
	all_on["crashes"] = true;
	all_on["errors"] = true;
	all_on["performance"] = true;
	all_on["usage"] = true;
	CHECK(a->set_telemetry_consent(all_on) == OK);
	a->set_player_group("cohort", "alpha");
	a->track("boot_ok");
	CHECK(a->get_queue_size() == 1);
	CHECK(!a->get_install_id().is_empty());

	a->set_restricted_session(true);
	CHECK(a->is_restricted_session());
	CHECK(!a->is_enabled());
	CHECK(!a->is_category_allowed("crashes"));
	CHECK(!a->is_category_allowed("errors"));
	CHECK(!a->is_category_allowed("performance"));
	CHECK(!a->is_category_allowed("usage"));
	CHECK(a->get_consent() == "declined");
	CHECK(a->get_player_groups().is_empty());
	CHECK(a->get_queue_size() == 0);
	CHECK(!FileAccess::exists(AnalyticsQueue::events_path(dir)));
	CHECK(!FileAccess::exists(dir.path_join("install_id")));

	a->set_player_group("cohort", "should_ignore");
	CHECK(a->get_player_groups().is_empty());
	a->track("blocked_in_school");
	CHECK(a->get_queue_size() == 0);

	a->set_restricted_session(false);
	ProjectSettings::get_singleton()->set("application/analytics/install_health", false);
#else
	CHECK(Analytics::get_singleton() != nullptr);
#endif
}

void test_analytics_field_inventory_allowlist() {
#ifdef ANALYTICS_ENABLED
	Analytics *a = Analytics::get_singleton();
	REQUIRE(a != nullptr);
	_enable_game_analytics(true);
	const String dir = _analytics_test_dir("field_inventory");
	_reset_queue_dir(dir);
	ProjectSettings::get_singleton()->set("application/analytics/install_health", true);
	a->set_consent(true);
	a->set_anonymous(true);

	Dictionary custom;
	custom["ms"] = 125;
	a->track("boot_ok", custom);

	const TypedArray<Dictionary> loaded = AnalyticsQueue::load(dir);
	REQUIRE(loaded.size() == 1);
	const Dictionary row = loaded[0];

	HashSet<String> allowed_top_level;
	for (const char *key : { "app_id", "build_id", "app_version", "build_channel", "platform", "os", "arch", "channel", "os_version", "sdk_name", "sdk_version", "engine_version", "language", "session_id", "event_id", "client_time", "anonymous", "event", "timestamp", "properties", "seconds", "ms", "_install_health" }) {
		allowed_top_level.insert(key);
	}
	const Array top_keys = row.keys();
	for (int i = 0; i < top_keys.size(); i++) {
		const String k = String(top_keys[i]);
		CHECK(allowed_top_level.has(k));
	}
	// Verify no forbidden hardware or advertising identifiers exist.
	for (const char *forbidden : { "device_serial", "hardware_id", "advertising_id", "idfa", "gaid", "mac_address", "imei", "imsi", "raw_ip", "device_uid", "install_id" }) {
		CHECK(!row.has(forbidden));
	}

	HashSet<String> allowed_props;
	for (const char *key : { "os_name", "arch", "locale", "display_server", "screen_size", "window_size", "renderer", "ms" }) {
		allowed_props.insert(key);
	}
	const Dictionary props = row.get("properties", Dictionary());
	const Array prop_keys = props.keys();
	for (int i = 0; i < prop_keys.size(); i++) {
		const String k = String(prop_keys[i]);
		CHECK(allowed_props.has(k));
	}

	ProjectSettings::get_singleton()->set("application/analytics/install_health", false);
#else
	CHECK(Analytics::get_singleton() != nullptr);
#endif
}

void test_telemetry_consent_dialog() {
	const String dir = _analytics_test_dir("consent_dialog");
	_reset_queue_dir(dir);
	TelemetryConsentDialog *dialog = memnew(TelemetryConsentDialog);
	REQUIRE(dialog != nullptr);

	dialog->open_dialog(false);
	CHECK(dialog->is_visible());
	CHECK(!dialog->is_allow_cancel());
	Dictionary initial = dialog->get_selected_choices();
	CHECK(!bool(initial.get("crashes", true)));
	CHECK(!bool(initial.get("errors", true)));
	CHECK(!bool(initial.get("performance", true)));
	CHECK(!bool(initial.get("usage", true)));

	Dictionary pick;
	pick["crashes"] = true;
	pick["errors"] = true;
	pick["performance"] = false;
	pick["usage"] = true;
	dialog->set_selected_choices(pick);
	dialog->apply_and_close();
	CHECK(!dialog->is_visible());

	Analytics *a = Analytics::get_singleton();
	REQUIRE(a != nullptr);
	CHECK(a->get_category_consent("crashes") == "accepted");
	CHECK(a->get_category_consent("errors") == "accepted");
	CHECK(a->get_category_consent("performance") == "declined");
	CHECK(a->get_category_consent("usage") == "accepted");

	dialog->open_for_settings();
	CHECK(dialog->is_visible());
	CHECK(dialog->is_allow_cancel());
	Dictionary reloaded = dialog->get_selected_choices();
	CHECK(bool(reloaded.get("crashes", false)) == true);
	CHECK(bool(reloaded.get("errors", false)) == true);
	CHECK(bool(reloaded.get("performance", true)) == false);
	CHECK(bool(reloaded.get("usage", false)) == true);

	dialog->decline_all_and_close();
	CHECK(!dialog->is_visible());
	CHECK(a->get_category_consent("crashes") == "declined");
	CHECK(a->get_category_consent("errors") == "declined");
	CHECK(a->get_category_consent("performance") == "declined");
	CHECK(a->get_category_consent("usage") == "declined");
	CHECK(!dialog->is_answer_outdated());

	// The answers above came from code, because the window was never on the screen.
	CHECK(TelemetryConsent::get_window_text("performance") == 0);
	dialog->accept_all_and_close();
	CHECK(TelemetryConsent::get_window_text("performance") == 0);
	CHECK(dialog->is_answer_outdated());
	SceneTree::get_singleton()->get_root()->add_child(dialog);
	dialog->open_dialog(false);
	dialog->accept_all_and_close();
	CHECK(TelemetryConsent::get_window_text("performance") == TelemetryConsent::WINDOW_TEXT);
	CHECK(TelemetryConsent::get_window_text("usage") == TelemetryConsent::WINDOW_TEXT);
	CHECK(!dialog->is_answer_outdated());
	// A game that passes the same answer on changes nothing. Another answer is not the player's own.
	a->set_consent(true);
	CHECK(TelemetryConsent::get_window_text("usage") == TelemetryConsent::WINDOW_TEXT);
	a->set_category_consent("performance", false);
	a->set_category_consent("performance", true);
	CHECK(TelemetryConsent::get_window_text("performance") == 0);
	TelemetryConsent::reload();
	CHECK(TelemetryConsent::get_window_text("performance") == 0);
	CHECK(TelemetryConsent::get_window_text("usage") == TelemetryConsent::WINDOW_TEXT);
	CHECK(dialog->is_answer_outdated());
	CHECK(int(Dictionary(JSON::parse_string(FileAccess::get_file_as_string(TelemetryConsent::consent_file_path())))["window_answers"]) == 1);

	// A yes to the words before the last change is asked again. A no stays.
	Dictionary answer;
	for (const char *category : { "crashes", "errors", "performance", "usage" }) {
		answer[category] = true;
	}
	CHECK(TelemetryConsent::set_choices(answer, TelemetryConsent::WINDOW_TEXT) == OK);
	CHECK(!dialog->is_answer_outdated());
	CHECK(TelemetryConsent::set_choices(answer, 2) == OK);
	CHECK(dialog->is_answer_outdated());
	for (const char *category : { "crashes", "errors", "performance", "usage" }) {
		answer[category] = false;
	}
	CHECK(TelemetryConsent::set_choices(answer, 2) == OK);
	CHECK(!dialog->is_answer_outdated());
	const Label *performance = Object::cast_to<Label>(dialog->find_child("PerformanceDescription", true, false));
	REQUIRE(performance != nullptr);
	CHECK(performance->get_text().ends_with("If you also allow usage and launch health, the measurements carry the number of the play session and can carry the random ID of this installation."));

	memdelete(dialog);
}

void test_telemetry_consent_dialog_layout() {
	const String dir = _analytics_test_dir("consent_dialog_layout");
	_reset_queue_dir(dir);
	struct Case {
		Size2 area;
		bool whole_window_scrolls;
	};
	const Case cases[] = {
		{ Size2(1920, 1080), false },
		{ Size2(1152, 648), false },
		{ Size2(390, 844), false },
		{ Size2(640, 360), true },
		{ Size2(844, 390), true },
		{ Size2(480, 270), true },
	};
	for (const Case &c : cases) {
		CAPTURE(c.area);
		Control *holder = memnew(Control);
		SceneTree::get_singleton()->get_root()->add_child(holder);
		holder->set_size(c.area);
		TelemetryConsentDialog *dialog = memnew(TelemetryConsentDialog);
		dialog->hide();
		holder->add_child(dialog);
		dialog->open_for_settings(); // With "Cancel", so it has the most buttons.
		for (int i = 0; i < 8; i++) {
			SceneTree::get_singleton()->process(0);
		}
		CHECK(dialog->get_size().is_equal_approx(c.area));

		Control *panel = Object::cast_to<Control>(dialog->find_child("Panel", true, false));
		ScrollContainer *whole = Object::cast_to<ScrollContainer>(dialog->find_child("WindowScroll", true, false));
		Button *cancel = Object::cast_to<Button>(dialog->find_child("CancelButton", true, false));
		REQUIRE(panel != nullptr);
		REQUIRE(whole != nullptr);
		REQUIRE(cancel != nullptr);
		const Rect2 window = Rect2(dialog->get_global_position(), c.area);
		CHECK(window.encloses(panel->get_global_rect()));
		CHECK((whole->get_vertical_scroll_mode() != ScrollContainer::SCROLL_MODE_DISABLED) == c.whole_window_scrolls);

		// The keyboard or a gamepad reaches the last button, and it is then in view.
		cancel->grab_focus();
		for (int i = 0; i < 4; i++) {
			SceneTree::get_singleton()->process(0);
		}
		CHECK(window.encloses(cancel->get_global_rect()));
		memdelete(holder);
	}

	// Under a node without a size it covers the view, also when a camera moves and zooms that view.
	Window *root = SceneTree::get_singleton()->get_root();
	const Transform2D old_view = root->get_canvas_transform();
	Node2D *level = memnew(Node2D);
	level->set_position(Vector2(300, 200));
	level->set_scale(Vector2(2, 2));
	Node *plain = memnew(Node);
	root->add_child(level);
	root->add_child(plain);
	TelemetryConsentDialog *dialog = memnew(TelemetryConsentDialog);
	for (Node *parent : { (Node *)level, plain }) {
		CAPTURE(parent->get_class());
		parent->add_child(dialog);
		dialog->open_dialog(false);
		for (const Transform2D &view : { Transform2D(), Transform2D(0, Size2(1.5, 1.5), 0, Vector2(-500, -400)) }) {
			root->set_canvas_transform(view);
			for (int i = 0; i < 4; i++) {
				SceneTree::get_singleton()->process(0);
			}
			const Rect2 seen = dialog->get_global_transform_with_canvas().xform(Rect2(Vector2(), dialog->get_size()));
			const Rect2 whole = root->get_visible_rect();
			CAPTURE(seen);
			CAPTURE(whole);
			CHECK(seen.position.distance_to(whole.position) < 0.1);
			CHECK(seen.get_end().distance_to(whole.get_end()) < 0.1);
		}
		parent->remove_child(dialog);
	}
	root->set_canvas_transform(old_view);

	// Under a control it fills that control again.
	Control *holder = memnew(Control);
	root->add_child(holder);
	holder->set_size(Size2(640, 480));
	holder->add_child(dialog);
	CHECK(!dialog->is_set_as_top_level());
	CHECK(dialog->get_scale() == Size2(1, 1));
	CHECK(dialog->get_global_rect().is_equal_approx(Rect2(0, 0, 640, 480)));
	memdelete(holder);
	memdelete(plain);
	memdelete(level);
}

void test_analytics_typed_events_and_contract() {
#ifdef ANALYTICS_ENABLED
	Analytics *a = Analytics::get_singleton();
	REQUIRE(a != nullptr);
	_enable_game_analytics(true);
	const String dir = _analytics_test_dir("typed_events");
	_reset_queue_dir(dir);

	Dictionary all_on;
	all_on["crashes"] = true;
	all_on["errors"] = true;
	all_on["performance"] = true;
	all_on["usage"] = true;
	CHECK(a->set_telemetry_consent(all_on) == OK);

	// 1. level_start + level_complete + level_fail with automatic device-side attempt counter.
	a->level_start("w1-3");
	a->level_start("w1-3");
	Dictionary lc_fields;
	lc_fields["world"] = "forest";
	lc_fields["score"] = 120;
	lc_fields["seconds"] = 48;
	a->level_complete("w1-3", lc_fields);

	// 2. currency_earned / currency_spent and local validation for amount <= 0.
	Dictionary cs_fields;
	cs_fields["item_type"] = "weapon";
	cs_fields["item_id"] = "iron_sword";
	cs_fields["balance"] = 750;
	a->currency_spent("gold", 250, cs_fields);
	a->currency_earned("gold", 0); // Must be refused locally!
	a->currency_spent("gold", -5); // Must be refused locally!

	// 3. item_acquired / item_used.
	Dictionary item_fields;
	item_fields["amount"] = 1;
	a->item_acquired("health_potion", item_fields);
	a->item_used("health_potion", item_fields);

	// 4. purchase with ISO 4217 uppercase currency & integer cents, plus invalid currency refusal.
	Dictionary p_fields;
	p_fields["item_type"] = "bundle";
	p_fields["place"] = "shop_banner";
	p_fields["store"] = "blazium";
	a->purchase("USD", 499, "starter_pack", p_fields);
	a->purchase("usd", 499, "bad_currency"); // Refused locally!
	a->purchase("USD", -1, "bad_amount"); // Refused locally!

	// 5. ad_event, error_event, screen, match_start, tutorial_step, Unicode preservation.
	Dictionary ad_fields;
	ad_fields["network"] = "example_net";
	ad_fields["placement"] = "revive_popup";
	ad_fields["revenue"] = 0.015;
	ad_fields["currency"] = "USD";
	ad_fields["seconds"] = 30;
	a->ad_event(Analytics::AD_ACTION_REWARD_RECEIVED, Analytics::AD_TYPE_REWARDED_VIDEO, ad_fields);

	Dictionary err_fields;
	err_fields["where"] = "res://scenes/dungeon.gd:84";
	a->error_event(Analytics::SEVERITY_WARNING, "Texture cache fallback used", err_fields);

	a->screen("inventory");

	Dictionary uni_fields;
	uni_fields["world"] = "Boss \"Alpha\" \\ Cave";
	a->level_complete(String::utf8("東京-Уровень-المرحلة-🏆"), uni_fields);

	const TypedArray<Dictionary> loaded = AnalyticsQueue::load(dir);
	REQUIRE(loaded.size() == 11);

	// Check level_start #1 & #2 attempts and level_complete payload.
	const Dictionary ls0 = loaded[0];
	const Dictionary ls1 = loaded[1];
	CHECK(String(ls0["event"]) == "level_start");
	CHECK(int(ls0["attempt"]) == 1);
	CHECK(String(ls1["event"]) == "level_start");
	CHECK(int(ls1["attempt"]) == 2);

	const Dictionary lc = loaded[2];
	CHECK(String(lc["event"]) == "level_complete");
	CHECK(String(lc["level"]) == "w1-3");
	CHECK(String(lc["world"]) == "forest");
	CHECK(int(lc["score"]) == 120);
	CHECK(int(lc["attempt"]) == 2);
	CHECK(int(lc["seconds"]) == 48);

	// Check currency_spent.
	const Dictionary cs = loaded[3];
	CHECK(String(cs["event"]) == "currency_spent");
	CHECK(String(cs["currency"]) == "gold");
	CHECK(int(cs["amount"]) == 250);
	CHECK(String(cs["item_type"]) == "weapon");
	CHECK(String(cs["item_id"]) == "iron_sword");
	CHECK(int(cs["balance"]) == 750);

	// Check item_acquired / item_used.
	const Dictionary ia = loaded[4];
	const Dictionary iu = loaded[5];
	CHECK(String(ia["event"]) == "item_acquired");
	CHECK(String(ia["item_id"]) == "health_potion");
	CHECK(String(iu["event"]) == "item_used");
	CHECK(String(iu["item_id"]) == "health_potion");

	// Check purchase.
	const Dictionary purch = loaded[6];
	CHECK(String(purch["event"]) == "purchase");
	CHECK(String(purch["currency"]) == "USD");
	CHECK(int(purch["amount"]) == 499);
	CHECK(String(purch["item_id"]) == "starter_pack");
	CHECK(String(purch["store"]) == "blazium");

	// Check ad_event.
	const Dictionary ad = loaded[7];
	CHECK(String(ad["event"]) == "ad_event");
	CHECK(String(ad["action"]) == "reward_received");
	CHECK(String(ad["ad_type"]) == "rewarded_video");
	CHECK(String(ad["placement"]) == "revive_popup");

	// Check error_event.
	const Dictionary err = loaded[8];
	CHECK(String(err["event"]) == "error_event");
	CHECK(String(err["severity"]) == "warning");
	CHECK(String(err["message"]) == "Texture cache fallback used");
	CHECK(String(err["where"]) == "res://scenes/dungeon.gd:84");

	// Check screen -> ui_action.
	const Dictionary scr = loaded[9];
	CHECK(String(scr["event"]) == "ui_action");
	CHECK(String(scr["name"]) == "screen_view");
	CHECK(String(scr["screen"]) == "inventory");

	// Check Unicode, quotes, and backslashes survive JSONL roundtrip losslessly.
	const Dictionary uni = loaded[10];
	CHECK(String(uni["event"]) == "level_complete");
	CHECK(String(uni["level"]) == String::utf8("東京-Уровень-المرحلة-🏆"));
	CHECK(String(uni["world"]) == "Boss \"Alpha\" \\ Cave");

	// Refused records captured for the 4 local validation failures.
	const Array refused = a->get_recent_refused_events();
	CHECK(refused.size() == 4);

	// Verify error_event respects the `errors` consent category independently.
	CHECK(a->set_category_consent("errors", false) == OK);
	const int before_err_declined = a->get_queue_size();
	a->error_event(Analytics::SEVERITY_ERROR, "Should be blocked when errors declined");
	CHECK(a->get_queue_size() == before_err_declined);
#else
	CHECK(Analytics::get_singleton() != nullptr);
#endif
}

void test_analytics_global_fields_and_user_properties_precedence() {
#ifdef ANALYTICS_ENABLED
	Analytics *a = Analytics::get_singleton();
	REQUIRE(a != nullptr);
	_enable_game_analytics(true);
	const String dir = _analytics_test_dir("global_precedence");
	_reset_queue_dir(dir);
	a->set_consent(true);
	a->set_anonymous(false);

	// Global fields must never overwrite event's own fields or reserved keys.
	Dictionary globals;
	globals["difficulty"] = "hard";
	globals["score"] = 999999;
	globals["event"] = "spoofed_name";
	a->set_global_fields(globals);

	// set_user_properties must MERGE across calls and never overwrite event fields.
	Dictionary up1;
	up1["tier"] = "pro";
	up1["score"] = 888888;
	a->set_user_properties(up1);
	Dictionary up2;
	up2["region"] = "us";
	a->set_user_properties(up2);

	a->set_player_group("cohort", "beta_a");

	Dictionary ev_fields;
	ev_fields["world"] = "forest";
	ev_fields["score"] = 120;
	a->level_complete("w1-3", ev_fields);

	const TypedArray<Dictionary> loaded = AnalyticsQueue::load(dir);
	REQUIRE(loaded.size() == 1);
	const Dictionary row = loaded[0];
	CHECK(String(row["event"]) == "level_complete");
	CHECK(String(row["level"]) == "w1-3");
	CHECK(String(row["difficulty"]) == "hard");
	CHECK(int(row["score"]) == 120); // Event's own score wins over global (999999) and user_properties (888888)!
	CHECK(String(row["tier"]) == "pro"); // Merged from first set_user_properties call!
	CHECK(String(row["region"]) == "us"); // Merged from second set_user_properties call!
	CHECK(String(row["cohort"]) == "beta_a");
	const Dictionary props = row.get("properties", Dictionary());
	CHECK(int(props["score"]) == 120);
	CHECK(String(props["tier"]) == "pro");
	CHECK(String(props["region"]) == "us");
	CHECK(String(props["difficulty"]) == "hard");
#else
	CHECK(Analytics::get_singleton() != nullptr);
#endif
}

void test_analytics_app_id_no_project_name_fallback() {
#ifdef ANALYTICS_ENABLED
	Analytics *a = Analytics::get_singleton();
	REQUIRE(a != nullptr);
	REQUIRE(ProjectSettings::get_singleton() != nullptr);
	const String orig_name = String(ProjectSettings::get_singleton()->get_setting("application/config/name", String()));

	ProjectSettings::get_singleton()->set("application/config/name", "My Display Project Name");
	ProjectSettings::get_singleton()->set("application/analytics/app_id", String());
	ProjectSettings::get_singleton()->set("application/crash_reporter/app_id", String());

	// Missing app_id must NEVER fall back to application/config/name.
	CHECK(a->get_app_id().is_empty());

	// When both analytics/app_id and crash_reporter/app_id are set to different values,
	// analytics/app_id wins instead of being silently overridden by crash_reporter/app_id.
	ProjectSettings::get_singleton()->set("application/analytics/app_id", "analytics-explicit-app");
	ProjectSettings::get_singleton()->set("application/crash_reporter/app_id", "crash-conflicting-app");
	CHECK(a->get_app_id() == "analytics-explicit-app");

	ProjectSettings::get_singleton()->set("application/config/name", orig_name);
	ProjectSettings::get_singleton()->set("application/analytics/app_id", "analytics-unit-test");
	ProjectSettings::get_singleton()->set("application/crash_reporter/app_id", String());
#else
	CHECK(Analytics::get_singleton() != nullptr);
#endif
}

void test_analytics_reset_install_id_preserves_session_end() {
#ifdef ANALYTICS_ENABLED
	Analytics *a = Analytics::get_singleton();
	REQUIRE(a != nullptr);
	_enable_game_analytics(true);
	const String dir = _analytics_test_dir("reset_session_end");
	_reset_queue_dir(dir);
	a->set_consent(true);

	// Start a normal session, then reset install ID mid-run, then shut down.
	a->report_user_data_dir_ready();
	CHECK(a->get_queue_size() == 1);
	const String first_sid = a->get_session_id();
	CHECK(a->get_agreed_session_id().is_empty()); // The answer came from code, without the text that names it.
	Dictionary yes;
	yes[TelemetryConsent::CATEGORY_USAGE] = true;
	CHECK(TelemetryConsent::set_choices(yes, 2) == OK);
	CHECK(a->get_agreed_session_id() == first_sid);
	CHECK(a->reset_install_id() == OK);
	CHECK(a->get_agreed_session_id().is_empty());
	CHECK(a->get_queue_size() == 0);
	const String second_sid = a->get_session_id();
	CHECK(second_sid != first_sid);

	a->notify_shutdown();
	const TypedArray<Dictionary> loaded = AnalyticsQueue::load(dir);
	bool found_session_end = false;
	for (int i = 0; i < loaded.size(); i++) {
		const Dictionary row = loaded[i];
		if (String(row.get("event", String())) == "session_end") {
			found_session_end = true;
			CHECK(String(row.get("session_id", String())) == second_sid);
			CHECK(row.has("seconds"));
		}
	}
	CHECK(found_session_end);
	a->_reset_for_testing();
#else
	CHECK(Analytics::get_singleton() != nullptr);
#endif
}

void test_analytics_pause_resume_and_unclean_recovery() {
#ifdef ANALYTICS_ENABLED
	Analytics *a = Analytics::get_singleton();
	REQUIRE(a != nullptr);
	_enable_game_analytics(true);
	const String dir = _analytics_test_dir("pause_resume");
	_reset_queue_dir(dir);
	a->set_consent(true);

	// 1. Seed an unclosed previous session checkpoint and start a new session -> recovery session_end emitted first!
	// Use recent times, as the queue drops events that are older than 7 days.
	const int64_t base_time = int64_t(Time::get_singleton()->get_unix_time_from_system()) - 86400;
	Dictionary unclosed;
	unclosed["session_id"] = "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa";
	unclosed["app_id"] = "analytics-unit-test";
	unclosed["started_at"] = base_time;
	unclosed["last_seen_at"] = base_time + 300;
	{
		Ref<FileAccess> f = FileAccess::open(dir.path_join("session_state.json"), FileAccess::WRITE);
		REQUIRE(f.is_valid());
		f->store_string(JSON::stringify(unclosed, "", false));
	}

	const String early_sid = a->get_session_id();
	a->start_session();
	const String sid1 = a->get_session_id();
	CHECK_MESSAGE(sid1 == early_sid, "Events sent before the first session starts belong to it.");
	TypedArray<Dictionary> loaded = AnalyticsQueue::load(dir);
	REQUIRE(loaded.size() == 2);
	const Dictionary r0 = loaded[0];
	const Dictionary r1 = loaded[1];
	CHECK(String(r0["event"]) == "session_end");
	CHECK(String(r0["session_id"]) == "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa");
	CHECK(int(r0["seconds"]) == 300);
	CHECK(String(r0["ending"]) == "recovered");
	CHECK(String(r1["event"]) == "session_start");
	CHECK(String(r1["session_id"]) == sid1);

	// 2. Short pause (< 30 min) keeps the same session alive.
	a->notify_application_paused(base_time + 1200);
	a->notify_application_resumed(base_time + 1800);
	CHECK(a->get_session_id() == sid1);

	// 3. Long pause (>= 30 min) splits into a new session with session_end + session_start.
	a->notify_application_paused(base_time + 2200);
	a->notify_application_resumed(base_time + 4200);
	const String sid2 = a->get_session_id();
	CHECK(sid2 != sid1);
	loaded = AnalyticsQueue::load(dir);
	REQUIRE(loaded.size() == 4);
	const Dictionary r2 = loaded[2];
	const Dictionary r3 = loaded[3];
	CHECK(String(r2["event"]) == "session_end");
	CHECK(String(r2["session_id"]) == sid1);
	CHECK(String(r3["event"]) == "session_start");
	CHECK(String(r3["session_id"]) == sid2);
#else
	CHECK(Analytics::get_singleton() != nullptr);
#endif
}

void test_analytics_tiered_queue_eviction() {
	const String dir = _analytics_test_dir("tiered_eviction");
	_reset_queue_dir(dir);

	TypedArray<Dictionary> events;
	Dictionary s_ev;
	s_ev["event"] = "session_start";
	s_ev["event_id"] = "00000000000000000000000000000001";
	events.push_back(s_ev);

	Dictionary p_ev;
	p_ev["event"] = "purchase";
	p_ev["event_id"] = "00000000000000000000000000000002";
	events.push_back(p_ev);

	for (int i = 0; i < 6; i++) {
		Dictionary free_ev;
		free_ev["event"] = "custom_noise";
		free_ev["event_id"] = vformat("1000000000000000000000000000000%d", i);
		free_ev["pad"] = String("x").repeat(200);
		events.push_back(free_ev);
	}

	// Cap smaller than total bytes so Tier 1 events must be evicted first while Tier 3 survive.
	CHECK(AnalyticsQueue::replace(dir, events, 500) == OK);
	const TypedArray<Dictionary> kept = AnalyticsQueue::load(dir);
	bool has_session = false;
	bool has_purchase = false;
	int noise_count = 0;
	for (int i = 0; i < kept.size(); i++) {
		const String name = String(Dictionary(kept[i]).get("event", String()));
		if (name == "session_start") {
			has_session = true;
		} else if (name == "purchase") {
			has_purchase = true;
		} else if (name == "custom_noise") {
			noise_count++;
		}
	}
	CHECK(has_session);
	CHECK(has_purchase);
	CHECK(noise_count < 6);
}

void test_analytics_endpoint_address() {
	CHECK(AnalyticsHTTP::normalize_endpoint("https://stats.example.com") == "https://stats.example.com/v1/events");
	CHECK(AnalyticsHTTP::normalize_endpoint(" https://stats.example.com:8443/ ") == "https://stats.example.com:8443/v1/events");
	CHECK(AnalyticsHTTP::normalize_endpoint("https://stats.example.com?key=a/b") == "https://stats.example.com/v1/events?key=a/b");
	CHECK(AnalyticsHTTP::normalize_endpoint("").is_empty());
	for (const char *address : {
				 "https://stats.example.com/collect",
				 "https://stats.example.com/collect/",
				 "https://stats.example.com/collect?key=1",
				 "https://api.blazium.online/api/v1/public/events",
				 "http://127.0.0.1:8080/v1/events" }) {
		CHECK(AnalyticsHTTP::normalize_endpoint(address) == address);
	}
	CHECK(AnalyticsHTTP::delete_endpoint("https://api.blazium.online/api/v1/public/events") == "https://api.blazium.online/api/v1/public/telemetry/delete");
	CHECK(AnalyticsHTTP::delete_endpoint("https://stats.example.com/v1/events?key=1") == "https://stats.example.com/api/v1/public/telemetry/delete?key=1");
}

void test_analytics_clock_changes() {
	const int64_t start = 1800000000;
	const int64_t month = 30 * 86400;
	CHECK(AnalyticsQueue::expiry_time(start, 60000, start + 60) == start + 60);
	CHECK(AnalyticsQueue::expiry_time(start, 60000, start + 60 + month) == start + 60);
	CHECK(AnalyticsQueue::expiry_time(start, 60000, start + 60 - month) == start + 60 - month);
	CHECK(AnalyticsQueue::expiry_time(start, uint64_t(month) * 1000, start + month) == start + month);
}

void test_analytics_http_403_429_and_refused_events() {
#ifdef ANALYTICS_ENABLED
	const Dictionary hints = AnalyticsHTTP::parse_hints("{\"ok\":true,\"count\":2,\"rejected\":[],\"results\":[{\"index\":0,\"ok\":true},{\"index\":1,\"ok\":true,\"warnings\":[{\"field\":\"points\",\"message\":\"level_complete has no field points. Did you mean score?\"}]}]}");
	CHECK(hints.size() == 1);
	CHECK(String(hints.get(1, String())) == "level_complete has no field points. Did you mean score?");
	CHECK(AnalyticsHTTP::parse_hints("{\"results\":null}").is_empty());
	CHECK(AnalyticsHTTP::parse_hints(String()).is_empty());

	Analytics *a = Analytics::get_singleton();
	REQUIRE(a != nullptr);
	_enable_game_analytics(true);
	const String dir = _analytics_test_dir("http_behaviors");
	_reset_queue_dir(dir);

	Ref<TCPServer> server;
	server.instantiate();
	REQUIRE(server->listen(0, IPAddress("127.0.0.1")) == OK);
	const int port = server->get_local_port();
	REQUIRE(port > 0);

	ProjectSettings::get_singleton()->set("application/analytics/install_health", true);
	a->set_consent(true);
	a->start_session();
	a->process_frame(); // Drain initial boot_ok before configuring the mock HTTP endpoint.
	AnalyticsQueue::clear(dir);
	ProjectSettings::get_singleton()->set("application/analytics/endpoint", vformat("http://127.0.0.1:%d/api/v1/public/events", port));

	// --- Case A: 202 partial with rejected row emits refusal record & acknowledges queue ---
	a->level_start("w1-1");
	a->track("boss_killed");
	REQUIRE(a->get_queue_size() == 2);
	a->flush();
	String req_text;
	REQUIRE(_serve_one_http_request(server, a, "202 Accepted", String(),
			"{\"ok\":true,\"count\":1,\"inserted\":1,\"rejected\":[{\"index\":1,\"code\":4158,\"message\":\"boss_killed is not a standard, registered or funnel event\"}]}",
			req_text));
	for (int i = 0; i < 200 && a->get_queue_size() > 0; i++) {
		a->process_frame();
		OS::get_singleton()->delay_usec(2000);
	}
	CHECK(a->get_queue_size() == 0);
	CHECK(req_text.contains("\"partial\":true"));
	const int64_t sent_at = req_text.get_slice("\"sent_at\":", 1).get_slice(",", 0).to_int();
	CHECK(Math::abs(sent_at - int64_t(Time::get_singleton()->get_unix_time_from_system())) < 60);
	CHECK(req_text.contains("X-App-Id: analytics-unit-test"));
	const Array refused = a->get_recent_refused_events();
	REQUIRE(refused.size() == 1);
	CHECK(String(Dictionary(refused[0]).get("event", String())) == "boss_killed");
	CHECK(String(Dictionary(refused[0]).get("reason", String())).contains("4158"));

	// --- Case B: 429 with Retry-After keeps queue with unchanged event_id & honors Retry-After ---
	a->level_start("w2-1");
	const TypedArray<Dictionary> before_429 = AnalyticsQueue::load(dir);
	REQUIRE(before_429.size() == 1);
	const Dictionary b429 = before_429[0];
	const String id_before_429 = String(b429["event_id"]);
	const uint64_t ticks_before_429 = OS::get_singleton()->get_ticks_msec();
	a->flush();
	REQUIRE(_serve_one_http_request(server, a, "429 Too Many Requests", "Retry-After: 45\r\n",
			"{\"success\":false,\"error\":{\"code\":4290,\"message\":\"Too many analytics requests\"}}",
			req_text));
	for (int i = 0; i < 200 && a->_get_next_flush_msec() < ticks_before_429 + 44000; i++) {
		a->process_frame();
		OS::get_singleton()->delay_usec(2000);
	}
	CHECK(a->_get_next_flush_msec() >= ticks_before_429 + 44000);
	const TypedArray<Dictionary> after_429 = AnalyticsQueue::load(dir);
	REQUIRE(after_429.size() == 1);
	const Dictionary a429 = after_429[0];
	CHECK(String(a429["event_id"]) == id_before_429);

	// --- Case C: 403 code 4030 wrong build pauses automatic retries (no infinite retry loop!) ---
	a->flush();
	REQUIRE(_serve_one_http_request(server, a, "403 Forbidden", String(),
			"{\"success\":false,\"error\":{\"code\":4030,\"message\":\"Unknown build id for this app\"}}",
			req_text));
	for (int i = 0; i < 200 && !a->is_build_paused(); i++) {
		a->process_frame();
		OS::get_singleton()->delay_usec(2000);
	}
	CHECK(a->is_build_paused());
	// Subsequent process_frame() and flush() must NOT send any more requests for this build.
	a->process_frame();
	a->flush();
	OS::get_singleton()->delay_usec(20000);
	CHECK(!server->is_connection_available());

	// --- Case D: delete_my_data() sends POST /api/v1/public/telemetry/delete with install_id in JSON body ---
	REQUIRE(!a->get_install_id().is_empty());
	const String old_install_id = a->get_install_id();
	CHECK(a->delete_my_data() == OK);
	CHECK(a->get_queue_size() == 0);
	CHECK(!FileAccess::exists(dir.path_join("install_id")));
	REQUIRE(_serve_one_http_request(server, a, "200 OK", String(),
			"{\"ok\":true,\"deleted_events\":1}",
			req_text));
	CHECK(req_text.contains("POST /api/v1/public/telemetry/delete "));
	CHECK(!req_text.contains("?install_id="));
	CHECK(req_text.contains("\"install_id\":\"" + old_install_id + "\""));
	for (int i = 0; i < 50; i++) {
		a->process_frame();
		OS::get_singleton()->delay_usec(2000);
	}

	server->stop();
	ProjectSettings::get_singleton()->set("application/analytics/endpoint", String());
	ProjectSettings::get_singleton()->set("application/analytics/install_health", false);
#else
	CHECK(Analytics::get_singleton() != nullptr);
#endif
}

void test_analytics_play_session_needs_the_new_text() {
#ifdef ANALYTICS_ENABLED
	Analytics *a = Analytics::get_singleton();
	REQUIRE(a != nullptr);
	_enable_game_analytics(true);
	const String dir = _analytics_test_dir("play_session");
	_reset_queue_dir(dir);
	Ref<TCPServer> server;
	server.instantiate();
	REQUIRE(server->listen(0, IPAddress("127.0.0.1")) == OK);
	ProjectSettings::get_singleton()->set("application/analytics/install_health", true);

	const String endpoint = vformat("http://127.0.0.1:%d/api/v1/public/events", server->get_local_port());
	const auto send = [&](int p_count) {
		ProjectSettings::get_singleton()->set("application/analytics/endpoint", endpoint);
		a->flush();
		String text;
		CHECK(_serve_one_http_request(server, a, "202 Accepted", String(), vformat("{\"ok\":true,\"count\":%d,\"inserted\":%d,\"rejected\":[]}", p_count, p_count), text));
		for (int i = 0; i < 200 && a->get_queue_size() > 0; i++) {
			a->process_frame();
			OS::get_singleton()->delay_usec(2000);
		}
		CHECK(a->get_queue_size() == 0);
		ProjectSettings::get_singleton()->set("application/analytics/endpoint", String());
		return text;
	};

	// A yes to the older words: launch events as before, and no record of the session.
	a->set_consent(true);
	a->start_session();
	a->process_frame();
	a->level_start("w0-1");
	a->_alive_due_for_testing();
	const String before = send(a->get_queue_size());
	CHECK(before.contains("session_start"));
	CHECK(!before.contains("sessions_agreed"));
	CHECK(!before.contains("session_alive"));

	// A yes in the window to the text that names it.
	Dictionary yes;
	yes[TelemetryConsent::CATEGORY_USAGE] = true;
	const String older = a->get_session_id();
	CHECK(a->set_consent_from_window(yes, 2) == OK);
	CHECK(a->get_session_id() != older); // What happened before the yes stays out of the record.
	CHECK(a->get_agreed_session_id() == a->get_session_id());
	const TypedArray<Dictionary> waiting = AnalyticsQueue::load(dir);
	REQUIRE(waiting.size() == 2);
	const Dictionary old_end = waiting[0];
	const Dictionary new_start = waiting[1];
	CHECK(String(old_end["event"]) == "session_end");
	CHECK(String(old_end["session_id"]) == older);
	CHECK(!old_end.has("_sessions_agreed"));
	CHECK(String(new_start["event"]) == "session_start");
	CHECK(bool(new_start.get("_sessions_agreed", false)));
	// The same answer again changes nothing.
	CHECK(a->set_consent_from_window(yes, 2) == OK);
	CHECK(a->get_agreed_session_id() == String(new_start["session_id"]));
	a->process_frame();
	AnalyticsQueue::clear(dir);
	a->_alive_due_for_testing();
	a->level_start("w1-1");
	const String after = send(2);
	const Dictionary batch = JSON::parse_string(after.substr(after.find("\r\n\r\n") + 4));
	CHECK(bool(batch.get("sessions_agreed", false)));
	const Array events = batch.get("events", Array());
	REQUIRE(events.size() == 2);
	CHECK(!Dictionary(events[0]).has("_sessions_agreed"));
	const Dictionary alive = events[1];
	CHECK(String(alive["event"]) == "session_alive");
	CHECK(String(alive["session_id"]) == a->get_session_id());
	CHECK(!Dictionary(alive["properties"]).has("errors")); // The player did not allow script errors.

	// The next sign of life comes a minute later, not with every batch.
	a->level_start("w1-2");
	CHECK(!send(1).contains("session_alive"));

	// A yes that cannot be saved still counts for this run.
	const String blocked = dir.path_join("blocked");
	{
		Ref<FileAccess> f = FileAccess::open(blocked, FileAccess::WRITE);
		REQUIRE(f.is_valid());
		f->store_string("a file, not a folder");
	}
	OS::get_singleton()->set_environment("BLAZIUM_TELEMETRY_CONSENT_PATH", blocked.path_join("telemetry_consent.json"));
	CHECK(a->get_agreed_session_id().is_empty());
	ERR_PRINT_OFF;
	CHECK(a->set_consent_from_window(yes, 2) != OK);
	ERR_PRINT_ON;
	CHECK(!a->get_agreed_session_id().is_empty());
	OS::get_singleton()->set_environment("BLAZIUM_TELEMETRY_CONSENT_PATH", String());
	TelemetryConsent::clear_runtime_cache();
	DirAccess::remove_absolute(blocked);

	server->stop();
	a->_reset_for_testing();
	ProjectSettings::get_singleton()->set("application/analytics/install_health", false);
#else
	CHECK(Analytics::get_singleton() != nullptr);
#endif
}

void test_analytics_performance_session() {
#ifdef ANALYTICS_ENABLED
	Analytics *a = Analytics::get_singleton();
	REQUIRE(a != nullptr);
	_enable_game_analytics(true);
	_reset_queue_dir(_analytics_test_dir("performance_session"));
	a->_reset_for_testing();
	const auto answer = [&](bool p_usage, int p_text) {
		Dictionary choices;
		choices[TelemetryConsent::CATEGORY_USAGE] = p_usage;
		choices[TelemetryConsent::CATEGORY_PERFORMANCE] = true;
		CHECK(a->set_consent_from_window(choices, p_text) == OK);
	};
	const String run = String("c3").repeat(16);

	// The game's own window, and the text before the one that names it.
	answer(true, 0);
	CHECK(a->get_performance_session_id(run).is_empty());
	answer(true, 2);
	CHECK(a->is_play_session_agreed());
	CHECK(a->get_performance_session_id(run).is_empty());

	// The new yes brings the number, and the running session goes on.
	a->start_session();
	const String session = a->get_session_id();
	CHECK(a->get_performance_session_id(session).is_empty());
	answer(true, 3);
	CHECK(a->get_session_id() == session);
	CHECK(a->get_performance_session_id(session) == session);
	CHECK(a->get_performance_session_id(String()) == session); // Without capture_context.

	// Without usage events it is the number of the run, but never that of the ended session.
	answer(false, 3);
	CHECK(a->get_performance_session_id(session).is_empty());
	CHECK(a->get_performance_session_id(String()).is_empty());
	CHECK(a->get_performance_session_id(run) == run);

	// A yes to usage from code does not name play sessions.
	a->set_consent(true);
	CHECK(!a->is_play_session_agreed());
	CHECK(a->get_performance_session_id(run).is_empty());

	// A run that begins with an earlier no to usage events. The crash report takes the number
	// of the run, and performance data has it too. A yes must not turn it into a play session.
	for (const bool from_code : { false, true }) {
		answer(false, 3);
		a->_reset_for_testing();
		const String before = a->get_session_id();
		CHECK(a->get_performance_session_id(before) == before);
		if (from_code) {
			a->set_consent(true);
		} else {
			answer(true, 3);
		}
		const String agreed = a->get_session_id();
		CHECK(agreed.length() == 32);
		CHECK(agreed != before);
		a->start_session();
		CHECK(a->get_session_id() == agreed); // What happens after the yes belongs to the session.
		CHECK(a->get_performance_session_id(agreed) == (from_code ? String() : agreed));
	}

	Dictionary no;
	no[TelemetryConsent::CATEGORY_USAGE] = false;
	no[TelemetryConsent::CATEGORY_PERFORMANCE] = false;
	CHECK(a->set_telemetry_consent(no) == OK);
	a->_reset_for_testing();
#else
	CHECK(Analytics::get_singleton() != nullptr);
#endif
}

#ifdef TOOLS_ENABLED
static void _write_template(const String &p_path, const Vector<Pair<String, String>> &p_files) {
	Ref<FileAccess> file;
	zlib_filefunc_def io = zipio_create_io(&file);
	zipFile zip = zipOpen2(p_path.utf8().get_data(), APPEND_STATUS_CREATE, nullptr, &io);
	REQUIRE(zip != nullptr);
	for (const Pair<String, String> &entry : p_files) {
		zip_fileinfo info = {};
		REQUIRE(zipOpenNewFileInZip(zip, entry.first.utf8().get_data(), &info, nullptr, 0, nullptr, 0, nullptr, Z_DEFLATED, Z_DEFAULT_COMPRESSION) == ZIP_OK);
		const CharString text = (String("x").repeat(600000) + entry.second).utf8(); // Longer than one read.
		CHECK(zipWriteInFileInZip(zip, text.get_data(), text.length()) == ZIP_OK);
		zipCloseFileInZip(zip);
	}
	zipClose(zip, nullptr);
}

void test_analytics_template_modules() {
	using namespace AnalyticsBuild;
	const String crashes = "application/crash_reporter/upload_mode";
	const String analytics = "application/analytics/require_user_consent";
	const String dir = _analytics_test_dir("template_modules");
	REQUIRE(DirAccess::make_dir_recursive_absolute(dir) == OK);

	// The release build has crash reports, the debug build beside it does not.
	const String ios = dir.path_join("ios.zip");
	_write_template(ios, { { "libgodot_camera.ios.debug.xcframework/ios-arm64/libgodot_camera.a", crashes }, { "libgodot.ios.debug.xcframework/ios-arm64/libgodot.a", analytics }, { "libgodot.ios.release.xcframework/ios-arm64/libgodot.a", analytics + crashes } });
	CHECK(read_template(ios, "ios", "release").read);
	CHECK(read_template(ios, "ios", "release").crashes);
	CHECK(read_template(ios, "ios", "debug").read);
	CHECK(read_template(ios, "ios", "debug").analytics);
	CHECK(!read_template(ios, "ios", "debug").crashes);

	const String macos = dir.path_join("macos.zip");
	_write_template(macos, { { "macos_template.app/Contents/MacOS/blazium_macos_debug.universal", crashes }, { "macos_template.app/Contents/MacOS/blazium_macos_release.universal", analytics } });
	CHECK(read_template(macos, "macos", "debug").crashes);
	CHECK(read_template(macos, "macos", "release").read);
	CHECK(!read_template(macos, "macos", "release").crashes);

	const String android = dir.path_join("android_release.apk");
	_write_template(android, { { "classes.dex", String() }, { "lib/arm64-v8a/libgodot_android.so", crashes } });
	CHECK(read_template(android, "android", "release").crashes);

	// Without an engine that can be read, nothing is known.
	CHECK(!read_template(android, "ios", "release").read);
	CHECK(!read_template(dir.path_join("missing.zip"), "macos", "release").read);
	const String broken = dir.path_join("broken.zip");
	{
		Ref<FileAccess> file = FileAccess::open(broken, FileAccess::WRITE);
		REQUIRE(file.is_valid());
		file->store_string("not a template");
	}
	CHECK(!read_template(broken, "ios", "release").read);

	const String linux_template = dir.path_join("linux_release.x86_64");
	{
		Ref<FileAccess> file = FileAccess::open(linux_template, FileAccess::WRITE);
		REQUIRE(file.is_valid());
		file->store_string(analytics + " " + crashes);
	}
	CHECK(read_template(linux_template, "linux", "release").analytics);
	CHECK(read_template(linux_template, "linux", "release").crashes);
	for (const String &path : { ios, macos, android, broken, linux_template }) {
		DirAccess::remove_absolute(path);
	}
	DirAccess::remove_absolute(dir);
}

void test_analytics_endpoint_warning() {
	ProjectSettings *ps = ProjectSettings::get_singleton();
	REQUIRE(ps != nullptr);
	const Variant enabled = ps->get_setting("application/analytics/enabled", false);
	const Variant endpoint = ps->get_setting("application/analytics/endpoint", String());
	const Variant school = ps->get_setting("application/analytics/school_project", false);

	ps->set("application/analytics/school_project", false);
	ps->set("application/analytics/endpoint", String());
	ps->set("application/analytics/enabled", false);
	CHECK(AnalyticsBuild::endpoint_warning().is_empty());
	ps->set("application/analytics/enabled", true);
	CHECK(AnalyticsBuild::endpoint_warning().contains("application/analytics/endpoint"));
	ps->set("application/analytics/endpoint", "  ");
	CHECK(!AnalyticsBuild::endpoint_warning().is_empty());
	ps->set("application/analytics/school_project", true); // Sends nothing on purpose.
	CHECK(AnalyticsBuild::endpoint_warning().is_empty());
	ps->set("application/analytics/school_project", false);
	ps->set("application/analytics/endpoint", "https://analytics.example.com");
	CHECK(AnalyticsBuild::endpoint_warning().is_empty());

	ps->set("application/analytics/enabled", enabled);
	ps->set("application/analytics/endpoint", endpoint);
	ps->set("application/analytics/school_project", school);
}

static void _write_bytes(const String &p_path, const Vector<uint8_t> &p_bytes) {
	Ref<FileAccess> f = FileAccess::open(p_path, FileAccess::WRITE);
	REQUIRE(f.is_valid());
	f->store_buffer(p_bytes.ptr(), p_bytes.size());
}

static Vector<uint8_t> _make_synthetic_pe(uint16_t p_machine) {
	Vector<uint8_t> buf;
	buf.resize(128);
	buf.fill(0);
	uint8_t *w = buf.ptrw();
	w[0] = 'M';
	w[1] = 'Z';
	w[60] = 64; // e_lfanew = 64
	w[64] = 'P';
	w[65] = 'E';
	w[68] = uint8_t(p_machine & 0xFF);
	w[69] = uint8_t((p_machine >> 8) & 0xFF);
	return buf;
}

static Vector<uint8_t> _make_synthetic_elf(uint16_t p_machine) {
	Vector<uint8_t> buf;
	buf.resize(128);
	buf.fill(0);
	uint8_t *w = buf.ptrw();
	w[0] = 0x7f;
	w[1] = 'E';
	w[2] = 'L';
	w[3] = 'F';
	w[4] = 2; // 64-bit
	w[5] = 1; // little-endian
	w[18] = uint8_t(p_machine & 0xFF);
	w[19] = uint8_t((p_machine >> 8) & 0xFF);
	return buf;
}

class MockExportPlatform : public EditorExportPlatformPC {
public:
	virtual String get_name() const override { return "MockWindows"; }
	virtual String get_os_name() const override { return "Windows"; }
	virtual Ref<Texture2D> get_logo() const override { return Ref<Texture2D>(); }
	virtual bool has_valid_export_configuration(const Ref<EditorExportPreset> &p_preset, String &r_error, bool &r_missing_templates, bool p_debug = false) const override { return true; }
	virtual List<String> get_binary_extensions(const Ref<EditorExportPreset> &p_preset) const override { return List<String>(); }
	virtual String get_template_file_name(const String &p_target, const String &p_arch) const override { return String(); }
	virtual Error export_project(const Ref<EditorExportPreset> &p_preset, bool p_debug, const String &p_path, BitField<EditorExportPlatform::DebugFlags> p_flags = 0, bool p_notify = true) override { return OK; }
};

void test_analytics_editor_export() {
	using namespace AnalyticsBuild;
	CHECK(valid_app("e7fb54b8-46cc-468f-8a94-db3dc7544201"));
	CHECK(!valid_app("editor"));
	CHECK(!valid_app("00000000-0000-0000-0000-000000000000"));
	CHECK(!valid_app("e7fb54b8-46cc-468f-8a94-db3dc754420z"));
	CHECK(valid_field("1.0.0+build-22", 64));
	CHECK(!valid_field("-id", 64));
	CHECK(!valid_field(String("a").repeat(65), 64));
	CHECK(!valid_field("1\nextra", 64));

	const String sha_a = String("a").repeat(64);
	const String sha_b = String("b").repeat(64);
	CHECK(valid_sha256(sha_a));
	CHECK(!valid_sha256("abcd"));
	CHECK(!valid_sha256(String("g").repeat(64)));
	CHECK(parse_sha256_sidecar(sha_a + "  crash_reporter.exe\n") == sha_a);
	CHECK(parse_sha256_sidecar("not-a-hash") == String());

	CHECK(!version_at_least("0.1.12", 0, 1, 13));
	CHECK(!version_at_least("0.1.7", 0, 1, 13));
	CHECK(version_at_least("0.1.13", 0, 1, 13));
	CHECK(version_at_least("v0.1.13", 0, 1, 13));
	CHECK(version_at_least("0.1.14-rc1", 0, 1, 13));
	CHECK(version_at_least("0.2.0", 0, 1, 13));
	CHECK(version_at_least("1.0.0", 0, 1, 13));
	CHECK(!version_at_least("invalid", 0, 1, 13));

	const String yaml = manifest("New\n  extra: true", "0.1.0", "0.1.0", "windows", "x86_64", "stable", sha_a);
	CHECK(yaml.contains("external_id: \"0.1.0\""));
	CHECK(yaml.contains("version: \"0.1.0\""));
	CHECK(yaml.contains("channel: \"stable\""));
	CHECK(yaml.contains("# export_sha256: " + sha_a));
	CHECK(!yaml.contains("\n  extra:"));
	CHECK(manifest("Game", String("a").repeat(33), "v1", "windows", "x86_64", "stable").is_empty());
	CHECK(manifest("Game", "0.2.0", "", "web", "wasm32", "stable").is_empty());

	const ManifestInfo info = inspect_manifest_text(yaml);
	CHECK(info.generated);
	CHECK(info.external_id == "0.1.0");
	CHECK(info.export_sha256 == sha_a);
	CHECK(!same_version_different_build(info, "0.1.0", sha_a));
	CHECK(same_version_different_build(info, "0.1.0", sha_b));
	CHECK(!same_version_different_build(info, "0.2.0", sha_b));
	const ManifestInfo custom = inspect_manifest_text("version: v1\nspec: build\nasset:\n  external_id: \"0.1.0\"\n");
	CHECK(!custom.generated);
	CHECK(!same_version_different_build(custom, "0.1.0", sha_b));

	const String cr_dir = OS::get_singleton()->get_cache_path().path_join("blazium_test_cr_" + itos(OS::get_singleton()->get_ticks_usec()));
	REQUIRE(DirAccess::make_dir_recursive_absolute(cr_dir) == OK);
	const String pe_path = cr_dir.path_join("crash_reporter_windows_x86_64.exe");
	const String elf_path = cr_dir.path_join("crash_reporter_linux_x86_64");
	_write_bytes(pe_path, _make_synthetic_pe(0x8664));
	_write_bytes(elf_path, _make_synthetic_elf(62));

	String err;
	String sha;
	CHECK(verify_crash_reporter_binary(pe_path, "windows", "x86_64", String(), &err, &sha));
	CHECK(valid_sha256(sha));
	CHECK(verify_crash_reporter_binary(pe_path, "windows", "x86_64", sha, &err));
	CHECK(!verify_crash_reporter_binary(pe_path, "windows", "x86_64", sha_b, &err));
	CHECK(err.contains("SHA-256"));
	CHECK(!verify_crash_reporter_binary(pe_path, "windows", "x86_32", String(), &err));
	CHECK(!verify_crash_reporter_binary(pe_path, "linux", "x86_64", String(), &err));

	{
		Ref<FileAccess> vf = FileAccess::open(pe_path + ".version", FileAccess::WRITE);
		REQUIRE(vf.is_valid());
		vf->store_string("0.1.12\n");
	}
	CHECK(!verify_crash_reporter_binary(pe_path, "windows", "x86_64", String(), &err));
	CHECK(err.contains("0.1.13"));

	{
		Ref<FileAccess> vf = FileAccess::open(pe_path + ".version", FileAccess::WRITE);
		REQUIRE(vf.is_valid());
		vf->store_string("0.1.13\n");
	}
	CHECK(verify_crash_reporter_binary(pe_path, "windows", "x86_64", String(), &err));

	{
		Ref<FileAccess> sf = FileAccess::open(pe_path + ".sha256", FileAccess::WRITE);
		REQUIRE(sf.is_valid());
		sf->store_string(sha + "  crash_reporter_windows_x86_64.exe\n");
	}
	CHECK(verify_crash_reporter_binary(pe_path, "windows", "x86_64", String(), &err));

	CHECK(verify_crash_reporter_binary(elf_path, "linux", "x86_64", String(), &err));
	CHECK(!verify_crash_reporter_binary(elf_path, "linux", "x86_32", String(), &err));
	CHECK(!verify_crash_reporter_binary(elf_path, "windows", "x86_64", String(), &err));

	DirAccess::remove_absolute(pe_path + ".version");
	DirAccess::remove_absolute(pe_path + ".sha256");
	DirAccess::remove_absolute(pe_path);
	DirAccess::remove_absolute(elf_path);
	DirAccess::remove_absolute(cr_dir);

	// Verify export failure reporting fixes hardcoded success=true bug.
	const String dir = _analytics_test_dir("export_status");
	_reset_queue_dir(dir);
	const String ok_file = dir.path_join("game.exe");
	{
		Ref<FileAccess> f = FileAccess::open(ok_file, FileAccess::WRITE);
		REQUIRE(f.is_valid());
		f->store_string("ok");
	}
	Ref<MockExportPlatform> platform;
	platform.instantiate();
	int error_count = 0;
	String status;
	// 1. Existing file + zero errors -> success = true.
	CHECK(AnalyticsEditorExportPlugin::evaluate_export_success(platform, 0, "Windows", ok_file, false, error_count, status));
	CHECK(status == "succeeded");
	CHECK(error_count == 0);
	// 2. Missing output file -> success = false.
	CHECK(!AnalyticsEditorExportPlugin::evaluate_export_success(platform, 0, "Windows", dir.path_join("missing.exe"), false, error_count, status));
	CHECK(status == "failed");
	// 3. Export error message added -> success = false with error_count = 1.
	platform->add_message(EditorExportPlatform::EXPORT_MESSAGE_ERROR, "Export", "Simulated failure");
	CHECK(!AnalyticsEditorExportPlugin::evaluate_export_success(platform, 0, "Windows", ok_file, false, error_count, status));
	CHECK(status == "failed");
	CHECK(error_count == 1);
}

void test_analytics_debugger_panel() {
	AnalyticsDebuggerPanel *panel = memnew(AnalyticsDebuggerPanel);
	REQUIRE(panel != nullptr);

	Array preview;
	Dictionary item;
	item["event"] = "level_complete";
	item["timestamp"] = "2026-12-24T10:00:00Z";
	item["event_id"] = "000102030405060708090a0b0c0d0e0f";
	Dictionary props;
	props["level"] = "w1-3";
	props["score"] = 120;
	item["properties"] = props;
	preview.push_back(item);

	panel->update_queue_snapshot(1, true, "accepted", "app-uuid", "1.0.0", "11223344556677889900aabbccddeeff", "active", preview);
	CHECK(panel->get_queued_row_count() == 1);

	panel->add_server_answer("2026-12-24T10:00:01Z", 202, 1, 0, 0, "Accepted 1 event(s).");
	CHECK(panel->get_answer_row_count() == 1);

	panel->add_refused_event("2026-12-24T10:00:02Z", "boss_killed", "4158: boss_killed is not registered");
	CHECK(panel->get_refused_row_count() == 1);

	panel->clear_history();
	CHECK(panel->get_queued_row_count() == 0);
	CHECK(panel->get_answer_row_count() == 0);
	CHECK(panel->get_refused_row_count() == 0);

	memdelete(panel);
}
#endif
