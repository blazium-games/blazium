/**************************************************************************/
/*  test_crash_reporter.cpp                                               */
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

#include "test_crash_reporter.h"

#include "modules/crash_reporter/android_exit_record.h"
#include "modules/crash_reporter/breakpad_linuxbsd_windows.h"
#include "modules/crash_reporter/crash_reporter.h"
#include "modules/crash_reporter/crash_reporter_http.h"
#include "modules/crash_reporter/crash_reporter_util.h"
#include "modules/crash_reporter/unclean_exit.h"
#include "modules/modules_enabled.gen.h"

#ifdef MODULE_ANALYTICS_ENABLED
#include "modules/analytics/analytics.h"
#endif

#ifdef MODULE_REGEX_ENABLED
#include "modules/regex/regex.h" // RotatedFileLogger needs the whole class.
#endif

#include "core/config/app_identity.h"
#include "core/config/engine.h"
#include "core/config/project_settings.h"
#include "core/config/telemetry_consent.h"
#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "core/io/json.h"
#include "core/io/logger.h"
#include "core/io/stream_peer_tcp.h"
#include "core/io/tcp_server.h"
#include "core/os/os.h"
#include "core/os/thread.h"
#include "core/os/time.h"
#include "core/string/translation_server.h"
#include "tests/test_utils.h"

void test_crash_reporter_multipart() {
	Vector<uint8_t> dump;
	dump.resize(4);
	dump.write[0] = 'M';
	dump.write[1] = 'D';
	dump.write[2] = 'M';
	dump.write[3] = 'P';
	Vector<uint8_t> log;
	const CrashReporterUtil::MultipartBody body = CrashReporterUtil::build_multipart(dump, "id.dmp", "{\"id\":\"id\"}", log, "id.log", "BOUND");
	CHECK(body.content_type.contains("BOUND"));
	const String as_text = String::utf8((const char *)body.data.ptr(), body.data.size());
	CHECK(as_text.contains("name=\"metadata\""));
	CHECK(as_text.contains("name=\"dump\""));
	CHECK(as_text.contains("MDMP"));
	CHECK(as_text.contains("--BOUND--"));
}

void test_crash_reporter_state_and_scan() {
	const String dir = OS::get_singleton()->get_cache_path().path_join("crash_reporter_test");
	Ref<DirAccess> da = DirAccess::create(DirAccess::ACCESS_FILESYSTEM);
	da->make_dir_recursive(dir);
	const String dump = dir.path_join("2026-01-01T000000_test.dmp");
	{
		Ref<FileAccess> f = FileAccess::open(dump, FileAccess::WRITE);
		REQUIRE(f.is_valid());
		f->store_buffer((const uint8_t *)"MDMP", 4);
	}
	CHECK(CrashReporterUtil::write_text_file(CrashReporterUtil::sidecar_path_for_dump(dump), R"({"metadata":{"kind":"crash"}})") == OK);
	CHECK(CrashReporterUtil::report_id_from_dump_path(dump) == "2026-01-01T000000_test");
	CHECK(CrashReporterUtil::read_state(dump) == CrashReporterUtil::STATE_PENDING);
	const String log = dump.get_basename() + ".log";
	const String line = "Booted: account@example.org session=private api_key=hidden Bearer private-token";
	CHECK(CrashReporterUtil::write_text_file(log, line) == OK);
	const Vector<uint8_t> safe = CrashReporterUtil::redact_log(CrashReporterUtil::read_log_tail(log, 1));
#ifdef MODULE_REGEX_ENABLED
	const String text = String::utf8(reinterpret_cast<const char *>(safe.ptr()), safe.size());
	CHECK(text.contains("Booted:"));
	CHECK(!text.contains("@"));
	CHECK(!text.contains("private"));
	CHECK(!text.contains("hidden"));
	const char *const redactions[][2] = {
		{ "open C:\\Users\\Jane Doe\\game\\save.dat", "open C:\\Users\\<user>\\game\\save.dat" },
		{ "open D:/users/jane/game.pck", "open D:/users/<user>/game.pck" },
		{ "open /home/jane/.local/share/game", "open /home/<user>/.local/share/game" },
		{ "open /Users/jane/Library/game", "open /Users/<user>/Library/game" },
		{ "peer 203.0.113.7:7777 left", "peer <ip>:7777 left" },
		{ "peer 10.0.0.12. Retry", "peer <ip>. Retry" },
		{ "peer 2001:db8::1f joined", "peer <ip> joined" },
		{ "bound to [fe80:0:0:0:1:2:3:4]:7777", "bound to [<ip>]:7777" },
		{ "bound to ::1 only", "bound to <ip> only" },
		{ "GET https://jane:pass@example.org/x", "GET https://<redacted>@example.org/x" },
		{ "password: letmein", "password: <redacted>" },
		// These look alike and have to stay.
		{ "Blazium Engine v4.8.0.1.stable", "Blazium Engine v4.8.0.1.stable" },
		{ "Engine version 4.8.0.1", "Engine version 4.8.0.1" },
		{ "\"version\": \"4.8.0.1\"", "\"version\": \"4.8.0.1\"" },
		{ "driver 31.0.15.5222", "driver 31.0.15.5222" },
		{ "Vulkan 1.3.280 at 12:30:45", "Vulkan 1.3.280 at 12:30:45" },
		{ "Node::add_child, std::abs, a::B2", "Node::add_child, std::abs, a::B2" },
	};
	for (const char *const *redaction : redactions) {
		const CharString raw = redaction[0];
		Vector<uint8_t> bytes;
		bytes.resize(raw.length());
		memcpy(bytes.ptrw(), raw.get_data(), raw.length());
		const Vector<uint8_t> cleaned = CrashReporterUtil::redact_log(bytes);
		CHECK(String::utf8(reinterpret_cast<const char *>(cleaned.ptr()), cleaned.size()) == String(redaction[1]));
	}
#else
	CHECK(safe.is_empty());
#endif
	CHECK(CrashReporterUtil::write_state(dump, CrashReporterUtil::STATE_UPLOADING) == OK);
	CHECK(CrashReporterUtil::read_state(dump) == CrashReporterUtil::STATE_UPLOADING);
	CHECK(CrashReporterUtil::write_state(dump, CrashReporterUtil::STATE_SUBMITTED) == OK);
	CHECK(CrashReporterUtil::read_state(dump) == CrashReporterUtil::STATE_SUBMITTED);

	const TypedArray<Dictionary> pending = CrashReporterUtil::scan_pending_reports(dir, 10, 0);
	CHECK(pending.is_empty());

	CHECK(CrashReporterUtil::write_state(dump, CrashReporterUtil::STATE_PENDING) == OK);
	const TypedArray<Dictionary> again = CrashReporterUtil::scan_pending_reports(dir, 10, 0);
	CHECK(again.size() == 1);
	CHECK(CrashReporterUtil::has_unseen_crash(again));
	CHECK(CrashReporterUtil::write_state(dump, CrashReporterUtil::STATE_FAILED, "No network") == OK);
	CHECK(CrashReporterUtil::has_unseen_crash(CrashReporterUtil::scan_pending_reports(dir, 10, 0)));
	da->remove(CrashReporterUtil::state_path_for_dump(dump));
	CHECK(CrashReporterUtil::has_unseen_crash(CrashReporterUtil::scan_pending_reports(dir, 10, 0)));
	CHECK(CrashReporterUtil::write_text_file(CrashReporterUtil::state_path_for_dump(dump), "shown") == OK);
	const TypedArray<Dictionary> seen = CrashReporterUtil::scan_pending_reports(dir, 10, 0);
	CHECK(seen.size() == 1);
	CHECK_FALSE(CrashReporterUtil::has_unseen_crash(seen));

	CHECK(CrashReporterUtil::discard_report_files(dump) == OK);
	CHECK(!FileAccess::exists(log));
	CHECK(!FileAccess::exists(dump));
}

static void _write_test_report(const String &p_path) {
	Ref<FileAccess> f = FileAccess::open(p_path, FileAccess::WRITE);
	REQUIRE(f.is_valid());
	f->store_buffer((const uint8_t *)"MDMP", 4);
	CHECK(CrashReporterUtil::write_text_file(CrashReporterUtil::sidecar_path_for_dump(p_path), R"({"metadata":{"kind":"crash"}})") == OK);
}

void test_crash_reporter_cleans_game_texts() {
	const char *const texts[][2] = {
		{ "Authorization: Basic dXNlcjpwYXNz", "Authorization: Basic <redacted>" },
		{ "refresh_token=abc123", "refresh_token=<redacted>" },
		{ "access_token: abc123", "access_token: <redacted>" },
		{ "{\"token\":\"abc 123\"}", "{\"token\":\"<redacted>\"}" },
		{ "lobby_code=BCDFGHJK next", "lobby_code=<redacted> next" },
		{ "typed bcdf-gh23", "typed <code>" },
		{ "Mail sam@example.org", "Mail <redacted>" },
		// These look alike and have to stay.
		{ "Parse Error: Unexpected token: Identifier", "Parse Error: Unexpected token: Identifier" },
		{ "adapter 6F9619FF-8B86-D22D-BC42-9F4B77CC4FC9", "adapter 6F9619FF-8B86-D22D-BC42-9F4B77CC4FC9" },
		{ "saved 2023-2024", "saved 2023-2024" },
		{ "Inventory opened", "Inventory opened" },
		{ "", "" },
	};
	for (const char *const *text : texts) {
		CHECK(CrashReporterUtil::redact_text(text[0]) == String(text[1]));
	}

	CHECK(CrashReporterUtil::redact_field("auth_token", "abc") == "<redacted>");
	CHECK(CrashReporterUtil::redact_field("Api-Key", "abc") == "<redacted>");
	CHECK(CrashReporterUtil::redact_field("level", "3") == "3");
	CHECK(CrashReporterUtil::redact_field("game_version", "1.2.3.4") == "1.2.3.4");
	CHECK(CrashReporterUtil::redact_field("server", "10.20.30.40") == "<ip>");
	CHECK(CrashReporterUtil::redact_field("session", "abc") == "abc");

	Dictionary inner;
	inner["note"] = "peer 203.0.113.7";
	inner["password"] = "letmein";
	Array list;
	list.push_back("/home/jane/save");
	list.push_back(inner);
	Dictionary custom;
	custom["shard"] = "eu-1";
	custom["players"] = 4;
	custom["list"] = list;
	custom["jane@example.org"] = true;
	custom["tokens"] = list;
	const Dictionary clean = CrashReporterUtil::redact_value(custom);
	CHECK(clean["shard"] == Variant("eu-1"));
	CHECK(clean["players"] == Variant(4));
	CHECK(clean["tokens"] == Variant("<redacted>"));
	CHECK(clean.has("<redacted>"));
	CHECK(!clean.has("jane@example.org"));
	const Array clean_list = clean["list"];
	CHECK(clean_list[0] == Variant("/home/<user>/save"));
	const Dictionary clean_inner = clean_list[1];
	CHECK(clean_inner["note"] == Variant("peer <ip>"));
	CHECK(clean_inner["password"] == Variant("<redacted>"));
	// The game's own dictionary stays as it is.
	CHECK(inner["password"] == Variant("letmein"));
}

