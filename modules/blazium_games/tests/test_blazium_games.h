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

#include "core/config/project_settings.h"
#include "core/config/telemetry_consent.h"
#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "core/io/json.h"
#include "core/os/os.h"
#include "tests/signal_watcher.h"
#include "tests/test_macros.h"

#include "modules/blazium_games/blazium_games.h"
#include "modules/blazium_games/blazium_games_analytics.h"
#include "modules/blazium_games/blazium_games_connect.h"
#include "modules/blazium_games/blazium_games_loader.h"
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

TEST_CASE("[BlaziumGames] a browser build says that it cannot create or join a lobby") {
	AnalyticsScope scope;
	BlaziumGamesWeb::set_fake_host(&fake_page, "1.4.0");

	const Dictionary created = scope.games->create_lobby("");
	CHECK_FALSE(bool(created["ok"]));
	CHECK(String(created["code"]) == "NOT_SUPPORTED");
	CHECK(String(Dictionary(created["error"])["message"]) == "A browser build cannot create a lobby yet");
	const Dictionary joined = scope.games->join_lobby("a");
	CHECK_FALSE(bool(joined["ok"]));
	CHECK(String(joined["code"]) == "NOT_SUPPORTED");
	CHECK(String(Dictionary(joined["error"])["message"]) == "A browser build cannot join a lobby yet");
	CHECK(sent_names().is_empty()); // Nothing reaches the page.

	// Other refusals keep their code as the message.
	CHECK(String(Dictionary(BlaziumGamesWeb::refused("NO_HOST")["error"])["message"]) == "NO_HOST");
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
static Vector<String> bug_keys;
static bool bug_answer_lost = false;

static Dictionary fake_bug_sender(const String &p_path, const Vector<String> &p_headers, const PackedByteArray &p_body, uint64_t p_timeout_ms, const SafeFlag &p_cancel) {
	for (const String &header : p_headers) {
		if (header.begins_with("Idempotency-Key: ")) {
			bug_keys.push_back(header.trim_prefix("Idempotency-Key: "));
		}
	}
	Dictionary answer;
	answer["ok"] = !bug_answer_lost;
	return answer;
}

TEST_CASE("[BlaziumGames] a report that the engine sends keeps its key until it arrived") {
	AnalyticsScope scope;
	if (scope.games->is_library_loaded()) {
		return; // The library sends the report itself.
	}
	ProjectSettings *settings = ProjectSettings::get_singleton();
	const Variant old_game = settings->has_setting("blazium/game/game_uid") ? settings->get_setting("blazium/game/game_uid") : Variant();
	settings->set_setting("blazium/game/game_uid", "game-1");
	scope.games->set_fake_bug_sender(&fake_bug_sender);
	bug_keys.clear();
	const auto report = [&](const String &p_text, const String &p_build, bool p_arrives) {
		bug_answer_lost = !p_arrives;
		const int before = bug_keys.size();
		const Dictionary started = scope.games->report_bug(p_text, "1.0", "Linux", "x86_64", "", p_build);
		REQUIRE(bool(started["ok"]));
		for (int i = 0; i < 5000 && scope.games->is_bug_pending(); i++) {
			OS::get_singleton()->delay_usec(1000);
			scope.games->poll();
		}
		REQUIRE(!scope.games->is_bug_pending());
		REQUIRE(bug_keys.size() == before + 1);
		return bug_keys[before];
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

	scope.games->set_fake_bug_sender(nullptr);
	settings->set_setting("blazium/game/game_uid", old_game);
}
#endif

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
