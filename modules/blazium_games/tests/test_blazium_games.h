/**************************************************************************/
/*  test_blazium_games.h                                                  */
/**************************************************************************/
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

#pragma once

#include "core/config/engine.h"
#include "core/config/project_settings.h"
#include "core/config/telemetry_consent.h"
#include "core/crypto/crypto_core.h"
#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "core/io/json.h"
#if __has_include("core/object/callable_mp.h")
#include "core/object/callable_mp.h"
#else
#include "core/object/callable_method_pointer.h"
#endif
#include "core/os/os.h"
#include "scene/main/scene_tree.h"
#include "scene/main/window.h"
#include "tests/signal_watcher.h"
#include "tests/test_macros.h"

#include "modules/blazium_games/blazium_games.h"
#include "modules/blazium_games/blazium_games_analytics.h"
#include "modules/blazium_games/blazium_games_connect.h"
#include "modules/blazium_games/blazium_games_loader.h"
#include "modules/blazium_games/blazium_games_saved_bugs.h"
#include "modules/blazium_games/blazium_games_web.h"

#include <thirdparty/blazium_games_sdk/include/blazium/blazium_api_common.h>

namespace TestBlaziumGames {

static String find_flat_header() {
	String dir = OS::get_singleton()->get_executable_path().get_base_dir();
	for (int i = 0; i < 6; i++) {
		const String path = dir.path_join("thirdparty/blazium_games_sdk/include/blazium/blazium_api_flat.h");
		if (FileAccess::exists(path)) {
			return path;
		}
		dir = dir.get_base_dir();
	}
	return String();
}

TEST_CASE("[BlaziumGames] loader binds every flat export") {
	BlaziumGames *games = BlaziumGames::get_singleton();
	REQUIRE(games != nullptr);
	const PackedStringArray bound = games->symbol_names();
	CHECK(bound.size() == BlaziumGamesLoader::symbol_count());
	CHECK(bound.has("BlaziumAPI_InitFlat"));
	CHECK(bound.has("BlaziumAPI_RequestToken"));
	CHECK(bound.has("BlaziumAPI_TrackEvent"));
	CHECK(bound.has("BlaziumAPI_LevelComplete"));
	CHECK(bound.has("BlaziumAPI_SetConsent"));
	CHECK(bound.has("BlaziumAPI_FlushEvents"));
	CHECK(bound.has("BlaziumAPI_ResetInstallId"));
	CHECK(bound.has("blazium_ownership_verify"));
	CHECK(bound.has("blazium_ownership_sign"));

	const String header = find_flat_header();
	if (!header.is_empty()) {
		const String text = FileAccess::get_file_as_string(header);
		int cursor = 0;
		while (true) {
			const int at = text.find("S_API", cursor);
			if (at < 0) {
				break;
			}
			const int paren = text.find("(", at);
			REQUIRE(paren > at);
			String decl = text.substr(at, paren - at).strip_edges();
			const int space = decl.rfind(" ");
			const String name = space >= 0 ? decl.substr(space + 1).strip_edges() : decl;
			CHECK_MESSAGE(bound.has(name), name);
			cursor = paren + 1;
		}
	}

	if (!games->is_library_loaded()) {
		CHECK(games->init() == "FailedGeneric");
		const Dictionary probe = games->probe_symbols();
		CHECK(String(probe["BlaziumAPI_InitFlat"]) == "library not loaded");
		CHECK(String(probe["BlaziumAPI_RequestToken"]) == "library not loaded");
		CHECK(games->request_token("sapi")["ok"] == Variant(false));
	}
}

TEST_CASE("[BlaziumGames] a bug report is a form with its picture") {
	const String path = OS::get_singleton()->get_cache_path().path_join("blazium_games_bug_test.png");
	const PackedByteArray png = String("89504e470d0a1a0a00ff").hex_decode();
	{
		Ref<FileAccess> file = FileAccess::open(path, FileAccess::WRITE);
		REQUIRE(file.is_valid());
		file->store_buffer(png.ptr(), png.size());
	}
	String type;
	String reason;
	const PackedByteArray picture = BlaziumGames::read_screenshot(path, 1024, type, reason);
	CHECK(type == "png");
	CHECK(reason.is_empty());
	CHECK(picture == png);

	Dictionary fields;
	fields["message"] = String::utf8("Door stuck \xc3\xa9");
	fields["arch"] = "";
	const PackedByteArray body = BlaziumGames::bug_form("edge", fields, picture, type);
	PackedByteArray want = String::utf8("--edge\r\nContent-Disposition: form-data; name=\"message\"\r\n\r\nDoor stuck \xc3\xa9\r\n--edge\r\nContent-Disposition: form-data; name=\"screenshot\"; filename=\"screenshot.png\"\r\nContent-Type: image/png\r\n\r\n").to_utf8_buffer();
	want.append_array(png);
	want.append_array(String("\r\n--edge--\r\n").to_utf8_buffer());
	CHECK(body == want);

	BlaziumGames::read_screenshot(path, 4, type, reason);
	CHECK(type.is_empty());
	CHECK_FALSE(reason.is_empty());
	{
		Ref<FileAccess> file = FileAccess::open(path, FileAccess::WRITE);
		REQUIRE(file.is_valid());
		file->store_string("not a picture");
	}
	BlaziumGames::read_screenshot(path, 1024, type, reason);
	CHECK(type.is_empty());
	CHECK_FALSE(reason.is_empty());
	DirAccess::remove_absolute(path);
	BlaziumGames::read_screenshot(path, 1024, type, reason);
	CHECK(type.is_empty());
	CHECK_FALSE(reason.is_empty());
}

TEST_CASE("[BlaziumGames] a token without the library has the form of the library") {
	Dictionary answer = JSON::parse_string("{\"success\":true,\"data\":{\"ok\":true,\"token\":\"placeholder\",\"audience\":\"server\",\"expires_in\":899}}");
	answer["ok"] = true;
	Dictionary out = blazium_connect_token_answer(answer);
	CHECK(bool(out["ok"]));
	CHECK(String(out["token"]) == "placeholder");
	CHECK(String(out["audience"]) == "server");
	CHECK(int(out["expires_in"]) == 899);

	// blazium_connect_api() adds ok, code and status to a refusal of the service.
	Dictionary refused = JSON::parse_string("{\"success\":false,\"error\":{\"code\":4097,\"message\":\"Lobbies are off for this game\"}}");
	refused["ok"] = false;
	refused["code"] = "request_failed";
	refused["status"] = 409;
	out = blazium_connect_token_answer(refused);
	CHECK_FALSE(bool(out["ok"]));
	CHECK(String(out["code"]) == "4097");
	CHECK(String(out["error"]) == "Lobbies are off for this game");

	Dictionary signed_out;
	signed_out["ok"] = false;
	signed_out["code"] = "not_logged_on";
	signed_out["error"] = "sign in before this call";
	out = blazium_connect_token_answer(signed_out);
	CHECK(String(out["code"]) == "not_logged_on");
	CHECK(String(out["error"]) == "sign in before this call");
}

TEST_CASE("[BlaziumGames] redaction hides tokens") {
	const String raw = "token=supersecret ticket=abc Authorization: Bearer eyJhbGciOi.secret.sig";
	const String hidden = BlaziumGames::redact(raw);
	CHECK_FALSE(hidden.contains("supersecret"));
	CHECK_FALSE(hidden.contains("Bearer eyJ"));
	const String logged = JSON::stringify(Dictionary());
	CHECK_FALSE(logged.contains("token"));
}

// What reached the stand-in library or play page, in order.
struct SentCall {
	String name;
	Array args;
};
static LocalVector<SentCall> sent_calls;

static void sent(const String &p_name, const Array &p_args) {
	SentCall call;
	call.name = p_name;
	call.args = p_args;
	sent_calls.push_back(call);
}

static Array sent_args(const Variant &p_a, const Variant &p_b = Variant(), const Variant &p_c = Variant(), const Variant &p_d = Variant()) {
	Array out;
	out.push_back(p_a);
	out.push_back(p_b);
	out.push_back(p_c);
	out.push_back(p_d);
	return out;
}

static String sent_names() {
	String out;
	for (const SentCall &call : sent_calls) {
		out += (out.is_empty() ? "" : " ") + call.name;
	}
	return out;
}

static Dictionary sent_json(uint32_t p_index) {
	if (p_index >= sent_calls.size()) {
		return Dictionary();
	}
	const Variant parsed = JSON::parse_string(sent_calls[p_index].args[0]);
	return parsed.get_type() == Variant::DICTIONARY ? Dictionary(parsed) : Dictionary();
}

static const char *const FAKE_OK = "{\"ok\":true}";
static bool fake_consent_fails = false;

static EBlaziumAPIInitResult S_CALLTYPE fake_init(BlaziumErrMsg *) {
	sent("Init", Array());
	return EBlaziumAPIInitResult(0);
}

static void S_CALLTYPE fake_shutdown() {
	sent("Shutdown", Array());
}

static const char *S_CALLTYPE fake_set_consent(const char *p_choices) {
	sent("SetConsent", sent_args(String::utf8(p_choices)));
	return fake_consent_fails ? "{\"ok\":false}" : FAKE_OK;
}

static const char *S_CALLTYPE fake_record_event(const char *p_name) {
	sent("RecordEvent", sent_args(String::utf8(p_name)));
	return FAKE_OK;
}

static const char *S_CALLTYPE fake_track_event(const char *p_name, const char *p_fields) {
	sent("TrackEvent", sent_args(String::utf8(p_name), String::utf8(p_fields)));
	return FAKE_OK;
}

static const char *S_CALLTYPE fake_purchase(const char *p_currency, int64_t p_cents, const char *p_item, const char *p_fields) {
	sent("Purchase", sent_args(String::utf8(p_currency), p_cents, String::utf8(p_item), String::utf8(p_fields)));
	return FAKE_OK;
}

static const char *S_CALLTYPE fake_error_event(const char *p_severity, const char *p_message, const char *p_fields) {
	sent("ErrorEvent", sent_args(String::utf8(p_severity), String::utf8(p_message), String::utf8(p_fields)));
	return FAKE_OK;
}

static const char *fake_bug_reply = FAKE_OK;
static const char *fake_save_reply = FAKE_OK;

static const char *S_CALLTYPE fake_set_user_dir(const char *p_path) {
	sent("SetUserDir", sent_args(String::utf8(p_path)));
	return FAKE_OK;
}

static const char *S_CALLTYPE fake_report_bug(const char *p_message, const char *, const char *, const char *, const char *, const char *p_build, const char *p_picture) {
	sent("ReportInGameBug", sent_args(String::utf8(p_message), String::utf8(p_build), String::utf8(p_picture)));
	return fake_bug_reply;
}

static const char *S_CALLTYPE fake_save_bug(const char *p_message, const char *, const char *, const char *, const char *, const char *p_build, const char *p_picture) {
	sent("SaveBugReport", sent_args(String::utf8(p_message), String::utf8(p_build), String::utf8(p_picture)));
	return fake_save_reply;
}

static const char *S_CALLTYPE fake_saved_bugs() {
	return "{\"ok\":true,\"waiting\":2}";
}

static const char *S_CALLTYPE fake_hold_bugs(int32_t p_hold) {
	sent("HoldSavedBugReports", sent_args(p_hold));
	return FAKE_OK;
}

static void S_CALLTYPE fake_run_callbacks() {
	sent("RunCallbacks", Array());
}

static const char *fake_clear_reply = FAKE_OK;

static const char *S_CALLTYPE fake_clear_bugs() {
	sent("ClearSavedBugReports", Array());
	return fake_clear_reply;
}

static int fake_page(const String &p_method, const String &p_params) {
	sent(p_method, sent_args(p_params));
	return int(sent_calls.size());
}

// A consent file and project settings of its own, and no library or page left behind.
struct AnalyticsScope {
	BlaziumGames *games = BlaziumGames::get_singleton();
	String dir;
	String old_path;
	String old_queue;
	Variant old_usage;
	Variant old_crash;