// Puts names of our own in place of the ones of this computer.
struct KnownNamesForTest {
	const char *const keys[8] = { "USERPROFILE", "HOME", "USERNAME", "USER", "LOGNAME", "COMPUTERNAME", "HOSTNAME", "USERDOMAIN" };
	bool existed[8] = {};
	String previous[8];

	explicit KnownNamesForTest(const String &p_home, const String &p_login = "Marigold", const String &p_computer = "MARI-DESKTOP") {
		// Only Windows has the first one.
		const String values[8] = { p_home.begins_with("/") ? String() : p_home, p_home, p_login, p_login, "al", p_computer, "root", "user" };
		for (int i = 0; i < 8; i++) {
			existed[i] = OS::get_singleton()->has_environment(keys[i]);
			previous[i] = OS::get_singleton()->get_environment(keys[i]);
			OS::get_singleton()->set_environment(keys[i], values[i]);
		}
		CrashReporterUtil::free_redact_rules(); // They are read again with the next text.
	}

	~KnownNamesForTest() {
		for (int i = 0; i < 8; i++) {
			if (existed[i]) {
				OS::get_singleton()->set_environment(keys[i], previous[i]);
			} else {
				OS::get_singleton()->unset_environment(keys[i]);
			}
		}
		CrashReporterUtil::free_redact_rules();
	}
};

void test_crash_reporter_cleans_known_names() {
	{
		const KnownNamesForTest names("D:\\Profiles\\Mari Gold");
		const char *const texts[][2] = {
			// The names of the user and the computer outside a path, as whole words.
			{ "Hello marigold, on Mari-Desktop.", "Hello <user>, on <computer>." },
			{ "marigolds grow, Marigold_2 too", "marigolds grow, <user>_2 too" },
			{ "marigold@example.org", "<redacted>" },
			// Two letters, and names that nobody is called by, stay.
			{ "al /root/Main user://logs/game.log", "al /root/Main user://logs/game.log" },
			// A home folder in another place, with both kinds of slashes.
			{ "open D:\\Profiles\\Mari Gold\\save.dat", "open D:\\Profiles\\<user>\\save.dat" },
			{ "open d:/profiles/mari gold/save.dat", "open d:/profiles/<user>/save.dat" },
			{ "{\"p\":\"D:\\\\Profiles\\\\Mari Gold\\\\x\"}", "{\"p\":\"D:\\\\Profiles\\\\<user>\\\\x\"}" },
			{ "D:/Profiles/Mari Golden/x", "D:/Profiles/Mari Golden/x" },
		};
		for (const char *const *text : texts) {
			CHECK(CrashReporterUtil::redact_text(text[0]) == String(text[1]));
		}
	}
	{
		const KnownNamesForTest names("/Users/Mari Gold");
		CHECK(CrashReporterUtil::redact_text("no file /Users/Mari Gold") == "no file /Users/<user>");
		CHECK(CrashReporterUtil::redact_text("Hello Mari Gold") == "Hello <user>");
	}
	{
		// The folder of a service has an ordinary name. It goes from paths, but the word stays.
		const KnownNamesForTest names("/srv/tetra", "game", "server");
		const char *const texts[][2] = {
			{ "open /srv/tetra/save.dat", "open /srv/<user>/save.dat" },
			{ "copy /mnt/tetra/a /mnt/Game/b", "copy /mnt/<user>/a /mnt/<user>/b" },
			{ "in C:\\old\\game", "in C:\\old\\<user>" },
			{ "game/save.dat", "<user>/save.dat" },
			{ "The game Tetra waits for the server", "The game Tetra waits for the server" },
			{ "Cannot load res://game/tetra.tscn", "Cannot load res://game/tetra.tscn" },
			{ "\"res://a/game\" /b/game", "\"res://a/game\" /b/<user>" },
			{ "res://a.png,/mnt/game/x;/mnt/game", "res://a.png,/mnt/<user>/x;/mnt/<user>" },
			{ "//server/share", "//<computer>/share" },
		};
		for (const char *const *text : texts) {
			CHECK(CrashReporterUtil::redact_text(text[0]) == String(text[1]));
		}
	}
	{
		// The name of a person is hidden everywhere, also when the folder alone would not say so.
		const KnownNamesForTest names("/srv/marigold");
		CHECK(CrashReporterUtil::redact_text("Hello marigold") == "Hello <user>");
		CHECK(CrashReporterUtil::redact_text("res://marigold/a.tscn") == "res://<user>/a.tscn");
	}
	{
		const KnownNamesForTest names("/home/CORP/samlee", "al");
		CHECK(CrashReporterUtil::redact_text("Hello samlee") == "Hello <user>");
	}
	for (const char *home : { "/nfs/staff/Jane Doe", "/var/home/Jane Doe", "/homes/Jane Doe" }) {
		// The login is another name, so only the folder tells this one.
		const KnownNamesForTest names(home, "jdoe");
		CHECK(CrashReporterUtil::redact_text("Hello Jane Doe") == "Hello <user>");
		CHECK(CrashReporterUtil::redact_text("Hello jdoe") == "Hello <user>");
	}

	const char *const texts[][2] = {
		// The second word of a name on a Mac that is not this one.
		{ "/Users/Sam Lee/Library/x", "/Users/<user>/Library/x" },
		{ "copy /home/sam to /tmp/x", "copy /home/<user> to /tmp/x" },
		// Start options.
		{ "game --password hunter2 --level 3", "game --password <redacted> --level 3" },
		{ "game --token abc -secret def", "game --token <redacted> -secret <redacted>" },
		{ "--api-key 'a b' --auth_token \"c d\"", "--api-key <redacted> --auth_token <redacted>" },
		{ "[\"--token\", \"abc\", \"--fullscreen\"]", "[\"--token\", <redacted>, \"--fullscreen\"]" },
		{ "--password=hunter2", "--password=<redacted>" },
		{ "--token --fullscreen", "--token --fullscreen" },
		{ "--keyboard fr --monkey 2", "--keyboard fr --monkey 2" },
		{ "Unexpected token - password reset failed", "Unexpected token - password reset failed" },
	};
	for (const char *const *text : texts) {
		CHECK(CrashReporterUtil::redact_text(text[0]) == String(text[1]));
	}
}

void test_crash_reporter_keeps_the_newest() {
	const String dir = OS::get_singleton()->get_cache_path().path_join("crash_reporter_queue_test");
	Ref<DirAccess> da = DirAccess::create(DirAccess::ACCESS_FILESYSTEM);
	da->make_dir_recursive(dir);
	// The older crash has the name that sorts last.
	const String older = dir.path_join("ffffffff-old.dmp");
	const String newer = dir.path_join("00000000-new.dmp");
	const String sent = dir.path_join("88888888-sent.dmp");
	const String script = dir.path_join("script-0123456789abcdef.script");
	_write_test_report(older);
	OS::get_singleton()->delay_usec(1100000); // File times count whole seconds.
	_write_test_report(newer);
	_write_test_report(sent);
	_write_test_report(script);
	CHECK(CrashReporterUtil::write_state(sent, CrashReporterUtil::STATE_SUBMITTED) == OK);

	TypedArray<Dictionary> pending = CrashReporterUtil::scan_pending_reports(dir, 1, 0);
	REQUIRE(pending.size() == 2);
	bool newest_crash = false;
	bool script_error = false;
	for (int i = 0; i < pending.size(); i++) {
		const String path = Dictionary(pending[i])["dump_path"];
		newest_crash |= path == newer;
		script_error |= path == script;
	}
	CHECK(newest_crash);
	CHECK(script_error);

	// A dump without its header was never finished. It is not offered or sent.
	const String broken = dir.path_join("77777777-broken.dmp");
	Ref<FileAccess> unfinished = FileAccess::open(broken, FileAccess::WRITE);
	REQUIRE(unfinished.is_valid());
	unfinished->store_64(0);
	unfinished->store_64(1);
	unfinished.unref();
	CHECK(CrashReporterUtil::scan_pending_reports(dir, 10, 0).size() == 3);
	CrashReporterUtil::prune_old_reports(dir, 10, 0);
	CHECK(FileAccess::exists(broken)); // It may still be written right now.
	CrashReporterUtil::discard_report_files(broken);

	// Without complete details nobody knows that it is a freeze, which the player
	// has to agree to first.
	const String unknown = dir.path_join("66666666-unknown.dmp");
	_write_test_report(unknown);
	CHECK(CrashReporterUtil::scan_pending_reports(dir, 10, 0).size() == 4);
	const String details = CrashReporterUtil::sidecar_path_for_dump(unknown);
	for (const char *text : { "", "{", R"({"metadata": {"kind": "hang")", "[]", "{}", R"({"metadata":"crash"})", R"({"metadata":{"context":{}}})" }) {
		CHECK(CrashReporterUtil::write_text_file(details, text) == OK);
		CHECK(CrashReporterUtil::is_unfinished_report(unknown));
		CHECK(CrashReporterUtil::scan_pending_reports(dir, 10, 0).size() == 3);
	}
	DirAccess::remove_absolute(details);
	CHECK(CrashReporterUtil::is_unfinished_report(unknown));
	CHECK(CrashReporterUtil::scan_pending_reports(dir, 10, 0).size() == 3);
	CrashReporterUtil::discard_report_files(unknown);

	CrashReporterUtil::prune_old_reports(dir, 2, 0);
	CHECK(FileAccess::exists(newer));
	CHECK(FileAccess::exists(older)); // A sent report goes before a waiting one.
	CHECK(!FileAccess::exists(sent));
	CHECK(FileAccess::exists(script));

	CrashReporterUtil::prune_old_reports(dir, 1, 0);
	CHECK(FileAccess::exists(newer));
	CHECK(!FileAccess::exists(older));
	CHECK(FileAccess::exists(script));

	CrashReporterUtil::discard_report_files(newer);
	CrashReporterUtil::discard_report_files(script);
	da->remove(dir);
}

void test_crash_reporter_metadata_json() {
	Dictionary meta;
	meta["id"] = "abc";
	meta["app_id"] = "mygame";
	meta["build_id"] = "build-9";
	const String json = CrashReporterUtil::metadata_to_json(meta);
	CHECK(json.contains("abc"));
	const Dictionary parsed = CrashReporterUtil::parse_metadata_json(json);
	CHECK(String(parsed.get("id", String())) == "abc");
	CHECK(String(parsed.get("app_id", String())) == "mygame");
	CHECK(String(parsed.get("build_id", String())) == "build-9");
	CHECK(CrashReporterUtil::parse_metadata_json("not-json").is_empty());
}

