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
#include "core/io/tcp_server.h"
#include "core/os/os.h"
#include "core/os/time.h"
#include "core/templates/hash_set.h"
#include "core/version.h"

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
	for (const char *name : { "telemetry_consent.json", "telemetry_consent.json.tmp", "install_id", "pending_crash.json" }) {
		const String path = p_dir.path_join(name);
		if (FileAccess::exists(path)) {
			DirAccess::remove_absolute(path);
		}
	}
	TelemetryConsent::clear_runtime_cache();
	if (Analytics::get_singleton()) {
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
	ProjectSettings::get_singleton()->set("application/analytics/app_id", "analytics-unit-test");
	ProjectSettings::get_singleton()->set("application/analytics/build_id", "test");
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
	CHECK(row.has("session_id"));
	CHECK(row.has("anonymous"));
	CHECK(String(row.get("event", String())) == "level_complete");
	CHECK(row.has("timestamp"));
	CHECK(int64_t(row.get("client_time", 0)) > 0);
	CHECK(String(row.get("event_id", String())).length() == 32);
	CHECK(row["event_id"] != row["session_id"]);
	CHECK(row.has("properties"));
	CHECK(!row.has("device_uid"));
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

#ifdef TOOLS_ENABLED
#include "modules/analytics/analytics_editor_export_plugin.h"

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

	const String dir = OS::get_singleton()->get_cache_path().path_join("blazium_test_cr_" + itos(OS::get_singleton()->get_ticks_usec()));
	REQUIRE(DirAccess::make_dir_recursive_absolute(dir) == OK);
	const String pe_path = dir.path_join("crash_reporter_windows_x86_64.exe");
	const String elf_path = dir.path_join("crash_reporter_linux_x86_64");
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
	DirAccess::remove_absolute(dir);
}
#endif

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
	CHECK(a->set_telemetry_consent(choices) == OK);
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

	ProjectSettings::get_singleton()->set("application/analytics/endpoint", vformat("http://127.0.0.1:%d/v1/events", port));
	ProjectSettings::get_singleton()->set("application/analytics/install_health", true);

	// Case 1: unset (before choice) with require_user_consent=true -> zero files, zero connections.
	a->track("session_start");
	a->track("perf_sample");
	a->flush();
	a->process_frame();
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
	a->process_frame();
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
	CHECK(a->get_queue_size() == 0);
	CHECK(!FileAccess::exists(AnalyticsQueue::events_path(dir)));
	CHECK(!FileAccess::exists(dir.path_join("install_id")));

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
	for (const char *key : { "app_id", "build_id", "app_version", "build_channel", "engine_version", "session_id", "client_time", "event_id", "anonymous", "event", "timestamp", "properties", "os", "arch", "channel", "seconds", "ms", "_install_health" }) {
		allowed_top_level.insert(key);
	}
	const Array top_keys = row.keys();
	for (int i = 0; i < top_keys.size(); i++) {
		const String k = String(top_keys[i]);
		CHECK(allowed_top_level.has(k));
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

	memdelete(dialog);
}