	static void set_env(const String &p_name, const String &p_value) {
		if (p_value.is_empty()) {
			OS::get_singleton()->unset_environment(p_name);
		} else {
			OS::get_singleton()->set_environment(p_name, p_value);
		}
	}

	static void require_consent(bool p_required) {
		ProjectSettings::get_singleton()->set_setting("application/analytics/require_user_consent", p_required);
		ProjectSettings::get_singleton()->set_setting("application/crash_reporter/require_user_consent", p_required);
	}

	void library(bool p_new) {
		HashMap<String, void *> symbols;
		symbols["BlaziumAPI_InitFlat"] = (void *)&fake_init;
		symbols["BlaziumAPI_Shutdown"] = (void *)&fake_shutdown;
		symbols["BlaziumAPI_RecordEvent"] = (void *)&fake_record_event;
		if (p_new) {
			symbols["BlaziumAPI_SetConsent"] = (void *)&fake_set_consent;
			symbols["BlaziumAPI_TrackEvent"] = (void *)&fake_track_event;
			symbols["BlaziumAPI_Purchase"] = (void *)&fake_purchase;
			symbols["BlaziumAPI_ErrorEvent"] = (void *)&fake_error_event;
		}
		games->load_fake_library(symbols);
	}

	AnalyticsScope() {
		dir = OS::get_singleton()->get_cache_path().path_join("blazium_games_analytics_test_" + itos(OS::get_singleton()->get_process_id()));
		DirAccess::make_dir_recursive_absolute(dir);
		old_path = OS::get_singleton()->get_environment("BLAZIUM_TELEMETRY_CONSENT_PATH");
		old_queue = OS::get_singleton()->get_environment("BLAZIUM_ANALYTICS_QUEUE_DIR");
		set_env("BLAZIUM_TELEMETRY_CONSENT_PATH", dir.path_join("consent.json"));
		set_env("BLAZIUM_ANALYTICS_QUEUE_DIR", dir);
		BlaziumGamesSavedBugs::set_test_folder(dir.path_join("bugs"));
		TelemetryConsent::clear_runtime_cache();
		old_usage = ProjectSettings::get_singleton()->get_setting("application/analytics/require_user_consent", true);
		old_crash = ProjectSettings::get_singleton()->get_setting("application/crash_reporter/require_user_consent", true);
		require_consent(true);
		fake_consent_fails = false;
		sent_calls.clear();
	}