void test_crash_reporter_shared_identity() {
	CrashReporter *cr = CrashReporter::get_singleton();
	REQUIRE(cr != nullptr);
	const Dictionary cfg = cr->get_resolved_config();
	CHECK(cfg.has("app_id"));
	CHECK(cfg.has("build_id"));
	CHECK(!cfg.has("api_key"));

	if (!ProjectSettings::get_singleton()) {
		return;
	}
	ProjectSettings::get_singleton()->set("application/crash_reporter/app_id", String());
	ProjectSettings::get_singleton()->set("application/crash_reporter/build_id", String());
	ProjectSettings::get_singleton()->set("application/analytics/app_id", "analytics-only-app");
	ProjectSettings::get_singleton()->set("application/analytics/build_id", "analytics-only-build");
	CHECK(AppIdentity::resolve_app_id(String(), "fallback") == "analytics-only-app");
	CHECK(AppIdentity::resolve_build_id(String(), "fallback") == "analytics-only-build");

	ProjectSettings::get_singleton()->set("application/analytics/app_id", String());
	ProjectSettings::get_singleton()->set("application/analytics/build_id", String());
	ProjectSettings::get_singleton()->set("application/crash_reporter/app_id", "crash-only-app");
	ProjectSettings::get_singleton()->set("application/crash_reporter/build_id", "crash-only-build");
	CHECK(AppIdentity::resolve_app_id(String(), "fallback") == "crash-only-app");
	CHECK(AppIdentity::resolve_build_id(String(), "fallback") == "crash-only-build");
	CHECK(AppIdentity::resolve_app_id("baked-app", "fallback") == "baked-app");
	CHECK(AppIdentity::resolve_build_id("baked-build", "fallback") == "baked-build");
	CHECK(AppIdentity::resolve_endpoint(String(), "application/crash_reporter/endpoint") == String());
	ProjectSettings::get_singleton()->set("application/crash_reporter/endpoint", "https://project.example/v1/reports");
	CHECK(AppIdentity::resolve_endpoint(String(), "application/crash_reporter/endpoint") == "https://project.example/v1/reports");
	CHECK(AppIdentity::resolve_endpoint("https://baked.example/v1/reports", "application/crash_reporter/endpoint") == "https://baked.example/v1/reports");
	ProjectSettings::get_singleton()->set("application/crash_reporter/endpoint", String());

#ifdef MODULE_ANALYTICS_ENABLED
	Analytics *a = Analytics::get_singleton();
	REQUIRE(a != nullptr);
#ifdef TOOLS_ENABLED
	// The test runner has no editor hint. Compare identities in the same
	// context so Analytics also reads the baked editor release.
	const bool original_hint = Engine::get_singleton()->is_editor_hint();
	Engine::get_singleton()->set_editor_hint(true);
#endif
	const Dictionary acfg = a->get_resolved_config();
	CHECK(!acfg.has("api_key"));
	CHECK(String(cr->get_app_id()) == String(a->get_app_id()));
	CHECK(String(cr->get_build_id()) == String(a->get_build_id()));
#ifdef TOOLS_ENABLED
	Engine::get_singleton()->set_editor_hint(original_hint);
#endif
#endif
}

void test_crash_reporter_own_computer() {
	const String mine = "test-own-game";
	const String other = "test-other-game";
	CHECK(!AppIdentity::is_own_computer(String()));
	CHECK(AppIdentity::set_own_computer(String(), true) != OK);
	REQUIRE(AppIdentity::set_own_computer(mine, true) == OK);
	CHECK(AppIdentity::is_own_computer(mine));
	CHECK_MESSAGE(!AppIdentity::is_own_computer(other), "No other game may learn that a developer plays it.");
	CHECK(AppIdentity::set_own_computer(other, true) == OK);
	CHECK(AppIdentity::set_own_computer(mine, false) == OK);
	CHECK(!AppIdentity::is_own_computer(mine));
	CHECK(AppIdentity::is_own_computer(other));
	CHECK(AppIdentity::set_own_computer(other, false) == OK);
	CHECK(!AppIdentity::is_own_computer(other));
}

void test_crash_reporter_sidecar_sha256() {
	const String dir = OS::get_singleton()->get_cache_path().path_join("crash_reporter_sha_test");
	Ref<DirAccess> da = DirAccess::create(DirAccess::ACCESS_FILESYSTEM);
	REQUIRE(da.is_valid());
	da->make_dir_recursive(dir);
	const String path = dir.path_join("sidecar.bin");
	{
		Ref<FileAccess> f = FileAccess::open(path, FileAccess::WRITE);
		REQUIRE(f.is_valid());
		f->store_buffer((const uint8_t *)"sidecar", 7);
	}
	const String sha = FileAccess::get_sha256(path);
	CHECK(CrashReporterUtil::sidecar_sha256_matches(path, String()));
	CHECK(CrashReporterUtil::sidecar_sha256_matches(path, sha));
	CHECK(CrashReporterUtil::sidecar_sha256_matches(path, sha.to_upper()));
	CHECK(!CrashReporterUtil::sidecar_sha256_matches(path, "ffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff"));
	CHECK(!CrashReporterUtil::sidecar_sha256_matches(path + ".missing", sha));
}

#ifndef TOOLS_ENABLED
// Export templates ignore the editor's environment override and use project
// settings. Never run the consent cleanup test in the normal reports folder.
struct CrashTemplateTestSettings {
	ProjectSettings *settings = ProjectSettings::get_singleton();
	const Variant enabled = settings->get_setting("application/crash_reporter/enabled");
	const Variant consent = settings->get_setting("application/crash_reporter/require_user_consent");
	const Variant folder = settings->get_setting("application/crash_reporter/crash_dir_name");

	const String name = "crash_test_" + itos(OS::get_singleton()->get_process_id()) + "_" + itos(OS::get_singleton()->get_ticks_usec());

	explicit CrashTemplateTestSettings(bool p_require_consent) {
		settings->set_setting("application/crash_reporter/crash_dir_name", name);
		settings->set_setting("application/crash_reporter/enabled", true);
		settings->set_setting("application/crash_reporter/require_user_consent", p_require_consent);
	}

	~CrashTemplateTestSettings() {
		settings->set_setting("application/crash_reporter/crash_dir_name", folder);
		settings->set_setting("application/crash_reporter/enabled", enabled);
		settings->set_setting("application/crash_reporter/require_user_consent", consent);
	}
};
#endif

#ifdef USE_BREAKPAD
struct ScopedCrashTestPath {
	const String key;
	const bool existed;
	const String previous;

	ScopedCrashTestPath(const String &p_key, const String &p_path) :
			key(p_key),
			existed(OS::get_singleton()->has_environment(key)),
			previous(OS::get_singleton()->get_environment(key)) {
		OS::get_singleton()->set_environment(key, p_path);
		TelemetryConsent::clear_runtime_cache();
	}

	~ScopedCrashTestPath() {
		if (existed) {
			OS::get_singleton()->set_environment(key, previous);
		} else {
			OS::get_singleton()->unset_environment(key);
		}
		TelemetryConsent::clear_runtime_cache();
	}
};
#endif

void test_crash_reporter_dump_apis() {
	CrashReporter *cr = CrashReporter::get_singleton();
	REQUIRE(cr != nullptr);
	CHECK(cr->is_available());
	const String last_before = cr->get_last_dump_path();
	(void)last_before;
#ifdef USE_BREAKPAD
	CHECK(cr->is_breakpad_enabled());
	// A developer may already have declined reporting. Never read or change
	// their saved choice, or create a test dump in their real reports folder.
	const bool original_hint = Engine::get_singleton()->is_editor_hint();
	Engine::get_singleton()->set_editor_hint(true);
#ifdef TOOLS_ENABLED
	const String dir = OS::get_singleton()->get_cache_path().path_join("dump_test_" + itos(OS::get_singleton()->get_process_id()) + "_" + itos(OS::get_singleton()->get_ticks_usec()));
	ScopedCrashTestPath crash_dir("BLAZIUM_CRASH_REPORTER_CRASH_DIR", dir);
#else
	CrashTemplateTestSettings test_settings(false);
	const String dir = OS::get_singleton()->get_user_data_dir().path_join(test_settings.name);
#endif
	ScopedCrashTestPath consent("BLAZIUM_TELEMETRY_CONSENT_PATH", dir.path_join("telemetry_consent.json"));
	REQUIRE(cr->get_crash_directory() == dir);
	const String path = cr->write_minidump();
	CHECK(!path.is_empty());
	CHECK(FileAccess::exists(path));
	CHECK(cr->get_last_dump_path() == path);
	CHECK(path.get_base_dir() == cr->get_crash_directory());
	const String meta = path.get_basename() + ".json";
	CHECK(FileAccess::exists(meta));
	// A Windows dump path used to invalidate the entire sidecar. Preserve
	// the original identity and keep the local user directory private.
	const Dictionary fields = CrashReporterUtil::parse_metadata_json(FileAccess::get_file_as_string(meta));
	CHECK(!fields.has("dump_path"));
	CHECK(String(fields.get("id", String())) == path.get_file().get_basename());
	CHECK(String(fields.get("app_id", String())) == cr->get_app_id());
	CHECK(String(fields.get("build_id", String())) == cr->get_build_id());
	if (!path.is_empty() && path.get_base_dir() == dir) {
		CrashReporterUtil::discard_report_files(path);
		// The dump of a freeze can fail half way. The report is still there, and as
		// a freeze it is never sent before the player was asked.
		breakpad_watchdog_enable(true);
		breakpad_fail_next_dump();
		breakpad_write_hang();
		breakpad_watchdog_enable(false);
#ifdef WINDOWS_ENABLED
		// Stopping right after a start must never hang.
		for (int i = 0; i < 1000; i++) {
			breakpad_watchdog_enable(true);
			breakpad_watchdog_enable(false);
		}
#endif
		const TypedArray<Dictionary> waiting = CrashReporterUtil::scan_pending_reports(dir, 10, 0);
		CHECK(waiting.size() == 1);
		for (int i = 0; i < waiting.size(); i++) {
			const Dictionary row = waiting[i];
			const Dictionary report = row["metadata"];
			CHECK(FileAccess::exists(String(row["dump_path"]).get_basename() + ".json"));
			CHECK(String(report.get("build_id", String())) == cr->get_build_id());
			CHECK(String(Dictionary(report.get("metadata", Dictionary())).get("kind", String())) == "hang");
			CrashReporterUtil::discard_report_files(row["dump_path"]);
		}
		CHECK(cr->get_last_dump_path() == path); // It is no crash.
		DirAccess::remove_absolute(dir);
	}
	Engine::get_singleton()->set_editor_hint(original_hint);
#else
	CHECK(!cr->is_breakpad_enabled());
	CHECK(cr->write_minidump().is_empty());
#endif
}

void test_crash_reporter_log_is_written() {
#if defined(USE_BREAKPAD) && defined(MODULE_REGEX_ENABLED)
	CrashReporter *cr = CrashReporter::get_singleton();
	REQUIRE(cr != nullptr);
	const bool original_hint = Engine::get_singleton()->is_editor_hint();
	Engine::get_singleton()->set_editor_hint(true);
	const bool original_backup = FileAccess::is_backup_save_enabled();
	FileAccess::set_backup_save(false); // It would hide the log until it is closed.
#ifdef TOOLS_ENABLED
	const String dir = OS::get_singleton()->get_cache_path().path_join("log_test_" + itos(OS::get_singleton()->get_process_id()) + "_" + itos(OS::get_singleton()->get_ticks_usec()));
	ScopedCrashTestPath crash_dir("BLAZIUM_CRASH_REPORTER_CRASH_DIR", dir);
#else
	CrashTemplateTestSettings test_settings(true);
	const String dir = OS::get_singleton()->get_user_data_dir().path_join(test_settings.name);
#endif
	DirAccess::make_dir_recursive_absolute(dir);
	const String consent_path = dir.path_join("telemetry_consent.json");
	const String log_path = dir + "_game.log"; // Not in the folder that a "no" cleans.
	{
		ScopedCrashTestPath consent("BLAZIUM_TELEMETRY_CONSENT_PATH", consent_path);
		RotatedFileLogger log(log_path, 1);
		cr->set_enabled(true);

		// The player agreed in an earlier start. Then the engine applies the
		// project setting, which is off in a release build.
		CHECK(TelemetryConsent::set_category(TelemetryConsent::CATEGORY_CRASHES, TelemetryConsent::STATE_ACCEPTED) == OK);
		cr->set_log_path(log_path);
		Logger::set_flush_stdout_on_print(false);
		log.logf("%s", "agreed\n");
		CHECK(FileAccess::get_file_as_string(log_path) == "agreed\n");

		// The player takes it back while the game runs.
		CHECK(TelemetryConsent::set_category(TelemetryConsent::CATEGORY_CRASHES, TelemetryConsent::STATE_DECLINED) == OK);
		cr->apply_telemetry_consent();
		log.logf("%s", "declined\n");
		CHECK(FileAccess::get_file_as_string(log_path) == "agreed\n");

		// The project setting works without the crash reporter.
		Logger::set_flush_stdout_on_print(true);
		log.logf("%s", "setting\n");
		CHECK(FileAccess::get_file_as_string(log_path) == "agreed\ndeclined\nsetting\n");

		// The player agrees again.
		Logger::set_flush_stdout_on_print(false);
		CHECK(TelemetryConsent::set_category(TelemetryConsent::CATEGORY_CRASHES, TelemetryConsent::STATE_ACCEPTED) == OK);
		cr->apply_telemetry_consent();
		log.logf("%s", "again\n");
		CHECK(FileAccess::get_file_as_string(log_path).ends_with("again\n"));

		cr->set_log_path(String());
		Logger::set_flush_stdout_on_print(true); // As at the start of the tests.
	}
	DirAccess::remove_absolute(log_path);
	DirAccess::remove_absolute(consent_path);
	DirAccess::remove_absolute(dir);
	FileAccess::set_backup_save(original_backup);
	Engine::get_singleton()->set_editor_hint(original_hint);
#endif
}

void test_crash_reporter_window_language() {
#ifdef USE_BREAKPAD
	// The player changes the language while the game runs. The window that opens
	// right after a crash must not have the one from the start.
	const String original = TranslationServer::get_singleton()->get_locale();
	for (const char *locale : { "de", "fr" }) {
		TranslationServer::get_singleton()->set_locale(locale);
		CrashReporter::get_singleton()->update_reporter_language();
		CHECK(String(breakpad_cached_language()) == locale);
	}
	TranslationServer::get_singleton()->set_locale(original);
	CrashReporter::get_singleton()->update_reporter_language();
	CHECK(String(breakpad_cached_language()) == original);
#endif
}

void test_crash_reporter_consent_and_cleanup() {
	CrashReporter *cr = CrashReporter::get_singleton();
	REQUIRE(cr != nullptr);

#ifdef TOOLS_ENABLED
	const String dir = OS::get_singleton()->get_cache_path().path_join("crash_reporter_consent_test");
#else
	CrashTemplateTestSettings test_settings(true);
	const String dir = cr->get_crash_directory();
	REQUIRE(dir.get_file() == test_settings.name);
#endif
	Ref<DirAccess> da = DirAccess::create(DirAccess::ACCESS_FILESYSTEM);
	REQUIRE(da.is_valid());
	da->make_dir_recursive(dir);

	const String consent_path = dir.path_join("telemetry_consent.json");
	if (FileAccess::exists(consent_path)) {
		DirAccess::remove_absolute(consent_path);
	}
	// Another test can leave a project loaded. The process then counts as the
	// game, which does not use the editor's folder.
	const bool original_hint = Engine::get_singleton()->is_editor_hint();
	Engine::get_singleton()->set_editor_hint(true);
	OS::get_singleton()->set_environment("BLAZIUM_CRASH_REPORTER_CRASH_DIR", dir);
	OS::get_singleton()->set_environment("BLAZIUM_TELEMETRY_CONSENT_PATH", consent_path);
	TelemetryConsent::clear_runtime_cache();

	// Before a choice, require_user_consent=true disallows both crashes and errors.
	CHECK(!TelemetryConsent::is_category_allowed(TelemetryConsent::CATEGORY_CRASHES, true));
	CHECK(!TelemetryConsent::is_category_allowed(TelemetryConsent::CATEGORY_ERRORS, true));
	CHECK(!TelemetryConsent::is_category_allowed(TelemetryConsent::CATEGORY_PERFORMANCE, true));

	// Seed one native crash report and one script error report.
	const String crash_dump = dir.path_join("2026-12-24T000000_native.dmp");
	const String crash_json = crash_dump.get_basename() + ".json";
	const String crash_log = crash_dump.get_basename() + ".log";
	const String script_marker = dir.path_join("script-session123.script");
	const String script_json = script_marker.get_basename() + ".json";
	CHECK(CrashReporterUtil::write_text_file(crash_dump, "MDMP") == OK);
	CHECK(CrashReporterUtil::write_text_file(crash_json, "{\"id\":\"2026-12-24T000000_native\"}") == OK);
	CHECK(CrashReporterUtil::write_text_file(crash_log, "log tail") == OK);
	CHECK(CrashReporterUtil::write_text_file(script_marker, String()) == OK);
	CHECK(CrashReporterUtil::write_text_file(script_json, "{\"id\":\"script-session123\"}") == OK);

	// Accept crashes, decline errors: script report deleted immediately, native crash preserved.
	Dictionary partial;
	partial["crashes"] = true;
	partial["errors"] = false;
	CHECK(TelemetryConsent::set_choices(partial) == OK);
	cr->apply_telemetry_consent();
	CHECK(cr->is_crashes_allowed());
	CHECK(!cr->is_errors_allowed());
	CHECK(!FileAccess::exists(script_marker));
	CHECK(!FileAccess::exists(script_json));
	CHECK(FileAccess::exists(crash_dump));
	CHECK(FileAccess::exists(crash_json));

	// Decline crashes: native crash dump, sidecar, and log deleted immediately, and write_minidump() writes nothing.
	CHECK(TelemetryConsent::set_category(TelemetryConsent::CATEGORY_CRASHES, TelemetryConsent::STATE_DECLINED) == OK);
	cr->apply_telemetry_consent();
	CHECK(!cr->is_crashes_allowed());
	CHECK(!FileAccess::exists(crash_dump));
	CHECK(!FileAccess::exists(crash_json));
	CHECK(!FileAccess::exists(crash_log));
	CHECK(cr->write_minidump().is_empty());

	// Clean up test environment overrides.
	OS::get_singleton()->unset_environment("BLAZIUM_CRASH_REPORTER_CRASH_DIR");
	Engine::get_singleton()->set_editor_hint(original_hint);
	OS::get_singleton()->unset_environment("BLAZIUM_TELEMETRY_CONSENT_PATH");
	TelemetryConsent::clear_runtime_cache();
#ifdef TOOLS_ENABLED
	cr->set_enabled(true);
#endif
}