	~AnalyticsScope() {
		BlaziumGamesWeb::set_fake_host(nullptr, String());
		games->shutdown();
		BlaziumGamesSavedBugs::set_test_folder(String());
		ProjectSettings::get_singleton()->set_setting("application/analytics/require_user_consent", old_usage);
		ProjectSettings::get_singleton()->set_setting("application/crash_reporter/require_user_consent", old_crash);
		Ref<DirAccess> files = DirAccess::open(dir);
		if (files.is_valid()) {
			files->erase_contents_recursive();
		}
		DirAccess::remove_absolute(dir);
		set_env("BLAZIUM_TELEMETRY_CONSENT_PATH", old_path);
		set_env("BLAZIUM_ANALYTICS_QUEUE_DIR", old_queue);
		TelemetryConsent::clear_runtime_cache();
		sent_calls.clear();
	}
};

static bool only_consent_required(const Dictionary &p_result) {
	return bool(p_result.get("ok", false)) && !bool(p_result.get("queued", true)) && String(p_result.get("reason", String())) == "consent_required";
}

TEST_CASE("[BlaziumGames] consent text accepts only true") {
	Dictionary choices;
	String error;
	CHECK(BlaziumGamesAnalytics::parse_consent("{\"usage\":true,\"errors\":false}", choices, error));
	CHECK(choices.size() == 2);
	CHECK(bool(choices["usage"]));
	CHECK_FALSE(bool(choices["errors"]));

	for (const char *value : { "\"true\"", "\"accepted\"", "1", "null", "{}", "\"maybe\"" }) {
		CHECK(BlaziumGamesAnalytics::parse_consent(String("{\"usage\":") + value + "}", choices, error));
		CHECK_MESSAGE(!bool(choices["usage"]), value);
	}
	for (const char *text : { "", "true", "accepted", "[]", "{}", "{\"usage\":true", "{\"analytics\":true}", "{\"usage\":true,\"crash\":true}" }) {
		CHECK_FALSE_MESSAGE(BlaziumGamesAnalytics::parse_consent(text, choices, error), text);
		CHECK_FALSE(error.is_empty());
		CHECK(choices.size() == 4);
		CHECK_FALSE(bool(choices["usage"]));
	}
}

TEST_CASE("[BlaziumGames] web SDK versions with analytics") {
	CHECK(BlaziumGamesAnalytics::web_version_has_analytics("1.2.0"));
	CHECK(BlaziumGamesAnalytics::web_version_has_analytics("1.4.0"));
	CHECK(BlaziumGamesAnalytics::web_version_has_analytics("2.0.0"));
	CHECK_FALSE(BlaziumGamesAnalytics::web_version_has_analytics("1.1.9"));
	CHECK_FALSE(BlaziumGamesAnalytics::web_version_has_analytics("0.9.0"));
	CHECK_FALSE(BlaziumGamesAnalytics::web_version_has_analytics(""));
	CHECK_FALSE(BlaziumGamesAnalytics::web_version_has_analytics("new"));
}

TEST_CASE("[BlaziumGames] the library sends nothing before the player chooses") {
	AnalyticsScope scope;
	scope.library(true);
	REQUIRE(scope.games->init() == "OK");
	CHECK(sent_names() == "Init SetConsent");
	CHECK(sent_json(1).size() == 4);
	CHECK_FALSE(bool(sent_json(1)["usage"]));
	CHECK_FALSE(bool(sent_json(1)["errors"]));

	CHECK(only_consent_required(scope.games->record_event("door")));
	CHECK(only_consent_required(scope.games->track_event("door", "{}")));
	CHECK(only_consent_required(scope.games->purchase("USD", 499, "sword")));
	CHECK(only_consent_required(scope.games->error_event("error", "broken")));
	CHECK(only_consent_required(scope.games->start_session()));
	CHECK(only_consent_required(scope.games->record_standard_events("build", "")));
	CHECK(sent_names() == "Init SetConsent");

	// The player's choice reaches the library before the event does.
	const Dictionary saved = scope.games->set_consent("{\"usage\":true}");
	CHECK(bool(saved["ok"]));
	CHECK(bool(Dictionary(saved["consent"])["usage"]));
	CHECK_FALSE(bool(Dictionary(saved["consent"])["errors"]));
	CHECK(bool(scope.games->track_event("door", "{\"open\":true}")["ok"]));
	CHECK(only_consent_required(scope.games->error_event("error", "broken")));
	CHECK(sent_names() == "Init SetConsent SetConsent TrackEvent");
	CHECK(bool(sent_json(2)["usage"]));
	CHECK_FALSE(bool(sent_json(2)["errors"]));

	// A refusal in the engine's own dialog is saved here, and also stops the library's last sending.
	Dictionary refusal;
	refusal["usage"] = false;
	REQUIRE(TelemetryConsent::set_choices(refusal) == OK);
	sent_calls.clear();
	scope.games->shutdown();
	CHECK(sent_names() == "SetConsent Shutdown");
	CHECK_FALSE(bool(sent_json(0)["usage"]));
}

TEST_CASE("[BlaziumGames] a refusal elsewhere stops the next event") {
	AnalyticsScope scope;
	scope.library(true);
	REQUIRE(scope.games->init() == "OK");
	scope.games->set_consent("{\"usage\":true,\"errors\":true}");
	CHECK(bool(scope.games->error_event("error", "broken")["ok"]));
	Dictionary refusal;
	refusal["errors"] = "declined";
	REQUIRE(TelemetryConsent::set_choices(refusal) == OK);
	sent_calls.clear();
	CHECK(only_consent_required(scope.games->error_event("error", "broken")));
	CHECK(sent_names() == "SetConsent");
	CHECK(bool(sent_json(0)["usage"]));
	CHECK_FALSE(bool(sent_json(0)["errors"]));

	TelemetryConsent::set_restricted_session(true);
	CHECK(only_consent_required(scope.games->track_event("door")));
	TelemetryConsent::set_restricted_session(false);
	CHECK_FALSE(only_consent_required(scope.games->track_event("door")));

	// A text that cannot be read declines everything.
	const Dictionary broken = scope.games->set_consent("{\"usage\":true,\"tracking\":true}");
	CHECK_FALSE(bool(broken["ok"]));
	CHECK(String(broken["code"]) == "bad_request");
	CHECK(TelemetryConsent::get_category_string("usage") == "declined");
	CHECK(only_consent_required(scope.games->track_event("door")));
}

TEST_CASE("[BlaziumGames] events wait when the library does not take the choice") {
	AnalyticsScope scope;
	scope.library(true);
	fake_consent_fails = true;
	REQUIRE(scope.games->init() == "OK");
	CHECK(String(scope.games->set_consent("{\"usage\":true}")["code"]) == "consent_not_applied");
	CHECK(String(scope.games->track_event("door")["code"]) == "consent_not_applied");
	CHECK_FALSE(sent_names().contains("TrackEvent"));
	fake_consent_fails = false;
	CHECK(bool(scope.games->track_event("door")["ok"]));
	CHECK(sent_names().ends_with("SetConsent TrackEvent"));
}

TEST_CASE("[BlaziumGames] library events keep their arguments") {
	AnalyticsScope scope;
	scope.require_consent(false);
	scope.library(true);
	REQUIRE(scope.games->init() == "OK");
	CHECK(sent_names() == "Init");
	CHECK(bool(scope.games->record_event("door")["ok"]));
	CHECK(bool(scope.games->record_event("door", "{\"open\":true}")["ok"]));
	CHECK(bool(scope.games->purchase("USD", 5000000000, "sword", "{\"store\":\"steam\"}")["ok"]));
	REQUIRE(sent_names() == "Init SetConsent RecordEvent TrackEvent Purchase");
	CHECK(sent_calls[2].args == sent_args("door"));
	CHECK(sent_calls[3].args == sent_args("door", "{\"open\":true}"));
	CHECK(sent_calls[4].args == sent_args("USD", int64_t(5000000000), "sword", "{\"store\":\"steam\"}"));

	// Without a rule to ask first, a refusal still counts.
	scope.games->set_consent("{\"usage\":false}");
	CHECK(only_consent_required(scope.games->record_event("door")));
}

TEST_CASE("[BlaziumGames] an older library refuses only the new calls") {
	AnalyticsScope scope;
	scope.library(false);
	REQUIRE(scope.games->init() == "OK");
	CHECK(only_consent_required(scope.games->record_event("door")));
	CHECK(bool(scope.games->set_consent("{\"usage\":true,\"errors\":true}")["ok"]));
	CHECK(bool(scope.games->record_event("door")["ok"]));
	CHECK(sent_names() == "Init RecordEvent");
	CHECK(String(scope.games->record_event("door", "{\"open\":true}")["code"]) == "library_too_old");
	CHECK(String(scope.games->track_event("door")["code"]) == "library_too_old");
	CHECK(String(scope.games->purchase("USD", 499, "sword")["code"]) == "library_too_old");
	CHECK(String(scope.games->currency_earned("gold", 5)["code"]) == "library_too_old");
	CHECK(String(scope.games->error_event("error", "broken")["code"]) == "library_too_old");
	CHECK(String(scope.games->start_session()["code"]) == "library_too_old");
	CHECK(String(scope.games->record_standard_events("build", "")["code"]) == "library_too_old");
	CHECK(sent_names() == "Init RecordEvent");
}

TEST_CASE("[BlaziumGames] the play page gets events through its analytics calls") {
	AnalyticsScope scope;
	BlaziumGamesWeb::set_fake_host(&fake_page, "1.4.0");

	CHECK(only_consent_required(scope.games->record_event("door")));
	REQUIRE(sent_names() == "analytics.setConsent");
	CHECK_FALSE(bool(sent_json(0)["analytics"]));
	CHECK(bool(sent_json(0)["required"]));

	scope.games->set_consent("{\"usage\":true}");
	REQUIRE(sent_names() == "analytics.setConsent analytics.setConsent");
	CHECK(bool(sent_json(1)["analytics"]));
	CHECK_FALSE(sent_json(1).has("usage"));
	CHECK(only_consent_required(scope.games->error_event("error", "broken")));
	scope.games->set_consent("{\"errors\":true}");
	sent_calls.clear();

	const Dictionary answer = scope.games->record_event("door", "{\"open\":true}");
	CHECK(bool(answer["ok"]));
	CHECK(bool(answer["pending"]));
	scope.games->purchase("USD", 499, "sword", "{\"store\":\"steam\",\"amount\":1}");
	scope.games->level_start("one", "{\"world\":\"ice\"}");
	scope.games->currency_spent("gold", 2.5, "");
	scope.games->ad_event("show", "banner");
	scope.games->error_event("error", "broken");
	scope.games->screen("menu", "{\"tab\":1}");
	scope.games->item_used("potion");
	scope.games->set_global_fields("{\"mode\":\"hard\"}");
	scope.games->set_global_fields("{}");
	scope.games->set_player_group("experiment", "b");
	scope.games->set_player_group("guild", "red");
	scope.games->flush_events();
	REQUIRE(sent_names() == "analytics.track analytics.purchase analytics.levelStart analytics.currencySpent analytics.adEvent analytics.errorEvent analytics.screen analytics.itemUsed analytics.setGlobalFields analytics.setGlobalFields analytics.setPlayerGroup analytics.setGlobalFields analytics.flush");

	CHECK(String(sent_json(0)["name"]) == "door");
	CHECK(bool(Dictionary(sent_json(0)["fields"])["open"]));
	CHECK(int(sent_json(1)["amount"]) == 499);
	CHECK_FALSE(sent_json(1).has("amount_cents"));
	CHECK(String(sent_json(1)["currency"]) == "USD");
	CHECK(String(sent_json(1)["item_id"]) == "sword");
	CHECK(String(sent_json(1)["store"]) == "steam");
	CHECK(String(sent_json(2)["level"]) == "one");
	CHECK(String(sent_json(2)["world"]) == "ice");
	CHECK(double(sent_json(3)["amount"]) == 2.5);
	CHECK(String(sent_json(4)["ad_type"]) == "banner");
	CHECK(String(sent_json(5)["severity"]) == "error");
	CHECK(String(sent_json(6)["screen"]) == "menu");
	CHECK(int(Dictionary(sent_json(6)["fields"])["tab"]) == 1);
	CHECK(String(sent_json(7)["item_id"]) == "potion");
	CHECK(String(Dictionary(sent_json(8)["fields"])["mode"]) == "hard");
	CHECK(bool(sent_json(9)["clear"]));
	CHECK(String(sent_json(10)["group"]) == "b");
	CHECK(String(Dictionary(sent_json(11)["fields"])["guild"]) == "red");

	sent_calls.clear();
	CHECK(String(scope.games->track_event("door", "[1]")["code"]) == "bad_request");
	CHECK(String(scope.games->record_standard_events("build", "")["code"]) == "not_supported");
	CHECK(sent_calls.is_empty());

	// Deleting the data makes the page forget the choice, so it is told again before the next event.
	scope.games->delete_my_data();
	scope.games->track_event("door");
	CHECK(sent_names() == "analytics.deleteMyData analytics.setConsent analytics.track");
}

static Dictionary page_answer(const Dictionary &p_data) {
	Dictionary reply;
	reply["ok"] = true;
	reply["data"] = p_data;
	return reply;
}

// What the signal watcher keeps of one emitted signal.
static Array one_signal(const Variant &p_a, const Variant &p_b = Variant()) {
	Array args;
	args.push_back(p_a);
	if (p_b.get_type() != Variant::NIL) {
		args.push_back(p_b);
	}
	Array out;
	out.push_back(args);
	return out;
}

TEST_CASE("[BlaziumGames] questions to the play page get its answer") {
	AnalyticsScope scope;
	BlaziumGamesWeb::set_fake_host(&fake_page, "1.4.0");

	CHECK(bool(scope.games->login_state()["pending"]));
	CHECK(bool(scope.games->login_state()["pending"]));
	scope.games->poll();
	CHECK(bool(scope.games->login_state()["pending"]));
	REQUIRE(sent_names() == "auth.getState"); // Asked once while the answer is on its way.

	Dictionary player;
	player["signed_in"] = true;
	player["user_id"] = "u1";
	player["display_name"] = "Ada";
	SIGNAL_WATCH(scope.games, "web_call_finished");
	SIGNAL_WATCH(scope.games, "user_changed");
	BlaziumGamesWeb::fake_reply(1, page_answer(player));
	scope.games->poll();
	SIGNAL_CHECK("web_call_finished", one_signal("auth.getState", page_answer(player)));
	SIGNAL_CHECK("user_changed", one_signal(true));
	SIGNAL_UNWATCH(scope.games, "web_call_finished");
	SIGNAL_UNWATCH(scope.games, "user_changed");

	const Dictionary answer = scope.games->login_state();
	CHECK_FALSE(answer.has("pending"));
	CHECK(bool(Dictionary(answer["data"])["signed_in"]));
	CHECK(scope.games->logged_on());
	CHECK(scope.games->user_uid() == "u1");
	CHECK(scope.games->display_name() == "Ada");

	// The answer is handed out once, so the next call asks again.
	const uint32_t asked = sent_calls.size();
	CHECK(bool(scope.games->login_state()["pending"]));
	CHECK(sent_calls.size() == asked + 1);

	// Lobbies are kept apart.
	scope.games->lobby_status("a");
	scope.games->lobby_status("b");
	Dictionary lobby;
	lobby["name"] = "b";
	BlaziumGamesWeb::fake_reply(sent_calls.size(), page_answer(lobby));
	scope.games->poll();
	CHECK(bool(scope.games->lobby_status("a")["pending"]));
	CHECK(String(Dictionary(scope.games->lobby_status("b")["data"])["name"]) == "b");
}

TEST_CASE("[BlaziumGames] an old browser page refuses lobby entry") {
	AnalyticsScope scope;
	BlaziumGamesWeb::set_fake_host(&fake_page, "1.4.0");

	const Dictionary created = scope.games->create_lobby("");
	CHECK_FALSE(bool(created["ok"]));
	CHECK(String(created["code"]) == "NOT_SUPPORTED");
	CHECK(String(Dictionary(created["error"])["message"]) == "Browser lobbies require web SDK 1.7 or newer");
	const Dictionary joined = scope.games->join_lobby("a");
	CHECK_FALSE(bool(joined["ok"]));
	CHECK(String(joined["code"]) == "NOT_SUPPORTED");
	CHECK(String(Dictionary(joined["error"])["message"]) == "Browser lobbies require web SDK 1.7 or newer");
	CHECK(sent_names().is_empty()); // Nothing reaches the page.

	// Other refusals keep their code as the message.
	CHECK(String(Dictionary(BlaziumGamesWeb::refused("NO_HOST")["error"])["message"]) == "NO_HOST");
}

TEST_CASE("[BlaziumGames] browser lobby entry waits for the server and relays page events") {
	AnalyticsScope scope;
	BlaziumGamesWeb::set_fake_host(&fake_page, "1.7.1");
	SIGNAL_WATCH(scope.games, "web_call_finished");
	CHECK(bool(scope.games->create_lobby("relay")["pending"]));
	REQUIRE(sent_names() == "lobby.create");
	CHECK(sent_json(0).is_empty());
	scope.games->poll();
	Dictionary lobby;
	lobby["lobby_id"] = "room";
	BlaziumGamesWeb::fake_reply(1, page_answer(lobby));
	scope.games->poll();
	SIGNAL_CHECK("web_call_finished", one_signal("lobby.create", page_answer(lobby)));
	SIGNAL_UNWATCH(scope.games, "web_call_finished");

	SIGNAL_WATCH(scope.games, "web_lobby_event");
	BlaziumGamesWeb::fake_lobby_event("lobby.message", lobby);
	scope.games->poll();
	scope.games->poll();
	SIGNAL_CHECK("web_lobby_event", one_signal("lobby.message", lobby));
	SIGNAL_UNWATCH(scope.games, "web_lobby_event");
	SIGNAL_WATCH(scope.games, "web_lobby_event");
	BlaziumGamesWeb::fake_lobby_event("lobby.closed", Dictionary());
	scope.games->poll();
	SIGNAL_CHECK("web_lobby_event", one_signal("lobby.closed", Dictionary()));
	SIGNAL_UNWATCH(scope.games, "web_lobby_event");

	const String room = "a\"b";
	SIGNAL_WATCH(scope.games, "web_call_finished");
	CHECK(bool(scope.games->join_lobby(room)["pending"]));
	REQUIRE(sent_names() == "lobby.create lobby.join");
	CHECK(String(sent_json(1)["lobby_id"]) == room);
	const Dictionary refusal = BlaziumGamesWeb::refused("AUTH_REJECTED");
	BlaziumGamesWeb::fake_reply(2, refusal);
	scope.games->poll();
	SIGNAL_CHECK("web_call_finished", one_signal("lobby.join", refusal));
	SIGNAL_UNWATCH(scope.games, "web_call_finished");
}

TEST_CASE("[BlaziumGames] stale lobby answers cannot join a new player") {
	AnalyticsScope scope;
	BlaziumGamesWeb::set_fake_host(&fake_page, "1.10.0");
	const Dictionary cancelled = BlaziumGamesWeb::refused("CANCELLED");
	SIGNAL_WATCH(scope.games, "web_call_finished");
	CHECK(bool(scope.games->join_lobby("room")["pending"]));
	BlaziumGamesWeb::fake_reply(1, page_answer(Dictionary()));
	BlaziumGamesWeb::fake_lobby_event("lobby.credentials_invalidated", Dictionary());
	scope.games->poll();
	SIGNAL_CHECK("web_call_finished", one_signal("lobby.join", cancelled));
	SIGNAL_UNWATCH(scope.games, "web_call_finished");

	SIGNAL_WATCH(scope.games, "web_call_finished");
	CHECK(bool(scope.games->create_lobby("")["pending"]));
	CHECK(bool(scope.games->logout()["pending"]));
	BlaziumGamesWeb::fake_reply(2, page_answer(Dictionary()));
	scope.games->poll();
	SIGNAL_CHECK("web_call_finished", one_signal("lobby.create", cancelled));
	SIGNAL_UNWATCH(scope.games, "web_call_finished");
}

TEST_CASE("[BlaziumGames] leaving cancels a pending browser join") {
	AnalyticsScope scope;
	BlaziumGamesWeb::set_fake_host(&fake_page, "1.7.0");
	CHECK(bool(scope.games->join_lobby("room")["pending"]));
	SIGNAL_WATCH(scope.games, "web_lobby_event");
	BlaziumGamesWeb::fake_lobby_event("lobby.message", Dictionary());
	CHECK(bool(scope.games->leave_lobby()["pending"]));
	REQUIRE(sent_names() == "lobby.join lobby.forget");
	SIGNAL_WATCH(scope.games, "web_call_finished");
	BlaziumGamesWeb::fake_reply(1, page_answer(Dictionary()));
	scope.games->poll();
	SIGNAL_CHECK("web_call_finished", one_signal("lobby.join", BlaziumGamesWeb::refused("CANCELLED")));
	CHECK(bool(scope.games->join_lobby("new-room")["pending"]));
	scope.games->poll();
	SIGNAL_CHECK_FALSE("web_lobby_event");
	SIGNAL_UNWATCH(scope.games, "web_lobby_event");
	SIGNAL_UNWATCH(scope.games, "web_call_finished");
}

TEST_CASE("[SceneTree][BlaziumGames] a shared addon bridge owns browser events in either registration order") {
	AnalyticsScope scope;
	BlaziumGamesWeb::set_fake_host(&fake_page, "1.7.1");
	Window *root = SceneTree::get_singleton()->get_root();
	root->add_to_group("blazium_service");
	CHECK(String(scope.games->join_lobby("room")["code"]) == "NOT_SUPPORTED");
	CHECK(sent_names().is_empty());
	root->remove_from_group("blazium_service");

	CHECK(bool(scope.games->create_lobby("")["pending"]));
	SIGNAL_WATCH(scope.games, "web_call_finished");
	BlaziumGamesWeb::fake_reply(1, page_answer(Dictionary()));
	root->add_to_group("blazium_service");
	scope.games->poll();
	SIGNAL_CHECK("web_call_finished", one_signal("lobby.create", BlaziumGamesWeb::refused("CANCELLED")));
	SIGNAL_UNWATCH(scope.games, "web_call_finished");
	CHECK(String(scope.games->create_lobby("")["code"]) == "NOT_SUPPORTED");
	root->remove_from_group("blazium_service");
}

TEST_CASE("[BlaziumGames] actions on the play page are sent each time") {
	AnalyticsScope scope;
	CHECK(scope.games->init() != "OK");
	BlaziumGamesWeb::set_fake_host(&fake_page, "1.4.0");
	CHECK(scope.games->init() == "OK");
	CHECK(scope.games->is_ready());
	REQUIRE(sent_names() == "lifecycle.ready auth.getState");

	CHECK(bool(scope.games->unlock_achievement("first")["pending"]));
	CHECK(bool(scope.games->send_action("jump", "{}")["pending"]));
	CHECK(bool(scope.games->send_action("jump", "{}")["pending"]));
	REQUIRE(sent_names() == "lifecycle.ready auth.getState player.achievement lobby.send lobby.send");
	CHECK(String(sent_json(2)["slug"]) == "first");

	SIGNAL_WATCH(scope.games, "web_call_finished");
	const Dictionary refused = BlaziumGamesWeb::refused("NOT_FOUND");
	BlaziumGamesWeb::fake_reply(3, refused);
	scope.games->poll();
	SIGNAL_CHECK("web_call_finished", one_signal("player.achievement", refused));
	SIGNAL_UNWATCH(scope.games, "web_call_finished");

	// Who is signed in is asked again after signing out.
	scope.games->logout();
	BlaziumGamesWeb::fake_reply(6, page_answer(Dictionary()));
	scope.games->poll();
	CHECK(sent_names().ends_with("auth.logout auth.getState"));
}

TEST_CASE("[BlaziumGames] a report to the play page keeps its id and names the session only after a yes") {
	const String session = "0123456789abcdef0123456789abcdef";
	AnalyticsScope scope;
	BlaziumGamesWeb::set_fake_host(&fake_page, "1.4.0", session);
	const auto report = [&](const String &p_text, bool p_arrives) {
		sent_calls.clear();
		CHECK(bool(scope.games->report_bug(p_text, "1.0", "Web", "wasm32", "", "build-1")["pending"]));
		REQUIRE(sent_names() == "bugs.report");
		const Dictionary params = sent_json(0);
		Dictionary answer;
		answer["ok"] = p_arrives;
		BlaziumGamesWeb::fake_reply(1, answer);
		scope.games->poll();
		return params;
	};

	const Dictionary first = report("The door is stuck", false);
	const String id = first["report_id"];
	CHECK(id.length() == 32);
	CHECK(String(first["build_id"]) == "build-1");
	CHECK_FALSE(first.has("session_id"));
	CHECK(String(report("The door is stuck", true)["report_id"]) == id); // It did not arrive, so it is the same report.
	const String next = report("The door is stuck", false)["report_id"];
	CHECK(next != id);
	CHECK(String(report("The lamp is dark", true)["report_id"]) != next);

	// The project asks for no consent, but the player did not agree.
	scope.require_consent(false);
	scope.games->record_event("door");
	CHECK_FALSE(report("a", true).has("session_id"));
	scope.require_consent(true);

	scope.games->set_consent("{\"usage\":true}");
	CHECK(String(report("b", true)["session_id"]) == session);
	scope.games->set_consent("{\"usage\":false}");
	CHECK_FALSE(report("c", true).has("session_id"));
}

#ifndef WEB_ENABLED
struct BugPost {
	String path;
	String key;
	String token;
	String body; // With a "?" for each byte that is no letter.
	int size = 0;
};
// The upload thread writes these, and the test reads them only after it has ended.
static LocalVector<BugPost> bug_posts;
static int bug_status = 200;

static Dictionary fake_bug_sender(const String &p_path, const Vector<String> &p_headers, const PackedByteArray &p_body, uint64_t p_timeout_ms, const SafeFlag &p_cancel) {
	BugPost post;
	post.path = p_path;
	for (const String &header : p_headers) {
		if (header.begins_with("Idempotency-Key: ")) {
			post.key = header.trim_prefix("Idempotency-Key: ");
		} else if (header.begins_with("Authorization: Bearer ")) {
			post.token = header.trim_prefix("Authorization: Bearer ");
		}
	}
	PackedByteArray text = p_body;
	for (int i = 0; i < text.size(); i++) {
		if (text[i] < 32 || text[i] > 126) {
			text.write[i] = '?';
		}
	}
	post.body = String::utf8((const char *)text.ptr(), text.size());
	post.size = p_body.size();
	bug_posts.push_back(post);
	Dictionary answer;
	answer["ok"] = bug_status == 200;
	answer["status"] = bug_status;
	if (bug_status == 0) {
		answer["code"] = "NETWORK"; // As blazium_connect_upload() says it.
	}
	return answer;
}

static LocalVector<Dictionary> bug_results;
static LocalVector<Dictionary> saved_bug_results;

static void note_bug_result(const Dictionary &p_result) {
	bug_results.push_back(p_result);
}

static void note_saved_bug_result(const Dictionary &p_result) {
	saved_bug_results.push_back(p_result);
}

// The engine sends the reports of a game with an id, and nothing reaches the network.
struct BugScope {
	AnalyticsScope base;
	BlaziumGames *games = base.games;
	ProjectSettings *settings = ProjectSettings::get_singleton();
	String folder = base.dir.path_join("bugs");
	Variant old_game;