void test_crash_reporter_unclean_exits() {
	CHECK(UncleanExit::errors_endpoint("https://api.blazium.online/api/v1/public/crashes") == "https://api.blazium.online/api/v1/public/errors");
	CHECK(UncleanExit::errors_endpoint("https://example.com/my-crashes").is_empty());
	CHECK(UncleanExit::errors_endpoint(String()).is_empty());
	CHECK(!bool(GLOBAL_GET("application/crash_reporter/report_unclean_exits")));

	const String dir = TestUtils::get_temp_path("crash_reporter_runs");
	UncleanExit::forget_all(dir);
	const int64_t now = 1798279200;
	Dictionary build;
	build["os"] = "Linux";
	build["arch"] = "x86_64";
	Dictionary run;
	run["app_id"] = "the-app";
	run["build_id"] = "old-build";
	run["build"] = build;
	const String own = String("0123456789abcdef").repeat(2);
	const String lost = String("fedcba9876543210").repeat(2);
	UncleanExit::Report report;
	bool later = true;
	UncleanExit::Looks looks;
	uint64_t ticks = 5000;
	// Two looks with enough time between them. Only a file that did not change belongs to a run that is gone.
	const auto find_gone = [&](const String &p_app_id, int64_t p_now, UncleanExit::Report &r_report) {
		looks.clear();
		CHECK(!UncleanExit::find_gone(dir, own, p_app_id, p_now, ticks, looks, r_report, later));
		ticks += UncleanExit::LOOK_AGAIN_MSEC;
		return UncleanExit::find_gone(dir, own, p_app_id, p_now, ticks, looks, r_report, later);
	};
	CHECK(!find_gone("the-app", now, report)); // No folder yet.
	CHECK(!later);

	// The run itself, and one that was still renewed a moment ago.
	CHECK(UncleanExit::save_run(dir, own, run, "res://main.tscn", now - 1000) == OK);
	CHECK(UncleanExit::save_run(dir, lost, run, "res://level_2.tscn", now - UncleanExit::GONE_SEC + 1) == OK);
	CHECK(!find_gone("the-app", now, report));
	CHECK(later);

	// Now it is gone. The report has the build of that run and nothing about a player.
	REQUIRE(find_gone("the-app", now + 1, report));
	CHECK(!later);
	CHECK(report.id == lost);
	CHECK(report.build_id == "old-build");
	const Dictionary batch = JSON::parse_string(String::utf8((const char *)report.body.ptr(), report.body.size()));
	CHECK(batch.size() == 4);
	CHECK(String(batch["id"]) == lost);
	CHECK(String(batch["os"]) == "Linux");
	CHECK(String(batch["arch"]) == "x86_64");
	const Array errors = batch["errors"];
	REQUIRE(errors.size() == 1);
	const Dictionary entry = errors[0];
	CHECK(entry.size() == 6);
	CHECK(String(entry["type"]) == "UNCLEAN_EXIT");
	CHECK(String(entry["scene"]) == "res://level_2.tscn");
	CHECK(int64_t(entry["time"]) == now - UncleanExit::GONE_SEC + 1);
	CHECK(int(entry["count"]) == 1);

	// A second copy of the game stood still, for example while it loaded a level. It renews its file before the second look.
	const int64_t slept = now + 3600;
	looks.clear();
	CHECK(!UncleanExit::find_gone(dir, own, "the-app", slept, ticks, looks, report, later));
	CHECK(later);
	CHECK(!UncleanExit::find_gone(dir, own, "the-app", slept + 29, ticks + UncleanExit::LOOK_AGAIN_MSEC - 1, looks, report, later));
	CHECK(later);
	CHECK(UncleanExit::save_run(dir, lost, run, "res://level_2.tscn", slept + 20) == OK);
	CHECK(!UncleanExit::find_gone(dir, own, "the-app", slept + 30, ticks + UncleanExit::LOOK_AGAIN_MSEC, looks, report, later));
	CHECK(later);
	CHECK(looks.is_empty());
	// It stands still once more. The time of the first look does not count for the new file.
	CHECK(!UncleanExit::find_gone(dir, own, "the-app", slept + 100, ticks + 100000, looks, report, later));
	CHECK(later);
	CHECK(UncleanExit::save_run(dir, lost, run, "res://level_2.tscn", now - UncleanExit::GONE_SEC + 1) == OK);

	// It stays until it was stored, with the same ID. After that it is not told again.
	UncleanExit::Report again;
	REQUIRE(find_gone("the-app", now + 60, again));
	CHECK(again.id == report.id);
	CHECK(again.body == report.body);
	UncleanExit::remove_run(dir, lost);
	CHECK(!find_gone("the-app", now + 60, again));

	// What can never be sent is deleted: too old, from the future, another game, no build, damaged.
	CHECK(UncleanExit::save_run(dir, lost, run, String(), now - UncleanExit::MAX_AGE_SEC) == OK);
	CHECK(!find_gone("the-app", now, report));
	CHECK(UncleanExit::save_run(dir, lost, run, String(), now + 10) == OK);
	CHECK(!find_gone("the-app", now, report));
	CHECK(UncleanExit::save_run(dir, lost, run, String(), now - 100) == OK);
	CHECK(!find_gone("another-app", now, report));
	run["build_id"] = String();
	CHECK(UncleanExit::save_run(dir, lost, run, String(), now - 100) == OK);
	CHECK(!find_gone("the-app", now, report));
	CHECK(CrashReporterUtil::write_text_file(UncleanExit::run_path(dir, lost), "{\"seen\": 1") == OK);
	CHECK(!find_gone("the-app", now, report));
	CHECK(!FileAccess::exists(UncleanExit::run_path(dir, lost)));
	CHECK(FileAccess::exists(UncleanExit::run_path(dir, own)));

	// The name of a folder outside the project never gets into the file.
	run["build_id"] = "old-build";
	CHECK(UncleanExit::save_run(dir, lost, run, "/home/jane/level.tscn", now - 100) == OK);
	CHECK(!CrashReporterUtil::read_text_file(UncleanExit::run_path(dir, lost)).contains("jane"));

	// A no deletes everything.
	UncleanExit::forget_all(dir);
	CHECK(!DirAccess::dir_exists_absolute(dir));
}

// Without an answer a project can still allow crash reports. The record of
// Android is stricter: it needs a yes in every case.
void test_crash_reporter_android_record_needs_a_yes() {
	CrashReporter *cr = CrashReporter::get_singleton();
	REQUIRE(cr != nullptr);

#ifdef TOOLS_ENABLED
	const String dir = OS::get_singleton()->get_cache_path().path_join("crash_reporter_exit_record_test");
#else
	CrashTemplateTestSettings test_settings(false);
	const String dir = cr->get_crash_directory();
	REQUIRE(dir.get_file() == test_settings.name);
#endif
	Ref<DirAccess> da = DirAccess::create(DirAccess::ACCESS_FILESYSTEM);
	REQUIRE(da.is_valid());
	da->make_dir_recursive(dir);
	const String consent_path = dir.path_join("telemetry_consent.json");
	if (FileAccess::exists(consent_path)) {
		DirAccess::remove_absolute(consent_path);
	}
	const bool original_hint = Engine::get_singleton()->is_editor_hint();
	Engine::get_singleton()->set_editor_hint(true); // The editor itself does not ask before a crash report.
	OS::get_singleton()->set_environment("BLAZIUM_CRASH_REPORTER_CRASH_DIR", dir);
	OS::get_singleton()->set_environment("BLAZIUM_TELEMETRY_CONSENT_PATH", consent_path);
	TelemetryConsent::clear_runtime_cache();
#ifdef TOOLS_ENABLED
	cr->set_enabled(true);
#endif

	const String freeze = "exit-0123456789abcdef0123456789abcdef";
	const String details = "{\"id\":\"%s\",\"metadata\":{\"kind\":\"%s\"}}";
	CHECK(CrashReporterUtil::write_text_file(dir.path_join(freeze + ".json"), vformat(details, freeze, "hang")) == OK);
	CHECK(CrashReporterUtil::write_text_file(dir.path_join(freeze + ".exit"), String()) == OK);
	CHECK(CrashReporterUtil::write_text_file(dir.path_join("native.json"), vformat(details, "native", "crash")) == OK);
	CHECK(CrashReporterUtil::write_text_file(dir.path_join("native.dmp"), "MDMP") == OK);

	// No answer: other crash reports may go, this one may not. It waits on the device.
	cr->apply_telemetry_consent();
	CHECK(cr->is_crashes_allowed());
	CHECK(!cr->is_exit_record_allowed());
#ifndef IOS_ENABLED
	CHECK(cr->get_freeze_reports().is_empty()); // The game has nothing to ask about.
#endif
	CHECK(FileAccess::exists(dir.path_join(freeze + ".exit")));
#ifndef TOOLS_ENABLED
	REQUIRE(cr->get_endpoint().is_empty()); // Nothing may really be sent. The answer names the first thing in the way.
	CHECK(cr->upload_report(freeze) == ERR_UNAUTHORIZED);
	CHECK(cr->upload_report("native") == ERR_UNCONFIGURED);
#endif

	// A yes that the game passes on.
	CHECK(TelemetryConsent::set_category(TelemetryConsent::CATEGORY_CRASHES, TelemetryConsent::STATE_ACCEPTED) == OK);
	cr->apply_telemetry_consent();
	CHECK(cr->is_exit_record_allowed());
#ifndef IOS_ENABLED
	CHECK(cr->get_freeze_reports().size() == 1);
#endif
#ifndef TOOLS_ENABLED
	CHECK(cr->upload_report(freeze) == ERR_UNCONFIGURED);
#endif

	// The answer is taken back without a no, then the player says no.
	CHECK(TelemetryConsent::set_category(TelemetryConsent::CATEGORY_CRASHES, TelemetryConsent::STATE_UNSET) == OK);
	CHECK(!cr->is_exit_record_allowed());
	CHECK(TelemetryConsent::set_category(TelemetryConsent::CATEGORY_CRASHES, TelemetryConsent::STATE_DECLINED) == OK);
	cr->apply_telemetry_consent();
	CHECK(!cr->is_exit_record_allowed());
	CHECK(!FileAccess::exists(dir.path_join(freeze + ".exit")));
	CHECK(!FileAccess::exists(dir.path_join("native.dmp")));

	OS::get_singleton()->unset_environment("BLAZIUM_CRASH_REPORTER_CRASH_DIR");
	Engine::get_singleton()->set_editor_hint(original_hint);
	OS::get_singleton()->unset_environment("BLAZIUM_TELEMETRY_CONSENT_PATH");
	TelemetryConsent::clear_runtime_cache();
#ifdef TOOLS_ENABLED
	cr->set_enabled(true);
#endif
}

// Android writes a native crash as a protocol buffer. These helpers build one.
static void _proto_varint(Vector<uint8_t> &r_out, uint64_t p_value) {
	while (p_value > 0x7f) {
		r_out.push_back(uint8_t(p_value & 0x7f) | 0x80);
		p_value >>= 7;
	}
	r_out.push_back(uint8_t(p_value));
}

static void _proto_number(Vector<uint8_t> &r_out, int p_field, uint64_t p_value) {
	_proto_varint(r_out, uint64_t(p_field) << 3);
	_proto_varint(r_out, p_value);
}

static void _proto_bytes(Vector<uint8_t> &r_out, int p_field, const Vector<uint8_t> &p_value) {
	_proto_varint(r_out, (uint64_t(p_field) << 3) | 2);
	_proto_varint(r_out, p_value.size());
	r_out.append_array(p_value);
}

static void _proto_text(Vector<uint8_t> &r_out, int p_field, const String &p_value) {
	_proto_bytes(r_out, p_field, p_value.to_utf8_buffer());
}

static Vector<uint8_t> _proto_thread_entry(int p_id, const String &p_name, const String &p_function, int p_frames = 1) {
	Vector<uint8_t> thread;
	_proto_number(thread, 1, p_id);
	_proto_text(thread, 2, p_name);
	Vector<uint8_t> reg;
	_proto_text(reg, 1, "REGISTER");
	_proto_number(reg, 2, 0xabcdef);
	_proto_bytes(thread, 3, reg);
	for (int i = 0; i < p_frames; i++) {
		Vector<uint8_t> frame;
		_proto_number(frame, 1, 0x1234 + i);
		_proto_number(frame, 2, 0x7fff00001234);
		_proto_text(frame, 4, p_function);
		_proto_number(frame, 5, 16);
		_proto_text(frame, 6, "/data/app/~~secretpath==/com.example.game-abc==/base.apk!/lib/arm64-v8a/libgodot_android.so");
		_proto_text(frame, 8, "0011aabb");
		_proto_bytes(thread, 4, frame);
	}
	Vector<uint8_t> memory;
	_proto_text(memory, 4, "MEMORY CONTENT");
	_proto_bytes(thread, 5, memory);
	Vector<uint8_t> entry;
	_proto_number(entry, 1, p_id);
	_proto_bytes(entry, 2, thread);
	return entry;
}

static Vector<uint8_t> _android_tombstone(int p_frames = 1) {
	Vector<uint8_t> record;
	_proto_text(record, 2, "FINGERPRINT");
	_proto_number(record, 5, 100);
	_proto_number(record, 6, 102);
	_proto_text(record, 9, "COMMAND LINE");
	Vector<uint8_t> signal;
	_proto_number(signal, 1, 11);
	_proto_text(signal, 2, "SIGSEGV");
	_proto_text(signal, 4, "SEGV_MAPERR");
	_proto_bytes(record, 10, signal);
	_proto_text(record, 14, "ABORT MESSAGE");
	_proto_bytes(record, 16, _proto_thread_entry(100, "main", "looper"));
	_proto_bytes(record, 16, _proto_thread_entry(102, "GLThread 12", "CrashReporter::induce_crash()", p_frames));
	Vector<uint8_t> fd;
	_proto_text(fd, 2, "OPEN FILE");
	_proto_bytes(record, 19, fd);
	Vector<uint8_t> log;
	_proto_text(log, 1, "SYSTEM LOG");
	_proto_bytes(record, 18, log);
	return record;
}

static const char *_android_freeze = R"(----- pid 100 at 2026-12-26 10:00:00.000 -----
Cmd line: com.example.game
Build fingerprint: 'FINGERPRINT'
Heap: 5% free, 10MB/11MB; 1000 objects

DALVIK THREADS (3):
"Signal Catcher" daemon prio=10 tid=6 Runnable
  | group="system" sCount=0 ucsCount=0 flags=0 obj=0x1 self=0x2
  | stack=0x70-0x71 stackSize=991KB
  native: #00 pc 0000000000539b1c  /apex/com.android.art/lib64/libart.so (art::DumpNativeStack+120)
  (no managed stack frames)

"main" prio=5 tid=1 Blocked
  | sysTid=100 nice=-10 cgrp=top-app sched=0/0 handle=0x3
  at com.example.game.Main.wait(Main.kt:10)
  - waiting to lock <0x0abc> (a java.lang.Object) held by thread 12
  at android.os.Looper.loop(Looper.java:288)

"GLThread 12" prio=5 tid=12 Sleeping
  native: #00 pc 00000000000d1234  /data/app/~~secretpath==/com.example.game-abc==/lib/arm64/libgodot_android.so (OS::delay_usec(unsigned int)+20) (BuildId: 0011aabb)
  at app.blazium.godot.GodotLib.step(Native method)

"player@example.com" prio=5 tid=13 Waiting
  at java.lang.Object.wait(Native method)

----- end 100 -----
)";

void test_crash_reporter_android_exit_kinds() {
	using namespace AndroidExitRecord;
	// The number of the reason, the importance, what it is, and the kind of the report.
	const struct {
		int reason;
		int importance;
		Kind kind;
		const char *report;
	} cases[] = {
		{ 0, 100, KIND_NONE, "" }, // Unknown.
		{ 1, 100, KIND_NONE, "" }, // The game closed itself.
		{ 2, 100, KIND_NONE, "" }, // A signal from outside.
		{ 3, 100, KIND_LOW_MEMORY, "out_of_memory" },
		{ 3, 400, KIND_NONE, "" }, // Closed in the background to make room.
		{ 3, 0, KIND_NONE, "" },
		{ 4, 100, KIND_JAVA_CRASH, "crash" },
		{ 5, 100, KIND_NATIVE_CRASH, "crash" },
		{ 5, 400, KIND_NATIVE_CRASH, "crash" },
		{ 6, 100, KIND_FREEZE, "hang" },
		{ 7, 100, KIND_NONE, "" },
		{ 10, 100, KIND_NONE, "" }, // The player closed it.
		{ 11, 100, KIND_NONE, "" },
		{ 99, 100, KIND_NONE, "" },
	};
	for (const auto &c : cases) {
		CAPTURE(c.reason);
		CHECK(kind_from_reason(c.reason, c.importance) == c.kind);
		CHECK(report_kind(c.kind) == c.report);
	}
}

void test_crash_reporter_android_native_trace() {
	const Vector<uint8_t> record = _android_tombstone();
	String title;
	const String text = AndroidExitRecord::native_trace_to_text(record, 65536, &title);
	CHECK(title == "SIGSEGV in CrashReporter::induce_crash() (libgodot_android.so)");
	CHECK(text.begins_with("Native crash: SIGSEGV (SEGV_MAPERR)\n\nThread \"GLThread 12\" (crashed)\n  #00 pc 0000000000001234  libgodot_android.so (CrashReporter::induce_crash()+16) (BuildId: 0011aabb)\n"));
	CHECK(text.contains("Thread \"main\"\n  #00"));
	for (const char *secret : { "secretpath", "com.example", "REGISTER", "abcdef", "MEMORY", "ABORT", "OPEN FILE", "SYSTEM LOG", "COMMAND", "FINGERPRINT" }) {
		CAPTURE(secret);
		CHECK(!text.contains(secret));
	}

	// A record can end anywhere. It must never be read past its end.
	for (int i = 0; i < record.size(); i++) {
		(void)AndroidExitRecord::native_trace_to_text(record.slice(0, i), 65536);
	}
	CHECK(AndroidExitRecord::native_trace_to_text(Vector<uint8_t>(), 65536).is_empty());
	CHECK(AndroidExitRecord::native_trace_to_text(String("this is no protocol buffer").to_utf8_buffer(), 65536).is_empty());

	// A long trace keeps the thread that crashed.
	const String cut = AndroidExitRecord::native_trace_to_text(_android_tombstone(500), 1000);
	CHECK(cut.utf8().length() <= 1000);
	CHECK(cut.contains("(crashed)\n  #00 pc"));
	CHECK(!cut.contains("\"main\""));
	CHECK(AndroidExitRecord::native_trace_to_text(_android_tombstone(500), 1 << 20).contains("#127"));
	CHECK(!AndroidExitRecord::native_trace_to_text(_android_tombstone(500), 1 << 20).contains("#128"));
}

void test_crash_reporter_android_freeze_trace() {
	String title;
	const String text = AndroidExitRecord::freeze_trace_to_text(_android_freeze, 65536, &title);
	CHECK(title == "Not responding in com.example.game.Main.wait");
	CHECK(text.begins_with("Not responding\n\nThread \"main\" Blocked\n  at com.example.game.Main.wait(Main.kt:10)\n  - waiting to lock"));
	CHECK(text.contains("  #00 pc 00000000000d1234  libgodot_android.so (OS::delay_usec(unsigned int)+20) (BuildId: 0011aabb)\n"));
	CHECK(text.find("\"main\"") < text.find("\"GLThread 12\""));
	CHECK(text.find("\"GLThread 12\"") < text.find("\"Signal Catcher\""));
	for (const char *left_out : { "secretpath", "Cmd line", "FINGERPRINT", "sysTid", "stackSize", "Heap" }) {
		CAPTURE(left_out);
		CHECK(!text.contains(left_out));
	}
	CHECK(AndroidExitRecord::freeze_trace_to_text("", 65536).is_empty());
	CHECK(AndroidExitRecord::freeze_trace_to_text("\"main", 65536).is_empty());
	CHECK(AndroidExitRecord::freeze_trace_to_text(_android_freeze, 200).utf8().length() <= 200);
}

void test_crash_reporter_android_reports() {
	const String dir = TestUtils::get_temp_path("crash_reporter_android");
	Ref<DirAccess> da = DirAccess::create(DirAccess::ACCESS_FILESYSTEM);
	da->make_dir_recursive(dir);

	Dictionary build;
	build["app_id"] = "the-app";
	build["build_id"] = "build-of-the-crash";
	build["os"] = "Android";
	Dictionary context;
	context["scene"] = "Level2";
	Dictionary run;
	run["id"] = String("0123456789abcdef").repeat(2);
	run["report"] = build;
	run["context"] = context;

	AndroidExitRecord::Exit end;
	end.importance = 100;
	end.time_ms = int64_t(1798279200) * 1000;

	// The player closed it, Android made room, or the file about the run is damaged.
	end.reason = 10;
	CHECK(AndroidExitRecord::save_report(dir, run, end, 65536).is_empty());
	end.reason = 3;
	end.importance = 400;
	CHECK(AndroidExitRecord::save_report(dir, run, end, 65536).is_empty());
	end.importance = 100;
	end.reason = 5;
	CHECK(AndroidExitRecord::save_report(dir, Dictionary(), end, 65536).is_empty());
	Dictionary bad = run.duplicate();
	bad["id"] = "../../0123456789abcdef0123456789";
	CHECK(AndroidExitRecord::save_report(dir, bad, end, 65536).is_empty());
	CHECK(CrashReporterUtil::scan_pending_reports(dir, 10, 0).is_empty());

	// A save that fails half way leaves nothing behind: a folder stands where a file has to go.
	end.trace = _android_tombstone();
	da->make_dir_recursive(dir.path_join("exit-0123456789abcdef0123456789abcdef.json"));
	ERR_PRINT_OFF;
	CHECK(AndroidExitRecord::save_report(dir, run, end, 65536).is_empty());
	ERR_PRINT_ON;
	CHECK(!FileAccess::exists(dir.path_join("exit-0123456789abcdef0123456789abcdef.log")));
	CHECK(!FileAccess::exists(dir.path_join("exit-0123456789abcdef0123456789abcdef.exit")));
	da->remove(dir.path_join("exit-0123456789abcdef0123456789abcdef.json"));

	// A native crash keeps the build and the scene of the run that crashed.
	const String id = AndroidExitRecord::save_report(dir, run, end, 65536);
	CHECK(id == "exit-0123456789abcdef0123456789abcdef");
	CHECK(AndroidExitRecord::save_report(dir, run, end, 65536) == id); // Again: still one report.
	TypedArray<Dictionary> pending = CrashReporterUtil::scan_pending_reports(dir, 10, 0);
	REQUIRE(pending.size() == 1);
	Dictionary meta = Dictionary(pending[0])["metadata"];
	Dictionary details = meta["metadata"];
	CHECK(String(details["kind"]) == "crash");
	CHECK(String(details["exit_reason"]) == "native_crash");
	CHECK(String(details["message"]).begins_with("SIGSEGV in ")); // The service groups by it.
	CHECK(String(Dictionary(details["context"])["scene"]) == "Level2");
	CHECK(String(meta["build_id"]) == "build-of-the-crash");
	CHECK(String(meta["crashed_at"]).begins_with("2026-12-26T"));
	CHECK(CrashReporterUtil::read_text_file(dir.path_join(id + ".log")).contains("induce_crash"));
	CHECK(!build.has("id")); // The caller's data stays as it was.
	CHECK(!FileAccess::exists(dir.path_join(id + ".player"))); // The player agreed to no IDs.

	// A freeze, with a name in a thread name that must not stay.
	run["id"] = String("fedcba9876543210").repeat(2);
	end.reason = 6;
	end.trace = String(_android_freeze).to_utf8_buffer();
	Dictionary player;
	player["install_id"] = String("a1").repeat(16);
	player["play_session_id"] = String("b2").repeat(16);
	run["player"] = player;
	const String freeze = AndroidExitRecord::save_report(dir, run, end, 65536);
	const String log = CrashReporterUtil::read_text_file(dir.path_join(freeze + ".log"));
	CHECK(log.contains("Thread \"main\" Blocked"));
	CHECK(!log.contains("player@example.com"));
	// The IDs lie beside the report, never in it.
	const Dictionary ids = CrashReporterUtil::parse_metadata_json(CrashReporterUtil::read_text_file(dir.path_join(freeze + ".player")));
	CHECK(ids.recursive_equal(player, 0));
	CHECK(!CrashReporterUtil::read_text_file(dir.path_join(freeze + ".json")).contains("a1a1"));
	run.erase("player");

	// Android keeps no trace for a Java crash. The report says what it is.
	run["id"] = String("00112233aabbccdd").repeat(2);
	end.reason = 4;
	end.trace.clear();
	const String java = AndroidExitRecord::save_report(dir, run, end, 65536);
	CHECK(!java.is_empty());
	CHECK(!FileAccess::exists(dir.path_join(java + ".log")));

	// Too little memory while the player saw the game is a kind of its own, never a crash.
	run["id"] = String("8899aabbccddeeff").repeat(2);
	end.reason = 3;
	const String memory = AndroidExitRecord::save_report(dir, run, end, 65536);
	const Dictionary memory_report = CrashReporterUtil::parse_metadata_json(CrashReporterUtil::read_text_file(dir.path_join(memory + ".json")));
	const Dictionary memory_details = memory_report["metadata"];
	CHECK(String(memory_details["kind"]) == "out_of_memory");
	CHECK(String(memory_details["exit_reason"]) == "low_memory");
	CHECK(String(memory_details["message"]) == "Out of memory");
	CHECK(String(Dictionary(memory_details["context"])["scene"]) == "Level2");
	CHECK(!FileAccess::exists(dir.path_join(memory + ".log")));

	// The same limit and the same clearing as for the other reports.
	CHECK(CrashReporterUtil::scan_pending_reports(dir, 10, 0).size() == 4);
	CrashReporterUtil::prune_old_reports(dir, 1, 0);
	pending = CrashReporterUtil::scan_pending_reports(dir, 10, 0);
	CHECK(pending.size() == 1);
	CHECK(!CrashReporterUtil::has_unseen_crash(pending)); // No reporter program for these.
	for (int i = 0; i < pending.size(); i++) {
		CrashReporterUtil::discard_report_files(Dictionary(pending[i])["dump_path"]);
	}
	da->change_dir(dir);
	CHECK(da->get_files().is_empty());
}