	explicit BugScope(bool p_keep) {
		old_game = settings->has_setting("blazium/game/game_uid") ? settings->get_setting("blazium/game/game_uid") : Variant();
		settings->set_setting("blazium/game/game_uid", "game-1");
		settings->set_setting("blazium_games/keep_unsent_bug_reports", p_keep);
		BlaziumGamesSavedBugs::set_test_folder(folder);
		games->set_fake_bug_sender(&fake_bug_sender);
		blazium_connect_restore("");
		games->connect("bug_report_finished", callable_mp_static(&note_bug_result));
		games->connect("saved_bug_report_finished", callable_mp_static(&note_saved_bug_result));
		start();
		bug_posts.clear();
		bug_results.clear();
		saved_bug_results.clear();
		bug_status = 200;
	}

	~BugScope() {
		games->disconnect("bug_report_finished", callable_mp_static(&note_bug_result));
		games->disconnect("saved_bug_report_finished", callable_mp_static(&note_saved_bug_result));
		blazium_connect_restore("");
		BlaziumGamesSavedBugs::clear();
		start();
		games->set_fake_bug_sender(nullptr);
		BlaziumGamesSavedBugs::set_test_folder(String());
		settings->set_setting("blazium_games/keep_unsent_bug_reports", false);
		settings->set_setting("blazium/game/game_uid", old_game);
	}