// Plays the crash service on a local port. Each connection gets the next answer.
struct CrashTestService {
	struct Request {
		String head;
		Vector<uint8_t> body;
	};

	Ref<TCPServer> server;
	Vector<String> answers;
	Vector<Request> requests;
	SafeFlag stop;
	bool hang_up = false;
	Thread thread;

	String url() const { return vformat("http://127.0.0.1:%d", server->get_local_port()); }

	void answer(const String &p_status, const String &p_json, int p_missing_bytes = 0, const String &p_header = String()) {
		answers.push_back(vformat("HTTP/1.1 %s\r\nContent-Type: application/json\r\n%sContent-Length: %d\r\n\r\n%s", p_status, p_header, p_json.utf8().length() + p_missing_bytes, p_json));
	}

	static void run(void *p_self) {
		CrashTestService *self = static_cast<CrashTestService *>(p_self);
		while (!self->stop.is_set()) {
			if (!self->server->is_connection_available()) {
				OS::get_singleton()->delay_usec(1000);
				continue;
			}
			Ref<StreamPeerTCP> peer = self->server->take_connection();
			Vector<uint8_t> data;
			int head_end = -1;
			int length = 0;
			while (!self->stop.is_set() && peer->poll() == OK && peer->get_status() == StreamPeerTCP::STATUS_CONNECTED) {
				const int available = peer->get_available_bytes();
				if (available > 0) {
					Vector<uint8_t> chunk;
					chunk.resize(available);
					int received = 0;
					peer->get_partial_data(chunk.ptrw(), available, received);
					chunk.resize(received);
					data.append_array(chunk);
				}
				if (head_end < 0) {
					const String text = String::utf8((const char *)data.ptr(), data.size());
					head_end = text.find("\r\n\r\n");
					if (head_end >= 0) {
						const int at = text.to_lower().find("content-length:");
						length = at >= 0 ? text.substr(at + 15).get_slice("\r\n", 0).strip_edges().to_int() : 0;
					}
				}
				if (head_end >= 0 && data.size() >= head_end + 4 + length) {
					Request request;
					request.head = String::utf8((const char *)data.ptr(), head_end);
					request.body = data.slice(head_end + 4);
					const int index = self->requests.size();
					self->requests.push_back(request);
					const CharString reply = (index < self->answers.size() ? self->answers[index] : String("HTTP/1.1 500 Unexpected\r\nContent-Length: 0\r\n\r\n")).utf8();
					peer->put_data((const uint8_t *)reply.get_data(), reply.length());
					// Stay connected until the client has read the answer and closed.
					while (!self->hang_up && !self->stop.is_set() && peer->poll() == OK && peer->get_status() == StreamPeerTCP::STATUS_CONNECTED) {
						OS::get_singleton()->delay_usec(1000);
					}
					break;
				}
				OS::get_singleton()->delay_usec(1000);
			}
			peer->disconnect_from_host();
		}
	}

	CrashReporterHTTPResult send(const Vector<uint8_t> &p_dump, const Vector<uint8_t> &p_log, int p_retries = 0) {
		Dictionary meta;
		meta["id"] = "0a1b2c3d-0000-4000-8000-000000000001";
		meta["has_dump"] = !p_dump.is_empty();
		meta["has_log"] = !p_log.is_empty();
		const String endpoint = url() + "/api/v1/public/crashes";
		requests.clear();
		stop.clear();
		thread.start(run, this);
		const CrashReporterHTTPResult result = CrashReporterHTTP::upload_report_two_step(endpoint, "game", "build", "BlaziumCrashReporter/test", JSON::stringify(meta).to_utf8_buffer(), p_dump, p_log, 10, true, p_retries, 1);
		stop.set();
		thread.wait_to_finish();
		answers.clear();
		return result;
	}

	CrashTestService() {
		server.instantiate();
		REQUIRE(server->listen(0, IPAddress("127.0.0.1")) == OK);
	}
};

void test_crash_reporter_two_step_upload() {
	CHECK(CrashReporterHTTP::is_blazium_games_endpoint("https://api.blazium.online/api/v1/public/crashes"));
	CHECK(!CrashReporterHTTP::is_blazium_games_endpoint("https://crashes.example.com/v1/reports"));

	CrashTestService service;
	const Vector<uint8_t> dump = String("MDMP-dump").to_utf8_buffer();
	const Vector<uint8_t> log = String("last lines").to_utf8_buffer();
	const String both = vformat(R"({"ok":true,"uploads":{"dump":{"url":"%s/api/v1/public/crash/d1"},"log":{"url":"%s/api/v1/public/crash/l1"}}})", service.url(), service.url());

	// The report goes first as JSON, then each file on its own.
	service.answer("201 Created", both);
	service.answer("200 OK", "{}");
	service.answer("200 OK", "{}");
	CHECK(service.send(dump, log).error == OK);
	REQUIRE(service.requests.size() == 3);
	CHECK(service.requests[0].head.begins_with("POST /api/v1/public/crashes "));
	CHECK(service.requests[0].head.contains("Content-Type: application/json"));
	CHECK(service.requests[0].head.contains("X-App-Id: game"));
	CHECK(service.requests[0].head.contains("X-Build-Id: build"));
	const Dictionary sent = JSON::parse_string(String::utf8((const char *)service.requests[0].body.ptr(), service.requests[0].body.size()));
	CHECK(String(sent.get("id", String())) == "0a1b2c3d-0000-4000-8000-000000000001");
	CHECK(bool(sent.get("has_dump", false)));
	CHECK(bool(sent.get("has_log", false)));
	CHECK(service.requests[1].head.begins_with("PUT /api/v1/public/crash/d1 "));
	CHECK(service.requests[1].body == dump);
	CHECK(service.requests[2].head.begins_with("PUT /api/v1/public/crash/l1 "));
	CHECK(service.requests[2].body == log);

	// A file that did not arrive leaves the report unsent, so it is kept.
	service.answer("201 Created", both);
	service.answer("503 Service Unavailable", "{}");
	CrashReporterHTTPResult result = service.send(dump, log);
	CHECK(result.error != OK);
	CHECK(result.response_code == 503);

	// The next try is a repeat. Only the missing file has an address.
	service.answer("200 OK", vformat(R"({"ok":true,"repeated":true,"uploads":{"log":{"url":"%s/api/v1/public/crash/l2"}}})", service.url()));
	service.answer("200 OK", "{}");
	CHECK(service.send(dump, log).error == OK);
	REQUIRE(service.requests.size() == 2);
	CHECK(service.requests[1].head.begins_with("PUT /api/v1/public/crash/l2 "));

	// A refused report sends no files.
	for (const char *status : { "403 Forbidden", "415 Unsupported Media Type", "429 Too Many Requests" }) {
		service.answer(status, R"({"success":false})");
		result = service.send(dump, log);
		CHECK(result.error != OK);
		CHECK(result.response_code == String(status).to_int());
		CHECK(service.requests.size() == 1);
	}
}

void test_crash_reporter_two_step_incomplete_answer() {
	const Vector<uint8_t> dump = String("MDMP-dump").to_utf8_buffer();
	const Vector<uint8_t> log = String("last lines").to_utf8_buffer();

	// Success in any of these cases would delete the only copy of the dump.
	{
		CrashTestService service;
		service.hang_up = true;
		service.answer("201 Created", R"({"ok":true,"uploads":{"dump":)", 200);
		CHECK(service.send(dump, log).error != OK);
		CHECK(service.requests.size() == 1);
	}
	CrashTestService service;
	const String log_only = vformat(R"("uploads":{"log":{"url":"%s/api/v1/public/crash/l1"}})", service.url());
	for (const String &json : { String("<html></html>"), String(R"({"ok":true,"origin":"player"})"), String(R"({"ok":true,"origin":"player","uploads":{}})"), "{" + log_only + "}", String(R"({"ok":true,"uploads":{"dump":{"url":""}}})"), String(R"({"ok":true,"repeated":true,"uploads":{},"uploads_refused":"daily_file_limit"})") }) {
		service.answer("201 Created", json);
		CHECK_MESSAGE(service.send(dump, log).error != OK, json);
		CHECK(service.requests.size() == 1);
	}

	// A malformed acknowledgment must not clear the local queue, even on a retry.
	for (const char *json : { R"({"ok":true,"repeated":true})", R"({"ok":true,"repeated":true,"uploads":null})", R"({"ok":false,"repeated":true,"uploads":{}})", R"({"ok":"true","origin":"test","uploads":{}})", R"({"ok":true,"repeated":"false","uploads":{}})", R"({"uploads":{}})" }) {
		service.answer("200 OK", json);
		CHECK_MESSAGE(service.send(dump, log).error == ERR_PARSE_ERROR, json);
		CHECK(service.requests.size() == 1);
		service.answer("200 OK", json);
		CHECK_MESSAGE(service.send(Vector<uint8_t>(), Vector<uint8_t>()).error == ERR_PARSE_ERROR, json);
		CHECK(service.requests.size() == 1);
	}

	// Both files arrived earlier, or a setup test takes none.
	for (const char *json : { R"({"ok":true,"repeated":true,"uploads":{}})", R"({"ok":true,"origin":"test","uploads":{}})" }) {
		service.answer("200 OK", json);
		CHECK_MESSAGE(service.send(dump, log).error == OK, json);
		CHECK(service.requests.size() == 1);
	}

	// A report without files needs no addresses.
	service.answer("201 Created", R"({"ok":true,"uploads":{}})");
	CHECK(service.send(Vector<uint8_t>(), Vector<uint8_t>()).error == OK);
	CHECK(service.requests.size() == 1);
}

void test_crash_reporter_retries_only_what_can_pass() {
	const Vector<uint8_t> dump = String("MDMP-dump").to_utf8_buffer();
	const Vector<uint8_t> none;
	CrashTestService service;
	const String stored = vformat(R"({"ok":true,"uploads":{"dump":{"url":"%s/api/v1/public/crash/d1"}}})", service.url());

	// A refusal stays the same, so one try is enough.
	for (const char *status : { "400 Bad Request", "401 Unauthorized", "403 Forbidden", "415 Unsupported Media Type" }) {
		service.answer(status, "{}");
		CHECK(service.send(dump, none, 2).error != OK);
		CHECK_MESSAGE(service.requests.size() == 1, status);
	}

	// A busy service and a file that failed once are tried again. The report is not posted twice.
	service.answer("503 Service Unavailable", "{}");
	service.answer("201 Created", stored);
	service.answer("502 Bad Gateway", "{}");
	service.answer("200 OK", "{}");
	CHECK(service.send(dump, none, 1).error == OK);
	REQUIRE(service.requests.size() == 4);
	CHECK(service.requests[1].head.begins_with("POST "));
	CHECK(service.requests[2].head.begins_with("PUT "));
	CHECK(service.requests[3].head.begins_with("PUT "));
	CHECK(service.requests[3].body == dump);

	// A short Retry-After is waited for. A long one leaves the report for the next start.
	service.answer("429 Too Many Requests", "{}", 0, "Retry-After: 2\r\n");
	service.answer("201 Created", stored);
	service.answer("200 OK", "{}");
	const uint64_t start = OS::get_singleton()->get_ticks_msec();
	CHECK(service.send(dump, none, 1).error == OK);
	CHECK(OS::get_singleton()->get_ticks_msec() - start >= 1900);
	service.answer("429 Too Many Requests", "{}", 0, "Retry-After: 3600\r\n");
	const CrashReporterHTTPResult limited = service.send(dump, none, 3);
	CHECK(limited.response_code == 429);
	CHECK(limited.retry_after_sec == 3600);
	CHECK(service.requests.size() == 1);

	// The reason of a refusal stays with the report.
	CrashReporterHTTPResult refused;
	refused.response_code = 400;
	CHECK(CrashReporterHTTP::is_report_refused(refused));
	refused.response_code = 401;
	CHECK(!CrashReporterHTTP::is_report_refused(refused));
	const String path = OS::get_singleton()->get_cache_path().path_join("blazium_crash_refused.dmp");
	CHECK(CrashReporterUtil::write_state(path, CrashReporterUtil::STATE_REFUSED, "HTTP 400") == OK);
	String reason;
	CHECK(CrashReporterUtil::read_state(path, &reason) == CrashReporterUtil::STATE_REFUSED);
	CHECK(reason == "HTTP 400");
}

void test_crash_reporter_player_ids() {
	CrashReporter *cr = CrashReporter::get_singleton();
	REQUIRE(cr != nullptr);
#ifdef TOOLS_ENABLED
	const String dir = OS::get_singleton()->get_cache_path().path_join("crash_reporter_time_test");
#else
	CrashTemplateTestSettings test_settings(false);
	const String dir = cr->get_crash_directory();
	REQUIRE(dir.get_file() == test_settings.name);
#endif
	DirAccess::make_dir_recursive_absolute(dir);
	const String consent_path = dir.path_join("telemetry_consent.json");
	const bool original_hint = Engine::get_singleton()->is_editor_hint();
	Engine::get_singleton()->set_editor_hint(true);
	OS::get_singleton()->set_environment("BLAZIUM_CRASH_REPORTER_CRASH_DIR", dir);
	OS::get_singleton()->set_environment("BLAZIUM_TELEMETRY_CONSENT_PATH", consent_path);
	TelemetryConsent::clear_runtime_cache();
	cr->set_enabled(true);
	const String install = "0123456789abcdef0123456789abcdef";
	const String play_session = "fedcba9876543210fedcba9876543210";

#ifdef USE_BREAKPAD
	const struct {
		int64_t time;
		const char *text;
	} times[] = {
		{ 0, "1970-01-01T00:00:00Z" },
		{ 951782399, "2000-02-28T23:59:59Z" },
		{ 951782400, "2000-02-29T00:00:00Z" },
		{ 951868800, "2000-03-01T00:00:00Z" },
		{ 1767225599, "2025-12-31T23:59:59Z" },
		{ 1798258206, "2026-12-26T04:10:06Z" },
		{ 1835395200, "2028-02-29T00:00:00Z" },
		{ 4107542400, "2100-03-01T00:00:00Z" },
	};
	for (const auto &sample : times) {
		char text[21];
		breakpad_utc_text(sample.time, text);
		CHECK(String(text) == sample.text);
	}

	// The report names the time, and the IDs only while the player agrees.
	for (const bool agreed : { true, false }) {
		breakpad_cache_player(agreed ? install.utf8().get_data() : "", agreed ? play_session.utf8().get_data() : "");
		const int64_t before = int64_t(OS::get_singleton()->get_unix_time());
		const String path = cr->write_minidump();
		REQUIRE(!path.is_empty());
		const Dictionary fields = CrashReporterUtil::parse_metadata_json(FileAccess::get_file_as_string(path.get_basename() + ".json"));
		const String crashed = fields.get("crashed_at", String());
		CHECK(crashed.length() == 20);
		CHECK(crashed.ends_with("Z"));
		CHECK(Math::abs(Time::get_singleton()->get_unix_time_from_datetime_string(crashed.trim_suffix("Z")) - before) <= 30);
		CHECK(fields.has("metadata"));
		// Older crash windows send all of the report, so the IDs are not in it.
		CHECK(!fields.has("install_id"));
		CHECK(!fields.has("play_session_id"));
		const String ids_path = CrashReporterUtil::player_path_for_dump(path);
		CHECK(FileAccess::exists(ids_path) == agreed);
		if (agreed) {
			const Dictionary ids = CrashReporterUtil::parse_metadata_json(FileAccess::get_file_as_string(ids_path));
			CHECK(String(ids.get("install_id", String())) == install);
			CHECK(String(ids.get("play_session_id", String())) == play_session);
		}
		CrashReporterUtil::discard_report_files(path);
		CHECK(!FileAccess::exists(ids_path));
	}
	// An ID of another length is never written.
	breakpad_cache_player("short", nullptr);
	const String plain = cr->write_minidump();
	CHECK(!FileAccess::exists(CrashReporterUtil::player_path_for_dump(plain)));
	CrashReporterUtil::discard_report_files(plain);
#endif

	// A "no" that comes later also counts for a report that still waits.
	const String waiting = dir.path_join("2026-12-26T000000_waiting.dmp");
	const String json = waiting.get_basename() + ".json";
	CHECK(CrashReporterUtil::write_text_file(waiting, "MDMP") == OK);
	CHECK(CrashReporterUtil::write_text_file(json, vformat(R"({"id":"w","crashed_at":"2026-12-26T00:00:00Z","metadata":{"kind":"crash","context":{"scene":"Menu","session_id":"%s"}}})", play_session)) == OK);
	const String ids_path = CrashReporterUtil::player_path_for_dump(waiting);
	CHECK(CrashReporterUtil::write_text_file(ids_path, vformat(R"({"install_id":"%s","play_session_id":"%s"})", install, play_session)) == OK);
	cr->clean_player_ids(true);
	const String left = FileAccess::get_file_as_string(json);
	CHECK(!FileAccess::exists(ids_path));
	CHECK(!left.contains(play_session));
	const Dictionary report = CrashReporterUtil::parse_metadata_json(left);
	CHECK(String(report.get("crashed_at", String())) == "2026-12-26T00:00:00Z");
	const Dictionary details = report.get("metadata", Dictionary());
	const Dictionary context = details.get("context", Dictionary());
	CHECK(String(context.get("scene", String())) == "Menu");
	CHECK(CrashReporterUtil::discard_report_files(waiting) == OK);
#ifdef USE_BREAKPAD
	// A dump that could not be written does not return the path of an older one.
#ifdef TOOLS_ENABLED
	OS::get_singleton()->set_environment("BLAZIUM_CRASH_REPORTER_CRASH_DIR", consent_path.path_join("not_a_folder"));
#else
	test_settings.settings->set_setting("application/crash_reporter/crash_dir_name", test_settings.name.path_join("telemetry_consent.json/not_a_folder"));
#endif
	CHECK(cr->get_crash_directory() == consent_path.path_join("not_a_folder"));
	CHECK(CrashReporterUtil::write_text_file(consent_path, "{}") == OK);
	ERR_PRINT_OFF;
	CHECK(cr->write_minidump().is_empty());
	ERR_PRINT_ON;
	DirAccess::remove_absolute(consent_path);
#endif

	OS::get_singleton()->unset_environment("BLAZIUM_CRASH_REPORTER_CRASH_DIR");
	OS::get_singleton()->unset_environment("BLAZIUM_TELEMETRY_CONSENT_PATH");
	Engine::get_singleton()->set_editor_hint(original_hint);
	TelemetryConsent::clear_runtime_cache();
}