	// Sends what waits, as the first frames of a game do.
	void saved() {
		for (int i = 0; i < 5000; i++) {
			games->poll_saved_bugs();
			if (!games->is_saved_bug_pending()) {
				return;
			}
			OS::get_singleton()->delay_usec(1000);
		}
		FAIL("the waiting reports did not end");
	}

	void start() {
		games->fake_next_start();
		saved();
	}

	Dictionary report(const String &p_text, int p_status, const String &p_picture = String(), const String &p_build = "build-1") {
		bug_status = p_status;
		bug_results.clear();
		const Dictionary started = games->report_bug(p_text, "1.0", "Linux", "x86_64", "token=supersecret", p_build, p_picture);
		CHECK(bool(started["ok"]));
		for (int i = 0; i < 5000 && games->is_bug_pending(); i++) {
			OS::get_singleton()->delay_usec(1000);
			games->poll();
		}
		CHECK_FALSE(games->is_bug_pending());
		CHECK(bug_results.size() == 1);
		return bug_results.is_empty() ? Dictionary() : bug_results[0];
	}

	// A token that names a player. Its signature is not checked here.
	void sign_in(const String &p_user) {
		const CharString claims = ("{\"sub\":\"" + p_user + "\"}").utf8();
		blazium_connect_restore("e30." + CryptoCore::b64_encode_str((const uint8_t *)claims.get_data(), claims.length()).trim_suffix("=").trim_suffix("=") + ".x");
	}
};

TEST_CASE("[BlaziumGames] a report that the engine sends keeps its key until it arrived") {
	BugScope scope(false);
	if (scope.games->is_library_loaded()) {
		return; // The library sends the report itself.
	}
	const auto report = [&](const String &p_text, const String &p_build, bool p_arrives) {
		const uint32_t before = bug_posts.size();
		const Dictionary result = scope.report(p_text, p_arrives ? 200 : 0, String(), p_build);
		CHECK_FALSE(bool(result["saved"]));
		REQUIRE(bug_posts.size() == before + 1);
		return bug_posts[before].key;
	};

	const String key = report("The door is stuck", "build-1", false);
	CHECK(key.length() == 32);
	CHECK(report("The door is stuck", "build-1", false) == key); // The answer was lost, so it is the same report.
	CHECK(report("The door is stuck", "build-1", true) == key);
	const String next = report("The door is stuck", "build-1", false);
	CHECK(next != key); // The first one arrived.
	CHECK(report("The door is stuck", "build-2", false) != next);
	const String other = report("The lamp is dark", "build-2", true);
	CHECK(other != key);
	CHECK(other != next);

	// The game did not turn it on, so nothing was written.
	CHECK_FALSE(DirAccess::dir_exists_absolute(scope.folder));
	CHECK(scope.games->saved_bug_report_count() == 0);
}

TEST_CASE("[BlaziumGames] a restricted session sends no report that waits and keeps none") {
	BugScope scope(true);
	if (scope.games->is_library_loaded()) {
		return;
	}
	CHECK(bool(scope.report("The door is stuck", 0)["saved"]));
	REQUIRE(bug_posts.size() == 1);
	const String key = bug_posts[0].key;

	bug_status = 200;
	TelemetryConsent::set_restricted_session(true);
	scope.start();
	scope.sign_in("ann");
	scope.saved();
	CHECK(bug_posts.size() == 1);
	CHECK(scope.games->saved_bug_report_count() == 1);
	blazium_connect_restore("");
	TelemetryConsent::set_restricted_session(false);
	scope.start();
	REQUIRE(bug_posts.size() == 2);
	CHECK(bug_posts[1].key == key);
	CHECK(scope.games->saved_bug_report_count() == 0);

	// The session becomes restricted while a report is on its way.
	bug_status = 0;
	bug_results.clear();
	CHECK(bool(scope.games->report_bug("The lamp is dark", "1.0", "Linux", "x86_64", "", "build-1", "")["ok"]));
	TelemetryConsent::set_restricted_session(true);
	for (int i = 0; i < 5000 && scope.games->is_bug_pending(); i++) {
		OS::get_singleton()->delay_usec(1000);
		scope.games->poll();
	}
	TelemetryConsent::set_restricted_session(false);
	REQUIRE(bug_results.size() == 1);
	CHECK_FALSE(bool(bug_results[0]["saved"]));
	CHECK(String(bug_results[0]["not_saved_code"]) == "restricted");
	CHECK(scope.games->saved_bug_report_count() == 0);
}

TEST_CASE("[BlaziumGames] a report without a connection is sent at the next start with its key") {
	BugScope scope(true);
	if (scope.games->is_library_loaded()) {
		return;
	}
	const String picture = scope.base.dir.path_join("shot.png");
	const PackedByteArray png = String("89504e470d0a1a0a00ff").hex_decode();
	{
		Ref<FileAccess> file = FileAccess::open(picture, FileAccess::WRITE);
		REQUIRE(file.is_valid());
		file->store_buffer(png.ptr(), png.size());
	}
	const Dictionary result = scope.report("The door is stuck", 0, picture);
	CHECK_FALSE(bool(result["ok"]));
	CHECK(bool(result["saved"]));
	CHECK(String(result["not_saved"]).is_empty());
	CHECK(String(result["screenshot_missing"]).is_empty());
	CHECK(scope.games->saved_bug_report_count() == 1);
	REQUIRE(bug_posts.size() == 1);
	const BugPost first = bug_posts[0];
	CHECK(first.path == "/public/bugs");
	CHECK_FALSE(first.body.contains("supersecret"));

	// Still no connection: it stays.
	scope.start();
	REQUIRE(bug_posts.size() == 2);
	CHECK(scope.games->saved_bug_report_count() == 1);
	CHECK(saved_bug_results.is_empty());

	bug_status = 200;
	scope.start();
	REQUIRE(bug_posts.size() == 3);
	CHECK(bug_posts[2].key == first.key);
	CHECK(bug_posts[2].path == first.path);
	CHECK(bug_posts[2].body == first.body);
	CHECK(bug_posts[2].size == first.size);
	CHECK(scope.games->saved_bug_report_count() == 0);
	REQUIRE(saved_bug_results.size() == 1);
	CHECK(bool(saved_bug_results[0]["ok"]));
	CHECK(String(saved_bug_results[0]["report_id"]) == first.key);
	scope.start();
	CHECK(bug_posts.size() == 3);

	// Sent again by the player before the next start, it is the same report and waits no longer.
	scope.report("The lamp is dark", 503);
	CHECK(scope.games->saved_bug_report_count() == 1);
	CHECK(bool(scope.report("The lamp is dark", 200)["ok"]));
	CHECK(bug_posts[3].key == bug_posts[4].key);
	CHECK(scope.games->saved_bug_report_count() == 0);
	scope.start();
	CHECK(bug_posts.size() == 5);

	// A report that arrived takes along what waited.
	scope.report("One", 0);
	scope.report("Two", 200);
	scope.saved();
	REQUIRE(bug_posts.size() == 8);
	CHECK(bug_posts[7].key == bug_posts[5].key);
	CHECK(scope.games->saved_bug_report_count() == 0);
}

TEST_CASE("[BlaziumGames] a waiting report goes only with the player who wrote it") {
	BugScope scope(true);
	if (scope.games->is_library_loaded()) {
		return;
	}
	scope.sign_in("player-ada");
	const String token = blazium_connect_jwt();
	CHECK(bool(scope.report("The door is stuck", 0)["saved"]));
	REQUIRE(bug_posts.size() == 1);
	CHECK(bug_posts[0].path == "/games/" + blazium_connect_game_uid() + "/bugs");
	CHECK(bug_posts[0].token == token);
	const PackedStringArray names = DirAccess::get_files_at(scope.folder);
	REQUIRE(names.size() == 1);
	const String stored = FileAccess::get_file_as_string(scope.folder.path_join(names[0]));
	CHECK(stored.contains("The door is stuck"));
	CHECK_FALSE(stored.contains(token));
	CHECK_FALSE(stored.contains("player-ada"));
	CHECK_FALSE(stored.contains("supersecret"));

	bug_status = 200;
	blazium_connect_restore("");
	scope.start(); // Nobody.
	scope.sign_in("bob");
	scope.start(); // Somebody else.
	CHECK(bug_posts.size() == 1);
	CHECK(scope.games->saved_bug_report_count() == 1);

	scope.sign_in("player-ada");
	scope.games->poll_saved_bugs(); // The sign-in alone is enough.
	scope.saved();
	REQUIRE(bug_posts.size() == 2);
	CHECK(bug_posts[1].key == bug_posts[0].key);
	CHECK(bug_posts[1].token == token);
	CHECK(scope.games->saved_bug_report_count() == 0);

	// The report of a guest stays one after a sign-in.
	blazium_connect_restore("");
	CHECK(bool(scope.report("The lamp is dark", 0)["saved"]));
	bug_status = 200;
	scope.sign_in("bob");
	scope.start();
	REQUIRE(bug_posts.size() == 4);
	CHECK(bug_posts[3].path == "/public/bugs");
	CHECK(bug_posts[3].token.is_empty());
}

TEST_CASE("[BlaziumGames] waiting reports are few, end after seven days and go when the player says no") {
	BugScope scope(true);
	if (scope.games->is_library_loaded()) {
		return;
	}
	// The service refused it, so it is not kept.
	const Dictionary refused = scope.report("Refused", 400);
	CHECK_FALSE(bool(refused["saved"]));
	CHECK(scope.games->saved_bug_report_count() == 0);

	for (int i = 0; i < 5; i++) {
		CHECK(bool(scope.report("Report " + itos(i), 0)["saved"]));
	}
	const Dictionary sixth = scope.report("Report 5", 0);
	CHECK_FALSE(bool(sixth["saved"]));
	CHECK_FALSE(String(sixth["not_saved"]).is_empty());
	CHECK(String(sixth["not_saved_code"]) == "too_many_saved");
	CHECK(scope.games->saved_bug_report_count() == 5);

	// One that the service refuses later goes too, and the others stay when it does not answer.
	bug_status = 400;
	const uint32_t before = bug_posts.size();
	scope.start();
	CHECK(bug_posts.size() == before + 5);
	CHECK(saved_bug_results.size() == 5);
	CHECK_FALSE(bool(saved_bug_results[0]["ok"]));
	CHECK(scope.games->saved_bug_report_count() == 0);

	CHECK(bool(scope.report("Old", 0)["saved"]));
	BlaziumGamesSavedBugs::set_test_folder(scope.folder, 7 * 24 * 60 * 60 - 60);
	CHECK(scope.games->saved_bug_report_count() == 1);
	BlaziumGamesSavedBugs::set_test_folder(scope.folder, 7 * 24 * 60 * 60 + 60);
	const uint32_t posts = bug_posts.size();
	bug_status = 200;
	scope.start();
	CHECK(bug_posts.size() == posts);
	CHECK(DirAccess::get_files_at(scope.folder).is_empty());
	BlaziumGamesSavedBugs::set_test_folder(scope.folder);

	CHECK(bool(scope.report("No", 0)["saved"]));
	scope.games->clear_saved_bug_reports();
	CHECK(scope.games->saved_bug_report_count() == 0);
	CHECK(bool(scope.report("Delete", 0)["saved"]));
	scope.games->delete_my_data();
	CHECK(scope.games->saved_bug_report_count() == 0);
	// A template can be built without analytics.
	if (Engine::get_singleton()->has_singleton("Analytics")) {
		CHECK(bool(scope.report("Delete all", 0)["saved"]));
		CHECK(int(Engine::get_singleton()->get_singleton_object("Analytics")->call("delete_my_data")) == OK);
		CHECK(scope.games->saved_bug_report_count() == 0);
	}

	// A session with restrictions keeps nothing.
	TelemetryConsent::set_restricted_session(true);
	const Dictionary restricted = scope.report("Restricted", 0);
	TelemetryConsent::set_restricted_session(false);
	CHECK_FALSE(bool(restricted["saved"]));
	CHECK_FALSE(String(restricted["not_saved"]).is_empty());
	CHECK(String(restricted["not_saved_code"]) == "restricted");

	// A game that turned it off again deletes what is left.
	CHECK(bool(scope.report("Left", 0)["saved"]));
	scope.settings->set_setting("blazium_games/keep_unsent_bug_reports", false);
	const uint32_t last = bug_posts.size();
	bug_status = 200;
	scope.start();
	CHECK(bug_posts.size() == last);
	CHECK_FALSE(DirAccess::dir_exists_absolute(scope.folder));
}
#endif

TEST_CASE("[BlaziumGames] the launcher learns the folder of the game and tells why a picture is missing") {
	AnalyticsScope scope;
	HashMap<String, void *> symbols;
	symbols["BlaziumAPI_InitFlat"] = (void *)&fake_init;
	symbols["BlaziumAPI_Shutdown"] = (void *)&fake_shutdown;
	symbols["BlaziumAPI_ReportInGameBug"] = (void *)&fake_report_bug;

	// An older library has no function for the folder, and nothing else changes.
	scope.games->load_fake_library(symbols);
	REQUIRE(scope.games->init() == "OK");
	CHECK_FALSE(sent_names().contains("SetUserDir"));
	scope.games->shutdown();
	sent_calls.clear();

	symbols["BlaziumAPI_SetUserDir"] = (void *)&fake_set_user_dir;
	scope.games->load_fake_library(symbols);
	REQUIRE(scope.games->init() == "OK");
	REQUIRE(sent_names().begins_with("Init SetUserDir"));
	CHECK(String(sent_calls[1].args[0]) == OS::get_singleton()->get_user_data_dir());

	const String picture = scope.dir.path_join("shot.png");
	const PackedByteArray png = String("89504e470d0a1a0a00ff").hex_decode();
	{
		Ref<FileAccess> file = FileAccess::open(picture, FileAccess::WRITE);
		REQUIRE(file.is_valid());
		file->store_buffer(png.ptr(), png.size());
	}
	fake_bug_reply = "{\"ok\":true,\"screenshot_sent\":false,\"screenshot_missing\":\"the folder is not allowed\"}";
	Dictionary result = scope.games->report_bug("m", "1", "Windows", "x86_64", "", "b", picture);
	CHECK(bool(result["ok"]));
	CHECK(String(result["screenshot_missing"]) == "the folder is not allowed");
	CHECK(String(sent_calls[sent_calls.size() - 1].args[2]) == picture);

	fake_bug_reply = "{\"ok\":true,\"screenshot_sent\":true,\"screenshot_missing\":\"\"}";
	result = scope.games->report_bug("m", "1", "Windows", "x86_64", "", "b", picture);
	CHECK(String(result["screenshot_missing"]).is_empty());

	// The engine's own reason stays: it did not hand the picture over.
	fake_bug_reply = FAKE_OK;
	result = scope.games->report_bug("m", "1", "Windows", "x86_64", "", "b", scope.dir.path_join("none.png"));
	CHECK_FALSE(String(result["screenshot_missing"]).is_empty());
	CHECK(String(sent_calls[sent_calls.size() - 1].args[2]).is_empty());
	result = scope.games->report_bug("m", "1", "Windows", "x86_64", "", "b");
	CHECK(String(result["screenshot_missing"]).is_empty());
}

TEST_CASE("[BlaziumGames] the library keeps a report only when the game turned it on") {
	AnalyticsScope scope;
	ProjectSettings *settings = ProjectSettings::get_singleton();
	HashMap<String, void *> symbols;
	symbols["BlaziumAPI_InitFlat"] = (void *)&fake_init;
	symbols["BlaziumAPI_Shutdown"] = (void *)&fake_shutdown;
	symbols["BlaziumAPI_ReportInGameBug"] = (void *)&fake_report_bug;
	symbols["BlaziumAPI_SaveBugReport"] = (void *)&fake_save_bug;
	symbols["BlaziumAPI_SavedBugReports"] = (void *)&fake_saved_bugs;
	symbols["BlaziumAPI_ClearSavedBugReports"] = (void *)&fake_clear_bugs;
	scope.games->load_fake_library(symbols);
	REQUIRE(scope.games->init() == "OK");
	CHECK(sent_names().begins_with("Init ClearSavedBugReports")); // What an earlier version of the game kept.
	sent_calls.clear();

	fake_bug_reply = "{\"ok\":false,\"code\":\"service_unavailable\",\"error\":\"no connection\"}";
	Dictionary result = scope.games->report_bug("m", "1", "Linux", "x86_64", "", "b");
	CHECK_FALSE(bool(result["saved"]));
	CHECK(sent_names() == "ReportInGameBug");

	settings->set_setting("blazium_games/keep_unsent_bug_reports", true);
	sent_calls.clear();
	fake_save_reply = "{\"ok\":true,\"saved\":true,\"waiting\":1,\"screenshot_saved\":false}";
	result = scope.games->report_bug("m", "1", "Linux", "x86_64", "", "b");
	CHECK(bool(result["saved"]));
	CHECK_FALSE(bool(result["ok"]));
	CHECK(sent_names() == "ReportInGameBug SaveBugReport");
	CHECK(sent_calls[0].args == sent_calls[1].args);

	fake_save_reply = "{\"ok\":false,\"code\":\"not_standalone\",\"error\":\"only a standalone game keeps reports for later\"}";
	result = scope.games->report_bug("m", "1", "Linux", "x86_64", "", "b");
	CHECK_FALSE(bool(result["saved"]));
	CHECK(String(result["not_saved"]) == "only a standalone game keeps reports for later");
	CHECK(String(result["not_saved_code"]) == "not_standalone");

	sent_calls.clear();
	fake_bug_reply = "{\"ok\":false,\"code\":\"bad_request\",\"error\":\"no\"}";
	result = scope.games->report_bug("m", "1", "Linux", "x86_64", "", "b");
	CHECK_FALSE(bool(result["saved"]));
	CHECK(sent_names() == "ReportInGameBug");

	CHECK(scope.games->saved_bug_report_count() == 2);
	sent_calls.clear();
	scope.games->clear_saved_bug_reports();
	CHECK(sent_names() == "ClearSavedBugReports");
	settings->set_setting("blazium_games/keep_unsent_bug_reports", false);
	fake_bug_reply = FAKE_OK;
	fake_save_reply = FAKE_OK;
}

TEST_CASE("[BlaziumGames] reports of the library are deleted at its next start when it does not run") {
	AnalyticsScope scope;
	ProjectSettings *settings = ProjectSettings::get_singleton();
	settings->set_setting("blazium_games/keep_unsent_bug_reports", true);
	HashMap<String, void *> symbols;
	symbols["BlaziumAPI_InitFlat"] = (void *)&fake_init;
	symbols["BlaziumAPI_Shutdown"] = (void *)&fake_shutdown;
	symbols["BlaziumAPI_ClearSavedBugReports"] = (void *)&fake_clear_bugs;
	const auto start = [&]() {
		scope.games->shutdown();
		scope.games->load_fake_library(symbols); // The shutdown has unloaded it.
		sent_calls.clear();
		CHECK(scope.games->init() == "OK");
		return sent_names();
	};

	// Before the first start, and only once.
	scope.games->delete_my_data();
	CHECK(start() == "Init ClearSavedBugReports");
	CHECK(start() == "Init");

	// After a shutdown.
	scope.games->shutdown();
	scope.games->delete_my_data();
	CHECK(start() == "Init ClearSavedBugReports");
	CHECK(start() == "Init");

	// The game closes before the library starts again. Then only the disk knows it.
	scope.games->shutdown();
	scope.games->delete_my_data();
	BlaziumGamesSavedBugs::set_test_folder(scope.dir.path_join("bugs"));
	CHECK(start() == "Init ClearSavedBugReports");
	BlaziumGamesSavedBugs::set_test_folder(scope.dir.path_join("bugs"));
	CHECK(start() == "Init");

	// With a launcher the library refuses it, so it is asked again until it has done it.
	fake_clear_reply = "{\"ok\":false,\"code\":\"not_standalone\"}";
	sent_calls.clear();
	scope.games->clear_saved_bug_reports();
	CHECK(sent_names() == "ClearSavedBugReports");
	CHECK(start() == "Init ClearSavedBugReports");
	fake_clear_reply = FAKE_OK;
	CHECK(start() == "Init ClearSavedBugReports");
	CHECK(start() == "Init");

	// While it runs it is done at once.
	sent_calls.clear();
	scope.games->clear_saved_bug_reports();
	CHECK(sent_names() == "ClearSavedBugReports");
	CHECK(start() == "Init");
	settings->set_setting("blazium_games/keep_unsent_bug_reports", false);
}

TEST_CASE("[BlaziumGames] the library holds the reports that wait in a restricted session") {
	AnalyticsScope scope;
	const bool before = TelemetryConsent::is_restricted_session();
	HashMap<String, void *> symbols;
	symbols["BlaziumAPI_InitFlat"] = (void *)&fake_init;
	symbols["BlaziumAPI_Shutdown"] = (void *)&fake_shutdown;
	symbols["BlaziumAPI_RunCallbacks"] = (void *)&fake_run_callbacks;

	// An older library has no such function, and nothing else changes.
	TelemetryConsent::set_restricted_session(true);
	scope.games->load_fake_library(symbols);
	CHECK(scope.games->init() == "OK");
	CHECK_FALSE(sent_names().contains("HoldSavedBugReports"));
	scope.games->shutdown();

	// It is told before init, so nothing can go out before it knows.
	symbols["BlaziumAPI_HoldSavedBugReports"] = (void *)&fake_hold_bugs;
	scope.games->load_fake_library(symbols);
	sent_calls.clear();
	CHECK(scope.games->init() == "OK");
	CHECK(sent_names().begins_with("HoldSavedBugReports Init"));
	CHECK(int(sent_calls[0].args[0]) == 1);
	sent_calls.clear();
	scope.games->poll();
	CHECK(sent_names() == "RunCallbacks"); // Only a change is told again.

	// The session changes while the game runs. The library hears it before it can send.
	TelemetryConsent::set_restricted_session(false);
	sent_calls.clear();
	scope.games->poll();
	CHECK(sent_names() == "HoldSavedBugReports RunCallbacks");
	CHECK(int(sent_calls[0].args[0]) == 0);
	TelemetryConsent::set_restricted_session(true);
	sent_calls.clear();
	scope.games->poll();
	CHECK(sent_names() == "HoldSavedBugReports RunCallbacks");
	CHECK(int(sent_calls[0].args[0]) == 1);
	scope.games->shutdown();

	// The library remembers the last value after a shutdown, so a new start always tells it.
	TelemetryConsent::set_restricted_session(false);
	symbols["BlaziumAPI_SetConsent"] = (void *)&fake_set_consent;
	scope.games->load_fake_library(symbols); // The shutdown has unloaded it.
	sent_calls.clear();
	CHECK(scope.games->init() == "OK");
	CHECK(sent_names().begins_with("HoldSavedBugReports Init"));
	CHECK(int(sent_calls[0].args[0]) == 0);

	// A change after the last callbacks counts too, because the library can still send while it shuts down. It comes
	// before everything else that the shutdown does.
	scope.games->set_consent("{\"usage\":true,\"errors\":true}");
	TelemetryConsent::set_restricted_session(true);
	sent_calls.clear();
	scope.games->shutdown();
	CHECK(sent_names() == "HoldSavedBugReports SetConsent Shutdown");
	CHECK(int(sent_calls[0].args[0]) == 1);
	TelemetryConsent::set_restricted_session(before);
}

TEST_CASE("[BlaziumGames] a report names the engine's session only after a yes") {
	Dictionary analytics;
	analytics["session_id"] = "abc";
	analytics["enabled"] = true;
	for (const char *consent : { "unset", "declined", "" }) {
		analytics["consent"] = consent;
		CHECK_MESSAGE(BlaziumGames::bug_session(analytics).is_empty(), consent);
	}
	analytics["consent"] = "accepted";
	CHECK(BlaziumGames::bug_session(analytics) == "abc");
	analytics["enabled"] = false;
	CHECK(BlaziumGames::bug_session(analytics).is_empty());
	CHECK(BlaziumGames::bug_session(Dictionary()).is_empty());
}

TEST_CASE("[BlaziumGames] an older play page gets no events") {
	AnalyticsScope scope;
	scope.require_consent(false);
	BlaziumGamesWeb::set_fake_host(&fake_page, "1.1.0");
	CHECK(String(scope.games->record_event("door")["code"]) == "library_too_old");
	CHECK(String(scope.games->purchase("USD", 499, "sword")["code"]) == "library_too_old");
	CHECK(String(scope.games->set_consent("{\"usage\":true}")["code"]) == "consent_not_applied");
	CHECK(sent_calls.is_empty());
}

TEST_CASE("[BlaziumGames] record_event keeps its earlier signature") {
	const MethodBind *method = ClassDB::get_method("BlaziumGames", "record_event");
	REQUIRE(method != nullptr);
	CHECK(method->get_argument_count() == 2);
	CHECK(method->get_default_argument_count() == 1);
#ifndef DISABLE_DEPRECATED
	CHECK(ClassDB::get_method_compatibility_hashes("BlaziumGames", "record_event").size() == 1);
#endif
	AnalyticsScope scope;
	scope.require_consent(false);
	scope.library(true);
	REQUIRE(scope.games->init() == "OK");
	CHECK(bool(Dictionary(scope.games->call("record_event", "door"))["ok"]));
	REQUIRE(sent_names() == "Init SetConsent RecordEvent");
	CHECK(sent_calls[2].args == sent_args("door"));
}

} // namespace TestBlaziumGames
