/**************************************************************************/
/*  blazium_games.cpp                                                     */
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

#include "blazium_games.h"
#include "blazium_games.compat.inc"

#include "blazium_games_analytics.h"
#include "blazium_games_connect.h"
#include "blazium_games_web.h"

#define BLAZIUM_API_STATIC
#include "blazium/blazium_api_common.h"
#include "blazium/blazium_wire.h"

#include "core/config/engine.h"
#include "core/config/project_settings.h"
#include "core/config/telemetry_consent.h"
#include "core/crypto/crypto_core.h"
#include "core/io/file_access.h"
#include "core/io/json.h"
#if __has_include("core/object/callable_mp.h")
#include "core/object/callable_mp.h"
#else
#include "core/object/callable_method_pointer.h"
#endif
#include "core/object/class_db.h"
#include "core/os/os.h"
#include "scene/main/scene_tree.h"

#if defined(WINDOWS_ENABLED)
#define BG_CALL __cdecl
#else
#define BG_CALL
#endif

using BgInit = EBlaziumAPIInitResult(BG_CALL *)(BlaziumErrMsg *);
using BgInitServer = EBlaziumAPIInitResult(BG_CALL *)(uint16_t, const char *, BlaziumErrMsg *);
using BgVoid = void(BG_CALL *)();
using BgInt = int(BG_CALL *)();
using BgStr0 = const char *(BG_CALL *)();
using BgStr1 = const char *(BG_CALL *)(const char *);
using BgHold = const char *(BG_CALL *)(int32_t);
using BgConn = void(BG_CALL *)(void (*)(int));

static BlaziumGames *bg_singleton_frame = nullptr;

static void bg_on_connection(int p_connected) {
	if (bg_singleton_frame) {
		bg_singleton_frame->emit_signal(SNAME("connection_changed"), p_connected != 0);
	}
}

static void bg_on_user(int p_logged_on) {
	if (bg_singleton_frame) {
		bg_singleton_frame->emit_signal(SNAME("user_changed"), p_logged_on != 0);
	}
}

static void bg_frame() {
	if (bg_singleton_frame) {
		bg_singleton_frame->frame();
	}
}

BlaziumGames *BlaziumGames::singleton = nullptr;

BlaziumGames::BlaziumGames() {
	singleton = this;
	bg_singleton_frame = this;
}

BlaziumGames::~BlaziumGames() {
	bug_upload.cancel.set();
	saved_upload.cancel.set();
	for (BugUpload *upload : { &bug_upload, &saved_upload }) {
		if (upload->thread.is_started()) {
			upload->thread.wait_to_finish();
		}
	}
	shutdown();
	if (singleton == this) {
		singleton = nullptr;
	}
	if (bg_singleton_frame == this) {
		bg_singleton_frame = nullptr;
	}
}

void BlaziumGames::_bind_methods() {
	ClassDB::bind_method(D_METHOD("is_library_loaded"), &BlaziumGames::is_library_loaded);
	ClassDB::bind_method(D_METHOD("symbol_names"), &BlaziumGames::symbol_names);
	ClassDB::bind_method(D_METHOD("probe_symbols"), &BlaziumGames::probe_symbols);
	ClassDB::bind_method(D_METHOD("init"), &BlaziumGames::init);
	ClassDB::bind_method(D_METHOD("init_server", "port", "version"), &BlaziumGames::init_server);
	ClassDB::bind_method(D_METHOD("shutdown"), &BlaziumGames::shutdown);
	ClassDB::bind_method(D_METHOD("is_ready"), &BlaziumGames::is_ready);
	ClassDB::bind_method(D_METHOD("is_server"), &BlaziumGames::is_server);
	ClassDB::bind_method(D_METHOD("logged_on"), &BlaziumGames::logged_on);
	ClassDB::bind_method(D_METHOD("user_uid"), &BlaziumGames::user_uid);
	ClassDB::bind_method(D_METHOD("display_name"), &BlaziumGames::display_name);
	ClassDB::bind_method(D_METHOD("avatar_url"), &BlaziumGames::avatar_url);
	ClassDB::bind_method(D_METHOD("username"), &BlaziumGames::username);
	ClassDB::bind_method(D_METHOD("game_uid"), &BlaziumGames::game_uid);
	ClassDB::bind_method(D_METHOD("request_token", "audience"), &BlaziumGames::request_token);
	ClassDB::bind_method(D_METHOD("forget_tokens"), &BlaziumGames::forget_tokens);
	ClassDB::bind_method(D_METHOD("start_login", "game_uid"), &BlaziumGames::start_login, DEFVAL(""));
	ClassDB::bind_method(D_METHOD("login_state"), &BlaziumGames::login_state);
	ClassDB::bind_method(D_METHOD("cancel_login"), &BlaziumGames::cancel_login);
	ClassDB::bind_method(D_METHOD("logout"), &BlaziumGames::logout);
	ClassDB::bind_method(D_METHOD("export_session"), &BlaziumGames::export_session);
	ClassDB::bind_method(D_METHOD("restore_session", "token", "game_uid"), &BlaziumGames::restore_session, DEFVAL(""));
	ClassDB::bind_method(D_METHOD("create_lobby", "lobby_type"), &BlaziumGames::create_lobby);
	ClassDB::bind_method(D_METHOD("join_lobby", "lobby_id"), &BlaziumGames::join_lobby);
	ClassDB::bind_method(D_METHOD("lobby_status", "lobby_id"), &BlaziumGames::lobby_status);
	ClassDB::bind_method(D_METHOD("fetch_ice", "session_id"), &BlaziumGames::fetch_ice);
	ClassDB::bind_method(D_METHOD("lobby_seat"), &BlaziumGames::lobby_seat);
	ClassDB::bind_method(D_METHOD("leave_lobby"), &BlaziumGames::leave_lobby);
	ClassDB::bind_method(D_METHOD("report_bug", "message", "client_version", "os_name", "arch", "log_text", "build_id", "screenshot_path"), &BlaziumGames::report_bug, DEFVAL(""), DEFVAL(""));
	ClassDB::bind_method(D_METHOD("saved_bug_report_count"), &BlaziumGames::saved_bug_report_count);
	ClassDB::bind_method(D_METHOD("clear_saved_bug_reports"), &BlaziumGames::clear_saved_bug_reports);
	ClassDB::bind_method(D_METHOD("bug_notices"), &BlaziumGames::bug_notices);
	ClassDB::bind_method(D_METHOD("ack_bug_notices", "uids_json"), &BlaziumGames::ack_bug_notices);
	ClassDB::bind_method(D_METHOD("ownership"), &BlaziumGames::ownership);
	ClassDB::bind_method(D_METHOD("progress"), &BlaziumGames::progress);
	ClassDB::bind_method(D_METHOD("unlock_achievement", "slug"), &BlaziumGames::unlock_achievement);
	ClassDB::bind_method(D_METHOD("set_stat", "slug", "value"), &BlaziumGames::set_stat);
	ClassDB::bind_method(D_METHOD("record_event", "name", "fields_json"), &BlaziumGames::record_event, DEFVAL(""));
	ClassDB::bind_method(D_METHOD("record_standard_events", "build_id", "device_uid"), &BlaziumGames::record_standard_events, DEFVAL(""));
	ClassDB::bind_method(D_METHOD("track_event", "name", "fields_json"), &BlaziumGames::track_event, DEFVAL(""));
	ClassDB::bind_method(D_METHOD("level_start", "level", "fields_json"), &BlaziumGames::level_start, DEFVAL(""));
	ClassDB::bind_method(D_METHOD("level_complete", "level", "fields_json"), &BlaziumGames::level_complete, DEFVAL(""));
	ClassDB::bind_method(D_METHOD("level_fail", "level", "fields_json"), &BlaziumGames::level_fail, DEFVAL(""));
	ClassDB::bind_method(D_METHOD("currency_earned", "currency", "amount", "fields_json"), &BlaziumGames::currency_earned, DEFVAL(""));
	ClassDB::bind_method(D_METHOD("currency_spent", "currency", "amount", "fields_json"), &BlaziumGames::currency_spent, DEFVAL(""));
	ClassDB::bind_method(D_METHOD("item_acquired", "item_id", "fields_json"), &BlaziumGames::item_acquired, DEFVAL(""));
	ClassDB::bind_method(D_METHOD("item_used", "item_id", "fields_json"), &BlaziumGames::item_used, DEFVAL(""));
	ClassDB::bind_method(D_METHOD("purchase", "currency", "amount_cents", "item_id", "fields_json"), &BlaziumGames::purchase, DEFVAL(""));
	ClassDB::bind_method(D_METHOD("ad_event", "action", "ad_type", "fields_json"), &BlaziumGames::ad_event, DEFVAL(""));
	ClassDB::bind_method(D_METHOD("error_event", "severity", "message", "fields_json"), &BlaziumGames::error_event, DEFVAL(""));
	ClassDB::bind_method(D_METHOD("screen", "screen_name", "fields_json"), &BlaziumGames::screen, DEFVAL(""));
	ClassDB::bind_method(D_METHOD("set_global_fields", "fields_json"), &BlaziumGames::set_global_fields);
	ClassDB::bind_method(D_METHOD("set_player_group", "group", "value"), &BlaziumGames::set_player_group);
	ClassDB::bind_method(D_METHOD("start_session"), &BlaziumGames::start_session);
	ClassDB::bind_method(D_METHOD("end_session"), &BlaziumGames::end_session);
	ClassDB::bind_method(D_METHOD("set_consent", "choices_json"), &BlaziumGames::set_consent);
	ClassDB::bind_method(D_METHOD("flush_events"), &BlaziumGames::flush_events);
	ClassDB::bind_method(D_METHOD("reset_install_id"), &BlaziumGames::reset_install_id);
	ClassDB::bind_method(D_METHOD("delete_my_data"), &BlaziumGames::delete_my_data);
	ClassDB::bind_method(D_METHOD("patch_notices"), &BlaziumGames::patch_notices);
	ClassDB::bind_method(D_METHOD("ack_patch_notices", "uids_json"), &BlaziumGames::ack_patch_notices);
	ClassDB::bind_method(D_METHOD("transfer_item", "body_json"), &BlaziumGames::transfer_item);
	ClassDB::bind_method(D_METHOD("request_chat_token"), &BlaziumGames::request_chat_token);
	ClassDB::bind_method(D_METHOD("send_action", "action_id", "params_json"), &BlaziumGames::send_action);
	ClassDB::bind_method(D_METHOD("start_game", "params_json"), &BlaziumGames::start_game);
	ClassDB::bind_method(D_METHOD("set_ready", "ready"), &BlaziumGames::set_ready);
	ClassDB::bind_method(D_METHOD("kick", "peer_id"), &BlaziumGames::kick);
	ClassDB::bind_method(D_METHOD("send_chat", "message"), &BlaziumGames::send_chat);
	ClassDB::bind_method(D_METHOD("get_lobby_data", "lobby_id"), &BlaziumGames::get_lobby_data);
	ClassDB::bind_static_method("BlaziumGames", D_METHOD("redact", "text"), &BlaziumGames::redact);
	ClassDB::bind_method(D_METHOD("poll"), &BlaziumGames::poll);

	ADD_SIGNAL(MethodInfo("connection_changed", PropertyInfo(Variant::BOOL, "connected")));
	ADD_SIGNAL(MethodInfo("user_changed", PropertyInfo(Variant::BOOL, "logged_on")));
	ADD_SIGNAL(MethodInfo("web_lobby_event", PropertyInfo(Variant::STRING, "event"), PropertyInfo(Variant::DICTIONARY, "data")));
	ADD_SIGNAL(MethodInfo("web_call_finished", PropertyInfo(Variant::STRING, "method"), PropertyInfo(Variant::DICTIONARY, "result")));
	ADD_SIGNAL(MethodInfo("bug_report_finished", PropertyInfo(Variant::DICTIONARY, "result")));
	ADD_SIGNAL(MethodInfo("saved_bug_report_finished", PropertyInfo(Variant::DICTIONARY, "result")));
}

Dictionary BlaziumGames::_refused(const String &p_error) const {
	Dictionary out;
	out["ok"] = false;
	out["error"] = p_error;
	out["code"] = p_error == "library too old" ? "library_too_old" : "library_not_loaded";
	return out;
}

String BlaziumGames::_result_name(int p_code) const {
	switch (p_code) {
		case 0:
			return "OK";
		case 2:
			return "NoHost";
		case 3:
			return "VersionMismatch";
		case 4:
			return "NoConfig";
		case 5:
			return "InvalidConfig";
		case 6:
			return "NotLoggedOn";
		case 7:
			return "UnknownGame";
		case 8:
			return "NotOwned";
		default:
			return "FailedGeneric";
	}
}

Dictionary BlaziumGames::_json_copy(const char *p_text) const {
	if (p_text == nullptr) {
		return _refused("library too old");
	}
	const String copied = String::utf8(p_text);
	Variant parsed = JSON::parse_string(copied);
	if (parsed.get_type() == Variant::DICTIONARY) {
		return parsed;
	}
	Dictionary out;
	out["ok"] = false;
	out["text"] = redact(copied);
	return out;
}

bool BlaziumGames::_ensure_symbol(const char *p_name, Dictionary &r_error) {
	if (!is_library_loaded()) {
		r_error = _refused("library not loaded");
		return false;
	}
	if (!loader.has_symbol(p_name)) {
		r_error = _refused("library too old");
		return false;
	}
	return true;
}

String BlaziumGames::redact(const String &p_text) {
	const CharString utf8 = p_text.utf8();
	std::string raw(utf8.get_data(), utf8.length());
	raw = blazium_redact_log(raw);
	return String::utf8(raw.c_str(), (int)raw.size());
}

bool BlaziumGames::is_library_loaded() {
	if (BlaziumGamesWeb::active()) {
		return BlaziumGamesWeb::host_present();
	}
	return loader.try_load();
}

PackedStringArray BlaziumGames::symbol_names() const {
	PackedStringArray names;
	const int count = BlaziumGamesLoader::symbol_count();
	const char *const *list = BlaziumGamesLoader::symbol_names();
	for (int i = 0; i < count; i++) {
		names.push_back(String::utf8(list[i]));
	}
	return names;
}

Dictionary BlaziumGames::probe_symbols() {
	Dictionary out;
	const bool loaded = is_library_loaded();
	const int count = BlaziumGamesLoader::symbol_count();
	const char *const *list = BlaziumGamesLoader::symbol_names();
	for (int i = 0; i < count; i++) {
		if (!loaded) {
			out[String::utf8(list[i])] = String("library not loaded");
		} else if (!loader.has_symbol(list[i])) {
			out[String::utf8(list[i])] = String("library too old");
		} else {
			out[String::utf8(list[i])] = String("present");
		}
	}
	return out;
}

void BlaziumGames::frame() {
	_poll_bug();
	_poll_web();
	_poll_analytics();
	if (is_ready()) {
		poll();
	}
}

void BlaziumGames::_hook_frame() {
	if (frame_hooked) {
		return;
	}
	if (SceneTree *tree = SceneTree::get_singleton()) {
		tree->connect("process_frame", callable_mp_static(&bg_frame));
		frame_hooked = true;
	}
}

void BlaziumGames::poll() {
	_poll_bug();
	if (BlaziumGamesWeb::active()) {
		_poll_web();
		return;
	}
	blazium_connect_pump();
	if (!is_ready()) {
		return;
	}
	BgVoid fn = loader.get<BgVoid>("BlaziumAPI_RunCallbacks");
	if (fn) {
		_hold_library_bugs();
		fn();
	}
}

static bool bg_keeps_bugs() {
	return bool(ProjectSettings::get_singleton()->get_setting("blazium_games/keep_unsent_bug_reports", false));
}

// The library sends the reports that it kept by itself. Its callbacks start a thread for that, which goes on after
// them and while the library shuts down. Before each report it asks if they are held. It does not know that a
// session is restricted, and the session can change while the game runs. An older library cannot hold them.
void BlaziumGames::_hold_library_bugs() {
	const BgHold fn = loader.get<BgHold>("BlaziumAPI_HoldSavedBugReports");
	if (!fn) {
		return;
	}
	const int hold = TelemetryConsent::is_restricted_session() ? 1 : 0;
	if (hold == library_holds_bugs) {
		return;
	}
	library_holds_bugs = hold;
	fn(hold);
}

// The library deletes its reports only while it runs without a launcher, and says when it did.
void BlaziumGames::_clear_library_bugs() {
	const BgStr0 fn = loader.get<BgStr0>("BlaziumAPI_ClearSavedBugReports");
	if (fn && bool(_json_copy(fn()).get("ok", false))) {
		BlaziumGamesSavedBugs::set_library_clear_due(false);
	}
}

String BlaziumGames::init() {
	if (BlaziumGamesWeb::active()) {
		// The page answers later. That it is there is enough to start.
		if (!bool(web_call("lifecycle.ready")["ok"])) {
			return "NoHost";
		}
		client_ready = true;
		_ask_web_player();
		return "OK";
	}
	if (client_ready || server_ready) {
		return "FailedGeneric";
	}
	if (!is_library_loaded()) {
		return "FailedGeneric";
	}
	BgInit fn = loader.get<BgInit>("BlaziumAPI_InitFlat");
	if (!fn) {
		return "FailedGeneric";
	}
	library_holds_bugs = -1;
	_hold_library_bugs();
	BlaziumErrMsg err{};
	const int code = (int)fn(&err);
	if (code != 0) {
		return _result_name(code);
	}
	client_ready = true;
	// The launcher takes the picture of a bug report only from this folder or the temporary one, and checks
	// both itself. An older library has no such function.
	if (BgStr1 folder = loader.get<BgStr1>("BlaziumAPI_SetUserDir")) {
		folder(OS::get_singleton()->get_user_data_dir().utf8().get_data());
	}
	// Before the library can send a report that an earlier version of the game kept, or that was to be deleted while
	// the library did not run.
	if (!bg_keeps_bugs() || BlaziumGamesSavedBugs::is_library_clear_due()) {
		_clear_library_bugs();
	}
	BgConn conn = loader.get<BgConn>("BlaziumAPI_SetConnectionCallback");
	BgConn user = loader.get<BgConn>("BlaziumAPI_SetUserChangedCallback");
	if (conn) {
		conn(&bg_on_connection);
	}
	if (user) {
		user(&bg_on_user);
	}
	_hook_frame();
	// Before the library can send anything it kept from an earlier run.
	_poll_analytics();
	return "OK";
}

String BlaziumGames::init_server(int p_port, const String &p_version) {
	if (BlaziumGamesWeb::active()) {
		return "NotSupported";
	}
	if (client_ready || server_ready) {
		return "FailedGeneric";
	}
	if (!is_library_loaded()) {
		return "FailedGeneric";
	}
	BgInitServer fn = loader.get<BgInitServer>("BlaziumGameServer_InitFlat");
	if (!fn) {
		return "FailedGeneric";
	}
	library_holds_bugs = -1;
	BlaziumErrMsg err{};
	const CharString version = p_version.utf8();
	const int code = (int)fn((uint16_t)p_port, version.get_data(), &err);
	if (code != 0) {
		return _result_name(code);
	}
	server_ready = true;
	_hook_frame();
	return "OK";
}

void BlaziumGames::shutdown() {
	if (BlaziumGamesWeb::active()) {
		if (client_ready) {
			web_call("lifecycle.gameplayStop");
		}
		_forget_web();
		client_ready = false;
		server_ready = false;
		return;
	}
	if (client_ready || server_ready) {
		if (!server_ready) {
			_hold_library_bugs();
		}
		// The library sends what is queued when it closes.
		next_consent_check = 0;
		_poll_analytics();
		if (server_ready) {
			if (BgVoid fn = loader.get<BgVoid>("BlaziumGameServer_Shutdown")) {
				fn();
			}
		} else if (BgVoid fn = loader.get<BgVoid>("BlaziumAPI_Shutdown")) {
			fn();
		}
	}
	_forget_web();
	client_ready = false;
	server_ready = false;
	consent_sent = -1;
	next_consent_check = 0;
	// A report that is still being sent needs the frame to be finished.
	if (frame_hooked && !bug_pending) {
		if (SceneTree *tree = SceneTree::get_singleton()) {
			tree->disconnect("process_frame", callable_mp_static(&bg_frame));
		}
		frame_hooked = false;
	}
	loader.unload();
}

bool BlaziumGames::logged_on() {
	if (BlaziumGamesWeb::active()) {
		return bool(_web_player_field("signed_in", false));
	}
	if (!client_ready) {
		return false;
	}
	BgInt fn = loader.get<BgInt>("BlaziumAPI_IBlaziumUser_BLoggedOn");
	return fn && fn() != 0;
}

static String bg_user_string(BlaziumGamesLoader &p_loader, bool p_ready, const char *p_name) {
	if (!p_ready) {
		return String();
	}
	using Fn = const char *(BG_CALL *)();
	Fn fn = p_loader.get<Fn>(p_name);
	if (!fn) {
		return String();
	}
	const char *text = fn();
	return text ? String::utf8(text) : String();
}

String BlaziumGames::user_uid() {
	if (BlaziumGamesWeb::active()) {
		return _web_player_field("user_id", String());
	}
	return bg_user_string(loader, client_ready, "BlaziumAPI_IBlaziumUser_GetUserUid");
}
String BlaziumGames::display_name() {
	if (BlaziumGamesWeb::active()) {
		return _web_player_field("display_name", String());
	}
	return bg_user_string(loader, client_ready, "BlaziumAPI_IBlaziumUser_GetDisplayName");
}
String BlaziumGames::avatar_url() {
	if (BlaziumGamesWeb::active()) {
		return _web_player_field("avatar_url", String());
	}
	return bg_user_string(loader, client_ready, "BlaziumAPI_IBlaziumUser_GetAvatarUrl");
}
String BlaziumGames::username() {
	if (BlaziumGamesWeb::active()) {
		return _web_player_field("username", String());
	}
	return bg_user_string(loader, client_ready, "BlaziumAPI_IBlaziumUser_GetUsername");
}
String BlaziumGames::game_uid() {
	if (BlaziumGamesWeb::active()) {
		return _web_player_field("game_uid", String());
	}
	return bg_user_string(loader, client_ready, "BlaziumAPI_IBlaziumUser_GetGameUid");
}

static Dictionary bg_str1(BlaziumGamesLoader &p_loader, bool p_ready, const char *p_symbol, const String &p_arg) {
	Dictionary missing;
	missing["ok"] = false;
	missing["error"] = p_ready ? String("library too old") : String("library not loaded");
	missing["code"] = p_ready ? String("library_too_old") : String("library_not_loaded");
	if (!p_ready) {
		return missing;
	}
	BgStr1 fn = p_loader.get<BgStr1>(p_symbol);
	if (!fn) {
		return missing;
	}
	const CharString arg = p_arg.utf8();
	const char *text = fn(arg.get_data());
	if (!text) {
		return missing;
	}
	const String copied = String::utf8(text);
	Variant parsed = JSON::parse_string(copied);
	if (parsed.get_type() == Variant::DICTIONARY) {
		return parsed;
	}
	Dictionary out;
	out["ok"] = true;
	out["text"] = BlaziumGames::redact(copied);
	return out;
}

Dictionary BlaziumGames::request_token(const String &p_audience) {
	if (BlaziumGamesWeb::active()) {
		return BlaziumGamesWeb::request_token(p_audience);
	}
	if (!is_library_loaded()) {
		Dictionary body;
		body["audience"] = p_audience;
		return blazium_connect_token_answer(blazium_connect_api("POST", String("/private/games/") + blazium_connect_game_uid() + "/tokens", JSON::stringify(body)));
	}
	return bg_str1(loader, client_ready, "BlaziumAPI_RequestToken", p_audience);
}

void BlaziumGames::forget_tokens() {
	if (BlaziumGamesWeb::active()) {
		return;
	}
	if (!client_ready) {
		return;
	}
	if (BgVoid fn = loader.get<BgVoid>("BlaziumAPI_ForgetTokens")) {
		fn();
	}
}

Dictionary BlaziumGames::start_login(const String &p_game_uid) {
	if (BlaziumGamesWeb::active()) {
		return web_call("auth.promptSignIn");
	}
	if (!is_library_loaded()) {
		return blazium_connect_start(p_game_uid);
	}
	if (!client_ready) {
		return _refused("library not loaded");
	}
	BgStr0 fn = loader.get<BgStr0>("BlaziumAPI_StartLogin");
	if (!fn) {
		return _refused("library too old");
	}
	return _json_copy(fn());
}

Dictionary BlaziumGames::login_state() {
	if (BlaziumGamesWeb::active()) {
		return web_ask("auth.getState");
	}
	if (!is_library_loaded()) {
		return blazium_connect_state();
	}
	if (!client_ready) {
		return _refused("library not loaded");
	}
	BgStr0 fn = loader.get<BgStr0>("BlaziumAPI_LoginState");
	if (!fn) {
		return _refused("library too old");
	}
	return _json_copy(fn());
}

Dictionary BlaziumGames::cancel_login() {
	if (BlaziumGamesWeb::active()) {
		return BlaziumGamesWeb::refused("NOT_SUPPORTED");
	}
	if (!is_library_loaded()) {
		return blazium_connect_cancel();
	}
	if (!client_ready) {
		return _refused("library not loaded");
	}
	BgStr0 fn = loader.get<BgStr0>("BlaziumAPI_CancelLogin");
	if (!fn) {
		return _refused("library too old");
	}
	return _json_copy(fn());
}

Dictionary BlaziumGames::logout() {
	if (BlaziumGamesWeb::active()) {
		return web_call("auth.logout");
	}
	if (!is_library_loaded()) {
		return blazium_connect_logout();
	}
	if (!client_ready) {
		return _refused("library not loaded");
	}
	BgStr0 fn = loader.get<BgStr0>("BlaziumAPI_Logout");
	if (!fn) {
		return _refused("library too old");
	}
	return _json_copy(fn());
}

String BlaziumGames::export_session() {
	if (BlaziumGamesWeb::active()) {
		return String();
	}
	if (!is_library_loaded()) {
		return blazium_connect_export();
	}
	if (!client_ready) {
		return String();
	}
	BgStr0 fn = loader.get<BgStr0>("BlaziumAPI_ExportSession");
	if (!fn) {
		return String();
	}
	const char *text = fn();
	return text ? String::utf8(text) : String();
}

Dictionary BlaziumGames::restore_session(const String &p_token, const String &p_game_uid) {
	if (BlaziumGamesWeb::active()) {
		(void)p_token;
		return web_ask("auth.getState");
	}
	if (!is_library_loaded()) {
		return blazium_connect_restore(p_token, p_game_uid);
	}
	return bg_str1(loader, client_ready, "BlaziumAPI_RestoreSession", p_token);
}

Dictionary BlaziumGames::create_lobby(const String &p_type) {
	if (BlaziumGamesWeb::active()) {
		// The browser uses the lobby type configured for the game.
		return web_call("lobby.create");
	}
	return bg_str1(loader, client_ready, "BlaziumAPI_CreateLobby", p_type);
}
Dictionary BlaziumGames::join_lobby(const String &p_lobby_id) {
	if (BlaziumGamesWeb::active()) {
		Dictionary params;
		params["lobby_id"] = p_lobby_id;
		return web_call("lobby.join", JSON::stringify(params));
	}
	return bg_str1(loader, client_ready, "BlaziumAPI_JoinLobby", p_lobby_id);
}
Dictionary BlaziumGames::lobby_status(const String &p_lobby_id) {
	if (BlaziumGamesWeb::active()) {
		Dictionary params;
		params["lobby_id"] = p_lobby_id;
		return web_ask("lobby.config", JSON::stringify(params));
	}
	return bg_str1(loader, client_ready, "BlaziumAPI_LobbyStatus", p_lobby_id);
}
Dictionary BlaziumGames::fetch_ice(const String &p_session_id) {
	if (BlaziumGamesWeb::active()) {
		Dictionary params;
		params["session_id"] = p_session_id;
		return web_ask("lobby.iceServers", JSON::stringify(params));
	}
	return bg_str1(loader, client_ready, "BlaziumAPI_FetchIce", p_session_id);
}
Dictionary BlaziumGames::lobby_seat() {
	if (BlaziumGamesWeb::active()) {
		return web_ask("lobby.config");
	}
	if (!client_ready) {
		return _refused("library not loaded");
	}
	BgStr0 fn = loader.get<BgStr0>("BlaziumAPI_LobbySeat");
	if (!fn) {
		return _refused("library too old");
	}
	return _json_copy(fn());
}
Dictionary BlaziumGames::leave_lobby() {
	if (BlaziumGamesWeb::active()) {
		return web_call("lobby.forget");
	}
	if (!client_ready) {
		return _refused("library not loaded");
	}
	BgStr0 fn = loader.get<BgStr0>("BlaziumAPI_LeaveLobby");
	if (!fn) {
		return _refused("library too old");
	}
	return _json_copy(fn());
}

static constexpr uint64_t BUG_LOG_BYTES = 512 * 1024;
static constexpr uint64_t BUG_PICTURE_BYTES = 32 * 1024 * 1024;
// The limit for a guest report and for the play page.
static constexpr uint64_t BUG_PUBLIC_PICTURE_BYTES = 2 * 1024 * 1024;
static const char *const BUG_KEPT_PICTURE = "a report that waits on this device keeps a picture of up to 2 MiB";
static const char *const BUG_RESTRICTED = "a restricted session keeps no reports";

PackedByteArray BlaziumGames::read_screenshot(const String &p_path, uint64_t p_most, String &r_type, String &r_reason) {
	r_type = String();
	r_reason = String();
	Error error = OK;
	Ref<FileAccess> file = FileAccess::open(p_path, FileAccess::READ, &error);
	if (file.is_null() || error != OK) {
		r_reason = "the file could not be read";
		return PackedByteArray();
	}
	if (file->get_length() > p_most) {
		r_reason = vformat("the file is larger than %d MiB", p_most / (1024 * 1024));
		return PackedByteArray();
	}
	const uint64_t size = file->get_length();
	PackedByteArray bytes;
	bytes.resize(size);
	if (file->get_buffer(bytes.ptrw(), size) != size) {
		r_reason = "the file could not be read";
		return PackedByteArray();
	}
	const uint8_t *head = bytes.ptr();
	if (size >= 8 && memcmp(head, "\x89PNG\r\n\x1a\n", 8) == 0) {
		r_type = "png";
	} else if (size >= 3 && memcmp(head, "\xff\xd8\xff", 3) == 0) {
		r_type = "jpeg";
	} else if (size >= 12 && memcmp(head, "RIFF", 4) == 0 && memcmp(head + 8, "WEBP", 4) == 0) {
		r_type = "webp";
	} else {
		r_reason = "the file is not a PNG, JPEG or WebP";
		return PackedByteArray();
	}
	return bytes;
}

PackedByteArray BlaziumGames::bug_form(const String &p_boundary, const Dictionary &p_fields, const PackedByteArray &p_picture, const String &p_type) {
	PackedByteArray body;
	const auto add = [&body](const String &p_text) {
		body.append_array(p_text.to_utf8_buffer());
	};
	const Array names = p_fields.keys();
	for (int i = 0; i < names.size(); i++) {
		const String value = p_fields[names[i]];
		if (!value.is_empty()) {
			add("--" + p_boundary + "\r\nContent-Disposition: form-data; name=\"" + String(names[i]) + "\"\r\n\r\n" + value + "\r\n");
		}
	}
	if (!p_picture.is_empty()) {
		add("--" + p_boundary + "\r\nContent-Disposition: form-data; name=\"screenshot\"; filename=\"screenshot." + p_type + "\"\r\nContent-Type: image/" + p_type + "\r\n\r\n");
		body.append_array(p_picture);
		add("\r\n");
	}
	add("--" + p_boundary + "--\r\n");
	return body;
}

// The end of a log is what explains a bug, so the start is cut at a line.
static String bug_log(const String &p_log) {
	const PackedByteArray bytes = BlaziumGames::redact(p_log).to_utf8_buffer();
	if ((uint64_t)bytes.size() <= BUG_LOG_BYTES) {
		return String::utf8((const char *)bytes.ptr(), bytes.size());
	}
	int at = bytes.size() - BUG_LOG_BYTES;
	while (at < bytes.size() && bytes[at] != '\n') {
		at++;
	}
	at++;
	return at < bytes.size() ? String::utf8((const char *)bytes.ptr() + at, bytes.size() - at) : String();
}

void BlaziumGames::_bug_thread(void *p_upload) {
	BugUpload *upload = static_cast<BugUpload *>(p_upload);
	const BugSender send = upload->send != nullptr ? upload->send : &blazium_connect_upload;
	upload->result = send(upload->path, upload->headers, upload->body, 120000, upload->cancel);
	upload->done.set();
}

void BlaziumGames::_poll_bug() {
	if (!bug_pending) {
		return;
	}
	if (bug_call != 0) {
		Dictionary reply;
		if (BlaziumGamesWeb::take_reply(bug_call, reply)) {
			const Variant data = reply.get("data", Variant());
			if (data.get_type() == Variant::DICTIONARY && Dictionary(data).has("bug_uid")) {
				reply["bug_uid"] = Dictionary(data)["bug_uid"];
			}
			_finish_bug(reply);
		} else if (OS::get_singleton()->get_ticks_msec() > bug_call_deadline) {
			_finish_bug(BlaziumGamesWeb::refused("TIMEOUT"));
		}
		return;
	}
	if (bug_upload.done.is_set()) {
		if (bug_upload.thread.is_started()) {
			bug_upload.thread.wait_to_finish();
		}
		bug_upload.body = PackedByteArray();
		_finish_bug(bug_upload.result);
	}
}

// No answer, or a fault of the service. The same key makes a second try safe.
static bool bg_bug_unanswered(const Dictionary &p_result) {
	const int status = p_result.get("status", 0);
	return !bool(p_result.get("ok", false)) && (status == 0 || status >= 500);
}

void BlaziumGames::_finish_bug(Dictionary p_result) {
	String not_saved;
	String not_saved_code;
	bool saved = false;
	if (bool(p_result.get("ok", false))) {
		BlaziumGamesSavedBugs::remove(bug_to_keep.key); // It may have waited from an earlier try.
		bug_id = String();
		saved_due = true;
	} else if (!bug_to_keep.key.is_empty() && bg_bug_unanswered(p_result) && !TelemetryConsent::is_restricted_session()) {
		not_saved = BlaziumGamesSavedBugs::save(bug_to_keep, not_saved_code);
		saved = not_saved.is_empty();
		if (saved && bug_missing.is_empty()) {
			bug_missing = bug_keep_missing;
		}
	} else if (bg_keeps_bugs() && TelemetryConsent::is_restricted_session() && bg_bug_unanswered(p_result)) {
		not_saved = BUG_RESTRICTED;
		not_saved_code = "restricted";
	}
	bug_to_keep = BlaziumGamesBug();
	bug_keep_missing = String();
	bug_pending = false;
	bug_call = 0;
	p_result["pending"] = false;
	p_result["screenshot_missing"] = bug_missing;
	p_result["saved"] = saved;
	p_result["not_saved"] = not_saved;
	p_result["not_saved_code"] = not_saved_code;
	emit_signal(SNAME("bug_report_finished"), p_result);
}

void BlaziumGames::_emit_bug(const Dictionary &p_result) {
	emit_signal(SNAME("bug_report_finished"), p_result);
}

Dictionary BlaziumGames::_bug_started() {
	bug_pending = true;
	_hook_frame();
	Dictionary out;
	out["ok"] = true;
	out["pending"] = true;
	out["screenshot_missing"] = bug_missing;
	return out;
}

String BlaziumGames::_bug_report_id(const String &p_message, const String &p_build_id) {
	const String text = p_build_id + "\n" + p_message;
	if (bug_id.is_empty() || bug_id_text != text) {
		unsigned char random[16] = {};
		bug_id = OS::get_singleton()->get_entropy(random, sizeof(random)) == OK ? String::hex_encode_buffer(random, sizeof(random)) : String();
		bug_id_text = text;
	}
	return bug_id;
}

static Dictionary bg_analytics_config() {
	if (Engine::get_singleton()->has_singleton("Analytics")) {
		Object *object = Engine::get_singleton()->get_singleton_object("Analytics");
		if (object != nullptr && object->has_method("get_resolved_config")) {
			return object->call("get_resolved_config");
		}
	}
	return Dictionary();
}

static String bg_bug_game() {
	const String game = blazium_connect_game_uid();
	return game.is_empty() ? String(bg_analytics_config().get("app_id", String())) : game;
}

String BlaziumGames::bug_session(const Dictionary &p_analytics) {
	const bool agreed = bool(p_analytics.get("enabled", false)) && String(p_analytics.get("consent", String())) == "accepted";
	return agreed ? String(p_analytics.get("session_id", String())) : String();
}

String BlaziumGames::_bug_page_session() const {
	const String own = bug_session(bg_analytics_config());
	if (!own.is_empty()) {
		return own;
	}
	// The game sends its events through the page, so they have the session of the page.
	const bool told = web_analytics_used && consent_sent != -1 && (consent_sent & BlaziumGamesAnalytics::USAGE) != 0;
	const bool agreed = (BlaziumGamesAnalytics::allowed() & BlaziumGamesAnalytics::USAGE) != 0 && TelemetryConsent::get_category(TelemetryConsent::CATEGORY_USAGE) == TelemetryConsent::STATE_ACCEPTED;
	return told && agreed ? BlaziumGamesWeb::session_id() : String();
}

Dictionary BlaziumGames::report_bug(const String &p_message, const String &p_client_version, const String &p_os, const String &p_arch, const String &p_log, const String &p_build_id, const String &p_screenshot_path) {
	if (bug_pending) {
		Dictionary busy = _refused("the last report is still being sent");
		busy["code"] = "busy";
		return busy;
	}
	bug_missing = String();
	const String log = bug_log(p_log);
	if (BlaziumGamesWeb::active()) {
		Dictionary params;
		params["message"] = p_message;
		params["client_version"] = p_client_version;
		params["os"] = p_os;
		params["arch"] = p_arch;
		params["log"] = log;
		params["engine"] = "blazium";
		params["build_id"] = p_build_id;
		const String report_id = _bug_report_id(p_message, p_build_id);
		if (!report_id.is_empty()) {
			params["report_id"] = report_id;
		}
		const String session = _bug_page_session();
		if (!session.is_empty()) {
			params["session_id"] = session;
		}
		if (!p_screenshot_path.is_empty()) {
			String type;
			const PackedByteArray picture = read_screenshot(p_screenshot_path, BUG_PUBLIC_PICTURE_BYTES, type, bug_missing);
			if (!type.is_empty()) {
				params["screenshot"] = "data:image/" + type + ";base64," + CryptoCore::b64_encode_str(picture.ptr(), picture.size());
			}
		}
		bug_call = BlaziumGamesWeb::start_call("bugs.report", JSON::stringify(params));
		if (bug_call == 0) {
			return BlaziumGamesWeb::refused("NO_HOST");
		}
		bug_call_deadline = OS::get_singleton()->get_ticks_msec() + 120000;
		return _bug_started();
	}
	if (is_library_loaded()) {
		if (!client_ready) {
			return _refused("library not loaded");
		}
		if (!p_screenshot_path.is_empty()) {
			String type;
			read_screenshot(p_screenshot_path, BUG_PICTURE_BYTES, type, bug_missing);
		}
		using Full = const char *(BG_CALL *)(const char *, const char *, const char *, const char *, const char *, const char *, const char *);
		using Short = const char *(BG_CALL *)(const char *, const char *, const char *, const char *, const char *);
		const CharString a = p_message.utf8();
		const CharString b = p_client_version.utf8();
		const CharString c = p_os.utf8();
		const CharString d = p_arch.utf8();
		const CharString e = log.utf8();
		CharString picture;
		Dictionary result;
		if (Full full = loader.get<Full>("BlaziumAPI_ReportInGameBug")) {
			const CharString f = p_build_id.utf8();
			if (bug_missing.is_empty() && !p_screenshot_path.is_empty()) {
				picture = ProjectSettings::get_singleton()->globalize_path(p_screenshot_path).utf8();
			}
			result = _json_copy(full(a.get_data(), b.get_data(), c.get_data(), d.get_data(), e.get_data(), f.get_data(), picture.get_data()));
		} else if (Short brief = loader.get<Short>("BlaziumAPI_ReportBug")) {
			if (!p_screenshot_path.is_empty()) {
				bug_missing = "this library cannot send a picture";
			}
			result = _json_copy(brief(a.get_data(), b.get_data(), c.get_data(), d.get_data(), e.get_data()));
		} else {
			return _refused("library too old");
		}
		// The launcher has the last word on the picture, so its reason stays.
		if (!bug_missing.is_empty() || !result.has("screenshot_missing")) {
			result["screenshot_missing"] = bug_missing;
		}
		bool saved = false;
		String not_saved;
		String not_saved_code;
		if (bg_keeps_bugs() && !bool(result.get("ok", false)) && String(result.get("code", String())) == "service_unavailable") {
			// The library sends it later by itself. It keeps nothing for a game that the launcher started.
			if (TelemetryConsent::is_restricted_session()) {
				not_saved = BUG_RESTRICTED;
				not_saved_code = "restricted";
			} else if (Full keep = loader.get<Full>("BlaziumAPI_SaveBugReport")) {
				const CharString f = p_build_id.utf8();
				const Dictionary kept = _json_copy(keep(a.get_data(), b.get_data(), c.get_data(), d.get_data(), e.get_data(), f.get_data(), picture.get_data()));
				saved = bool(kept.get("ok", false));
				if (!saved) {
					not_saved = kept.get("error", "the report could not be written");
					not_saved_code = kept.get("code", "not_saved");
				} else if (picture.length() > 0 && !bool(kept.get("screenshot_saved", false))) {
					result["screenshot_missing"] = BUG_KEPT_PICTURE;
				}
			} else {
				not_saved = "this library cannot keep a report";
				not_saved_code = "library_too_old";
			}
		}
		result["saved"] = saved;
		result["not_saved"] = not_saved;
		result["not_saved_code"] = not_saved_code;
		result["pending"] = false;
		callable_mp(this, &BlaziumGames::_emit_bug).call_deferred(result.duplicate());
		return result;
	}

	// No library: the engine sends the report itself. A signed-in player reports as themselves, anybody
	// else as a guest, which the service takes with the game's app id and a build id it knows.
	const Dictionary analytics = bg_analytics_config();
	const String game = bg_bug_game();
	String build = p_build_id;
	if (build.is_empty()) {
		build = analytics.get("build_id", String());
	}
	const String jwt = blazium_connect_jwt();
	if (game.is_empty() || (jwt.is_empty() && build.is_empty())) {
		Dictionary missing = _refused("set blazium/game/game_uid and a build id, or sign in, before this call");
		missing["code"] = "not_configured";
		return missing;
	}
	BlaziumGamesBug bug;
	bug.game = game;
	bug.build = build;
	bug.owner = blazium_connect_owner();
	// The same text of somebody else is another report.
	bug.key = _bug_report_id(p_message, build + "\n" + bug.owner);
	if (bug.key.is_empty()) {
		return _refused("no random numbers");
	}
	bug.fields["message"] = p_message;
	bug.fields["client_version"] = p_client_version;
	bug.fields["os"] = p_os.is_empty() ? OS::get_singleton()->get_name() : p_os;
	bug.fields["arch"] = p_arch.is_empty() ? Engine::get_singleton()->get_architecture_name() : p_arch;
	bug.fields["log"] = log;
	if (!p_screenshot_path.is_empty()) {
		bug.picture = read_screenshot(p_screenshot_path, jwt.is_empty() ? BUG_PUBLIC_PICTURE_BYTES : BUG_PICTURE_BYTES, bug.picture_type, bug_missing);
	}
	if (!_fill_bug_upload(bug_upload, bug, jwt, bug_session(analytics))) {
		Dictionary invalid = _refused("the game id, build id or token has a character that is not allowed");
		invalid["code"] = "bad_request";
		return invalid;
	}
	bug_to_keep = BlaziumGamesBug();
	bug_keep_missing = String();
	if (bg_keeps_bugs() && !TelemetryConsent::is_restricted_session()) {
		if ((uint64_t)bug.picture.size() > BlaziumGamesSavedBugs::PICTURE_BYTES) {
			bug.picture = PackedByteArray();
			bug_keep_missing = BUG_KEPT_PICTURE;
		}
		bug_to_keep = bug;
	}
	_start_bug_upload(bug_upload);
	return _bug_started();
}

// Returns false when a value cannot be a header line.
bool BlaziumGames::_fill_bug_upload(BugUpload &r_upload, const BlaziumGamesBug &p_bug, const String &p_jwt, const String &p_session) {
	for (const String &value : { p_bug.game, p_bug.build, p_jwt }) {
		for (int i = 0; i < value.length(); i++) {
			if (value[i] <= 32 || value[i] >= 127) {
				return false;
			}
		}
	}
	Dictionary fields = p_bug.fields.duplicate();
	if (!p_session.is_empty()) {
		fields["session_id"] = p_session;
	}
	// The key is random, and nothing in a report can hold this hash of it by chance.
	const String boundary = "blazium-" + ("boundary" + p_bug.key).sha256_text().left(32);
	r_upload.body = bug_form(boundary, fields, p_bug.picture, p_bug.picture_type);
	r_upload.headers.clear();
	r_upload.headers.push_back("Content-Type: multipart/form-data; boundary=" + boundary);
	r_upload.headers.push_back("X-App-Id: " + p_bug.game);
	r_upload.headers.push_back("Idempotency-Key: " + p_bug.key);
	if (!p_bug.build.is_empty()) {
		r_upload.headers.push_back("X-Build-Id: " + p_bug.build);
	}
	if (p_jwt.is_empty()) {
		r_upload.path = "/public/bugs";
	} else {
		r_upload.path = "/games/" + p_bug.game + "/bugs";
		r_upload.headers.push_back("Authorization: Bearer " + p_jwt);
	}
	return true;
}

void BlaziumGames::_start_bug_upload(BugUpload &r_upload) {
	r_upload.done.clear();
	r_upload.cancel.clear();
	r_upload.result = Dictionary();
#ifdef THREADS_ENABLED
	r_upload.thread.start(&BlaziumGames::_bug_thread, &r_upload);
#else
	_bug_thread(&r_upload);
#endif
}

void BlaziumGames::idle() {
	const Engine *engine = Engine::get_singleton();
	if (singleton != nullptr && !engine->is_editor_hint() && !engine->is_project_manager_hint()) {
		singleton->_poll_saved_bugs();
	}
}

bool BlaziumGames::is_saved_bug_pending() const {
	return saved_sending || saved_due || (!saved_queue.is_empty() && !TelemetryConsent::is_restricted_session());
}

void BlaziumGames::_poll_saved_bugs() {
	if (BlaziumGamesWeb::active()) {
		saved_due = false;
		return;
	}
	if (saved_sending) {
		if (!saved_upload.done.is_set()) {
			if (TelemetryConsent::is_restricted_session()) {
				saved_upload.cancel.set();
			}
			return;
		}
		if (saved_upload.thread.is_started()) {
			saved_upload.thread.wait_to_finish();
		}
		saved_sending = false;
		saved_upload.body = PackedByteArray();
		Dictionary result = saved_upload.result;
		const int status = result.get("status", 0);
		if (bg_bug_unanswered(result) || status == 401 || status == 429) {
			if (status != 401) {
				saved_queue.clear(); // The next start may do better.
			}
			return;
		}
		BlaziumGamesSavedBugs::remove(saved_key);
		if (bug_id == saved_key && !bug_pending) {
			bug_id = String();
		}
		result["report_id"] = saved_key;
		emit_signal(SNAME("saved_bug_report_finished"), result);
		return;
	}
	const String jwt = blazium_connect_jwt();
	if (jwt != saved_jwt) {
		saved_jwt = jwt;
		saved_due = saved_due || !jwt.is_empty();
	}
	// One at a time, and a new report goes first.
	if (bug_pending) {
		return;
	}
	if (saved_due) {
		saved_due = false;
		if (bg_keeps_bugs()) {
			saved_queue = BlaziumGamesSavedBugs::keys();
		} else {
			BlaziumGamesSavedBugs::clear(); // The game no longer keeps reports.
		}
	}
	// What waits can be from another player of this device, so a restricted session leaves it where it is.
	if (saved_queue.is_empty() || TelemetryConsent::is_restricted_session()) {
		return;
	}
	saved_key = saved_queue[0];
	saved_queue.remove_at(0);
	BlaziumGamesBug bug;
	if (!BlaziumGamesSavedBugs::read(saved_key, bug)) {
		BlaziumGamesSavedBugs::remove(saved_key);
		return;
	}
	// A player's report goes out only for that player, and a guest's never names one.
	if (bug.game != bg_bug_game() || (!bug.owner.is_empty() && bug.owner != blazium_connect_owner())) {
		return;
	}
	if (!_fill_bug_upload(saved_upload, bug, bug.owner.is_empty() ? String() : jwt, String())) {
		BlaziumGamesSavedBugs::remove(saved_key);
		return;
	}
	saved_sending = true;
	_start_bug_upload(saved_upload);
}

int BlaziumGames::saved_bug_report_count() {
	if (BlaziumGamesWeb::active()) {
		return 0;
	}
	int count = BlaziumGamesSavedBugs::keys().size();
	if (client_ready) {
		if (BgStr0 fn = loader.get<BgStr0>("BlaziumAPI_SavedBugReports")) {
			count += int(_json_copy(fn()).get("waiting", 0));
		}
	}
	return count;
}

void BlaziumGames::clear_saved_bug_reports() {
	BlaziumGamesSavedBugs::clear();
	saved_queue.clear();
	if (saved_sending) {
		saved_upload.cancel.set();
	}
	// The report on its way is not kept either.
	bug_to_keep = BlaziumGamesBug();
	if (!BlaziumGamesWeb::active()) {
		// Stays until the library has done it, so that it is not lost when the game closes before.
		BlaziumGamesSavedBugs::set_library_clear_due(true);
		if (client_ready) {
			_clear_library_bugs();
		}
	}
}

static Dictionary bg_host_or_connect(BlaziumGames *p_self, bool p_ready, BlaziumGamesLoader &p_loader, const char *p_web, const String &p_params, const char *p_symbol, const String &p_http, const String &p_path, const String &p_body) {
	if (BlaziumGamesWeb::active()) {
		return p_self->web_ask(p_web, p_params);
	}
	if (!p_self->is_library_loaded()) {
		return blazium_connect_api(p_http, p_path, p_body);
	}
	if (!p_ready) {
		Dictionary missing;
		missing["ok"] = false;
		missing["code"] = "library_not_loaded";
		missing["error"] = "library not loaded";
		return missing;
	}
	BgStr0 fn = p_loader.get<BgStr0>(p_symbol);
	if (!fn) {
		Dictionary old;
		old["ok"] = false;
		old["code"] = "library_too_old";
		old["error"] = "library too old";
		return old;
	}
	const char *text = fn();
	if (!text) {
		Dictionary empty;
		empty["ok"] = false;
		empty["code"] = "library_too_old";
		empty["error"] = "library too old";
		return empty;
	}
	Variant parsed = JSON::parse_string(String::utf8(text));
	if (parsed.get_type() == Variant::DICTIONARY) {
		return parsed;
	}
	Dictionary out;
	out["ok"] = true;
	out["text"] = String::utf8(text);
	return out;
}

Dictionary BlaziumGames::bug_notices() {
	return bg_host_or_connect(this, client_ready, loader, "bugs.notices", "{}", "BlaziumAPI_BugNotices", "GET", String("/games/") + blazium_connect_game_uid() + "/bugs/notices", "");
}

Dictionary BlaziumGames::ack_bug_notices(const String &p_uids_json) {
	if (BlaziumGamesWeb::active()) {
		return web_call("bugs.ack", p_uids_json.is_empty() ? String("{}") : p_uids_json);
	}
	if (!is_library_loaded()) {
		return blazium_connect_api("POST", String("/games/") + blazium_connect_game_uid() + "/bugs/notices/ack", p_uids_json);
	}
	return bg_str1(loader, client_ready, "BlaziumAPI_AckBugNotices", p_uids_json);
}

Dictionary BlaziumGames::ownership() {
	return bg_host_or_connect(this, client_ready, loader, "player.ownership", "{}", "BlaziumAPI_Ownership", "GET", String("/private/games/") + blazium_connect_game_uid() + "/ownership", "");
}

Dictionary BlaziumGames::progress() {
	return bg_host_or_connect(this, client_ready, loader, "player.progress", "{}", "BlaziumAPI_Progress", "GET", String("/private/player/progress?game_id=") + blazium_connect_game_uid(), "");
}

Dictionary BlaziumGames::unlock_achievement(const String &p_slug) {
	Dictionary params;
	params["slug"] = p_slug;
	if (BlaziumGamesWeb::active()) {
		return web_call("player.achievement", JSON::stringify(params));
	}
	if (!is_library_loaded()) {
		params["game_id"] = blazium_connect_game_uid();
		params["kind"] = "achievement";
		return blazium_connect_api("POST", "/private/player/progress", JSON::stringify(params));
	}
	return bg_str1(loader, client_ready, "BlaziumAPI_UnlockAchievement", p_slug);
}

Dictionary BlaziumGames::set_stat(const String &p_slug, int64_t p_value) {
	Dictionary params;
	params["slug"] = p_slug;
	params["value"] = p_value;
	if (BlaziumGamesWeb::active()) {
		return web_call("player.stat", JSON::stringify(params));
	}
	if (!is_library_loaded()) {
		params["game_id"] = blazium_connect_game_uid();
		params["kind"] = "stat";
		return blazium_connect_api("POST", "/private/player/progress", JSON::stringify(params));
	}
	if (!client_ready) {
		return _refused("library not loaded");
	}
	using Fn = const char *(BG_CALL *)(const char *, int64_t);
	Fn fn = loader.get<Fn>("BlaziumAPI_SetStat");
	if (!fn) {
		return _refused("library too old");
	}
	const CharString slug = p_slug.utf8();
	return _json_copy(fn(slug.get_data(), p_value));
}

static Dictionary bg_str0(BlaziumGamesLoader &p_loader, bool p_ready, const char *p_symbol) {
	Dictionary missing;
	missing["ok"] = false;
	missing["error"] = p_ready ? String("library too old") : String("library not loaded");
	missing["code"] = p_ready ? String("library_too_old") : String("library_not_loaded");
	if (!p_ready) {
		return missing;
	}
	BgStr0 fn = p_loader.get<BgStr0>(p_symbol);
	if (!fn) {
		return missing;
	}
	const char *text = fn();
	if (!text) {
		return missing;
	}
	const String copied = String::utf8(text);
	Variant parsed = JSON::parse_string(copied);
	if (parsed.get_type() == Variant::DICTIONARY) {
		return parsed;
	}
	Dictionary out;
	out["ok"] = true;
	out["text"] = BlaziumGames::redact(copied);
	return out;
}

static Dictionary bg_str2(BlaziumGamesLoader &p_loader, bool p_ready, const char *p_symbol, const String &p_a, const String &p_b) {
	Dictionary missing;
	missing["ok"] = false;
	missing["error"] = p_ready ? String("library too old") : String("library not loaded");
	missing["code"] = p_ready ? String("library_too_old") : String("library_not_loaded");
	if (!p_ready) {
		return missing;
	}
	using Fn = const char *(BG_CALL *)(const char *, const char *);
	Fn fn = p_loader.get<Fn>(p_symbol);
	if (!fn) {
		return missing;
	}
	const CharString a = p_a.utf8();
	const CharString b = p_b.utf8();
	const char *text = fn(a.get_data(), b.get_data());
	if (!text) {
		return missing;
	}
	const String copied = String::utf8(text);
	Variant parsed = JSON::parse_string(copied);
	if (parsed.get_type() == Variant::DICTIONARY) {
		return parsed;
	}
	Dictionary out;
	out["ok"] = true;
	out["text"] = BlaziumGames::redact(copied);
	return out;
}

static Dictionary bg_str3(BlaziumGamesLoader &p_loader, bool p_ready, const char *p_symbol, const String &p_a, const String &p_b, const String &p_c) {
	Dictionary missing;
	missing["ok"] = false;
	missing["error"] = p_ready ? String("library too old") : String("library not loaded");
	missing["code"] = p_ready ? String("library_too_old") : String("library_not_loaded");
	if (!p_ready) {
		return missing;
	}
	using Fn = const char *(BG_CALL *)(const char *, const char *, const char *);
	Fn fn = p_loader.get<Fn>(p_symbol);
	if (!fn) {
		return missing;
	}
	const CharString a = p_a.utf8();
	const CharString b = p_b.utf8();
	const CharString c = p_c.utf8();
	const char *text = fn(a.get_data(), b.get_data(), c.get_data());
	if (!text) {
		return missing;
	}
	const String copied = String::utf8(text);
	Variant parsed = JSON::parse_string(copied);
	if (parsed.get_type() == Variant::DICTIONARY) {
		return parsed;
	}
	Dictionary out;
	out["ok"] = true;
	out["text"] = BlaziumGames::redact(copied);
	return out;
}

// How often a choice the player made elsewhere, such as in the engine's dialog, is looked for.
static constexpr uint64_t CONSENT_CHECK_MSEC = 500;
static constexpr uint64_t WEB_CALL_MSEC = 60000;
// An answer nobody asked for again is out of date after this time.
static constexpr uint64_t WEB_ANSWER_MSEC = 10000;
// How often the page is asked who is signed in, while the game keeps asking.
static constexpr uint64_t WEB_PLAYER_MSEC = 2000;

static Dictionary bg_bad_request(const String &p_error) {
	Dictionary out;
	out["ok"] = false;
	out["error"] = p_error;
	out["code"] = "bad_request";
	return out;
}

static Dictionary bg_consent_required() {
	Dictionary out;
	out["ok"] = true;
	out["queued"] = false;
	out["reason"] = "consent_required";
	return out;
}

bool BlaziumGames::_sync_consent() {
	const int allowed = BlaziumGamesAnalytics::allowed();
	if (allowed == consent_sent) {
		return true;
	}
	if (BlaziumGamesWeb::active()) {
		if (!BlaziumGamesAnalytics::web_version_has_analytics(BlaziumGamesWeb::host_version())) {
			return false;
		}
		// The page knows one choice. It answers later, and runs the calls in this order.
		Dictionary params;
		params["analytics"] = (allowed & BlaziumGamesAnalytics::USAGE) != 0;
		params["required"] = true;
		if (!bool(_web_analytics("analytics.setConsent", params)["ok"])) {
			return false;
		}
		consent_sent = allowed;
		return true;
	}
	if (!client_ready) {
		return true;
	}
	// A library without this call keeps nothing, so holding back the events here is enough.
	if (BgStr1 fn = loader.get<BgStr1>("BlaziumAPI_SetConsent")) {
		const CharString choices = JSON::stringify(BlaziumGamesAnalytics::consent_dictionary(allowed)).utf8();
		if (!bool(_json_copy(fn(choices.get_data())).get("ok", false))) {
			return false;
		}
	}
	consent_sent = allowed;
	return true;
}

bool BlaziumGames::_open_analytics(int p_need, Dictionary &r_stop) {
	if (BlaziumGamesWeb::active()) {
		if (!BlaziumGamesWeb::host_present()) {
			r_stop = BlaziumGamesWeb::refused("NO_HOST");
			return false;
		}
		if (!BlaziumGamesAnalytics::web_version_has_analytics(BlaziumGamesWeb::host_version())) {
			r_stop = _refused("library too old");
			return false;
		}
		web_analytics_used = true;
		_hook_frame();
	} else if (!client_ready) {
		r_stop = _refused("library not loaded");
		return false;
	}
	const bool synced = _sync_consent();
	if ((BlaziumGamesAnalytics::allowed() & p_need) != p_need) {
		r_stop = bg_consent_required();
		return false;
	}
	if (!synced) {
		r_stop = _refused("the player's choice could not be applied");
		r_stop["code"] = "consent_not_applied";
		return false;
	}
	return true;
}

void BlaziumGames::_poll_analytics() {
	const uint64_t now = OS::get_singleton()->get_ticks_msec();
	if (now < next_consent_check) {
		return;
	}
	next_consent_check = now + CONSENT_CHECK_MSEC;
	if (BlaziumGamesWeb::active() ? !web_analytics_used : !client_ready) {
		return;
	}
	// Permission alone does not start analytics in a game that never uses it. A refusal is passed on at once.
	if (consent_sent != -1 || BlaziumGamesAnalytics::allowed() != BlaziumGamesAnalytics::ALL) {
		_sync_consent();
	}
}

static bool bg_addon_owns_web_events() {
	// The addon may create a shared service at runtime instead of using its autoload.
	SceneTree *tree = SceneTree::get_singleton();
	return ProjectSettings::get_singleton()->has_setting("autoload/BlaziumBridge") || (tree && tree->get_first_node_in_group(SNAME("blazium_service")));
}

void BlaziumGames::_stop_web_lobby() {
	if (web_lobby_listening) {
		web_lobby_listening = false;
		web_lobby_generation++;
		BlaziumGamesWeb::stop_lobby_events();
	}
}

Dictionary BlaziumGames::_web_start(const WebCall &p_call, const String &p_params_json) {
	WebCall call = p_call;
	if (call.method == "lobby.create" || call.method == "lobby.join") {
		const Vector<String> version = BlaziumGamesWeb::host_version().split(".");
		if (version.size() < 2 || !version[0].is_valid_int() || !version[1].is_valid_int() || version[0].to_int() < 1 || (version[0].to_int() == 1 && version[1].to_int() < 7)) {
			return BlaziumGamesWeb::refused("NOT_SUPPORTED", "Browser lobbies require web SDK 1.7 or newer");
		}
		if (bg_addon_owns_web_events()) {
			_stop_web_lobby();
			return BlaziumGamesWeb::refused("NOT_SUPPORTED", "Use the addon for lobbies while its page bridge is active");
		}
		if (!web_lobby_listening && !BlaziumGamesWeb::listen_for_lobby()) {
			return BlaziumGamesWeb::refused("NOT_SUPPORTED", "The page lobby listener is unavailable");
		}
		web_lobby_listening = true;
		call.lobby_generation = web_lobby_generation;
	} else if (call.method == "auth.logout" || call.method == "lobby.forget") {
		_stop_web_lobby();
	}
	call.id = BlaziumGamesWeb::start_call(call.method, p_params_json);
	if (call.id == 0) {
		return BlaziumGamesWeb::refused("NO_HOST");
	}
	call.deadline = OS::get_singleton()->get_ticks_msec() + WEB_CALL_MSEC;
	web_calls.push_back(call);
	_hook_frame();
	Dictionary out;
	out["ok"] = true;
	out["pending"] = true;
	return out;
}

Dictionary BlaziumGames::_web_analytics(const String &p_method, const Dictionary &p_params) {
	WebCall call;
	call.method = p_method;
	return _web_start(call, JSON::stringify(p_params));
}

Dictionary BlaziumGames::web_call(const String &p_method, const String &p_params_json) {
	WebCall call;
	call.method = p_method;
	call.announce = true;
	return _web_start(call, p_params_json);
}

Dictionary BlaziumGames::web_ask(const String &p_method, const String &p_params_json) {
	WebCall call;
	call.method = p_method;
	call.question = p_method + " " + p_params_json;
	call.announce = true;
	const HashMap<String, WebAnswer>::Iterator found = web_answers.find(call.question);
	if (found) {
		const WebAnswer answer = found->value;
		web_answers.remove(found);
		if (OS::get_singleton()->get_ticks_msec() < answer.expires) {
			return answer.reply;
		}
	}
	for (const WebCall &running : web_calls) {
		if (running.question == call.question) {
			Dictionary out;
			out["ok"] = true;
			out["pending"] = true;
			return out;
		}
	}
	return _web_start(call, p_params_json);
}

void BlaziumGames::_ask_web_player() {
	next_web_player = OS::get_singleton()->get_ticks_msec() + WEB_PLAYER_MSEC;
	WebCall call;
	call.method = "auth.getState";
	_web_start(call, "{}");
}

Variant BlaziumGames::_web_player_field(const String &p_field, const Variant &p_default) {
	if (OS::get_singleton()->get_ticks_msec() >= next_web_player) {
		_ask_web_player();
	}
	return web_player.get(p_field, p_default);
}

void BlaziumGames::_finish_web_call(const WebCall &p_call, const Dictionary &p_reply) {
	const bool ok = p_reply.get("ok", false);
	if (!p_call.question.is_empty()) {
		WebAnswer answer;
		answer.reply = p_reply;
		answer.expires = OS::get_singleton()->get_ticks_msec() + WEB_ANSWER_MSEC;
		web_answers[p_call.question] = answer;
	}
	if (ok && p_call.method == "auth.getState") {
		const Variant data = p_reply.get("data", p_reply);
		const bool before = web_player.get("signed_in", false);
		web_player = data.get_type() == Variant::DICTIONARY ? Dictionary(data) : Dictionary();
		const bool after = web_player.get("signed_in", false);
		if (before != after) {
			emit_signal(SNAME("user_changed"), after);
		}
	} else if (ok && (p_call.method == "auth.promptSignIn" || p_call.method == "auth.logout")) {
		_ask_web_player();
	}
	if (p_call.announce) {
		if ((p_call.method == "lobby.create" || p_call.method == "lobby.join") && (p_call.lobby_generation != web_lobby_generation || bg_addon_owns_web_events())) {
			emit_signal(SNAME("web_call_finished"), p_call.method, BlaziumGamesWeb::refused("CANCELLED"));
		} else {
			emit_signal(SNAME("web_call_finished"), p_call.method, p_reply);
		}
	} else if (!ok) {
		WARN_PRINT(vformat("BlaziumGames: the page refused %s: %s", p_call.method, String(p_reply.get("code", String()))));
	}
}

void BlaziumGames::_poll_web() {
	if (web_lobby_listening && bg_addon_owns_web_events()) {
		_stop_web_lobby();
	}
	if (!web_lobby_listening && web_calls.is_empty()) {
		return;
	}
	const Array events = web_lobby_listening ? BlaziumGamesWeb::take_lobby_events() : Array();
	for (int i = 0; i < events.size(); i++) {
		const Array event = events[i];
		if (event.size() == 2 && String(event[0]) == "lobby.credentials_invalidated") {
			web_lobby_generation++;
		}
	}
	const uint64_t generation = web_lobby_generation;
	const uint64_t now = OS::get_singleton()->get_ticks_msec();
	LocalVector<WebCall> finished;
	LocalVector<Dictionary> replies;
	for (uint32_t i = 0; i < web_calls.size();) {
		Dictionary reply;
		if (!BlaziumGamesWeb::take_reply(web_calls[i].id, reply)) {
			if (now <= web_calls[i].deadline) {
				i++;
				continue;
			}
			reply = BlaziumGamesWeb::refused("TIMEOUT");
		}
		finished.push_back(web_calls[i]);
		replies.push_back(reply);
		web_calls.remove_at(i);
	}
	// A game can start new calls when it hears of an answer, so the list is not walked here.
	for (uint32_t i = 0; i < finished.size(); i++) {
		_finish_web_call(finished[i], replies[i]);
	}
	for (int i = 0; i < events.size() && generation == web_lobby_generation; i++) {
		// An earlier signal handler can add the addon bridge while this batch is being delivered.
		if (bg_addon_owns_web_events()) {
			_stop_web_lobby();
			break;
		}
		const Array event = events[i];
		if (event.size() == 2 && event[0].get_type() == Variant::STRING && event[1].get_type() == Variant::DICTIONARY) {
			emit_signal(SNAME("web_lobby_event"), event[0], event[1]);
		}
	}
}

void BlaziumGames::_forget_web() {
	_stop_web_lobby();
	web_calls.clear();
	web_answers.clear();
	web_player = Dictionary();
	next_web_player = 0;
}

Dictionary BlaziumGames::_web_event(const String &p_method, const Dictionary &p_required, const String &p_fields_json) {
	Dictionary params;
	if (!BlaziumGamesAnalytics::parse_fields(p_fields_json, params)) {
		return bg_bad_request("fields_json must be a JSON object");
	}
	params.merge(p_required, true);
	return _web_analytics(p_method, params);
}

Dictionary BlaziumGames::_named_event(const char *p_symbol, const String &p_web_method, const String &p_key, const String &p_value, const String &p_fields_json) {
	Dictionary stop;
	if (!_open_analytics(BlaziumGamesAnalytics::USAGE, stop)) {
		return stop;
	}
	if (BlaziumGamesWeb::active()) {
		Dictionary required;
		required[p_key] = p_value;
		return _web_event(p_web_method, required, p_fields_json);
	}
	return bg_str2(loader, client_ready, p_symbol, p_value, p_fields_json);
}

Dictionary BlaziumGames::_currency_event(const char *p_symbol, const String &p_web_method, const String &p_currency, double p_amount, const String &p_fields_json) {
	Dictionary stop;
	if (!_open_analytics(BlaziumGamesAnalytics::USAGE, stop)) {
		return stop;
	}
	if (BlaziumGamesWeb::active()) {
		Dictionary required;
		required["currency"] = p_currency;
		required["amount"] = p_amount;
		return _web_event(p_web_method, required, p_fields_json);
	}
	using Fn = const char *(BG_CALL *)(const char *, double, const char *);
	Fn fn = loader.get<Fn>(p_symbol);
	if (!fn) {
		return _refused("library too old");
	}
	const CharString currency = p_currency.utf8();
	const CharString fields = p_fields_json.utf8();
	return _json_copy(fn(currency.get_data(), p_amount, fields.get_data()));
}

Dictionary BlaziumGames::_plain_analytics(const char *p_symbol, const String &p_web_method, int p_need) {
	Dictionary stop;
	if (!_open_analytics(p_need, stop)) {
		return stop;
	}
	if (BlaziumGamesWeb::active()) {
		return _web_analytics(p_web_method, Dictionary());
	}
	return bg_str0(loader, client_ready, p_symbol);
}

Dictionary BlaziumGames::record_event(const String &p_name, const String &p_fields_json) {
	if (!BlaziumGamesWeb::active() && !is_library_loaded()) {
		if (!(BlaziumGamesAnalytics::allowed() & BlaziumGamesAnalytics::USAGE)) {
			return bg_consent_required();
		}
		Dictionary fields;
		if (!BlaziumGamesAnalytics::parse_fields(p_fields_json, fields)) {
			return bg_bad_request("fields_json must be a JSON object");
		}
		Dictionary params;
		params["game_id"] = blazium_connect_game_uid();
		params["kind"] = "event";
		params["event"] = p_name;
		if (!fields.is_empty()) {
			params["fields"] = fields;
		}
		return blazium_connect_api("POST", "/private/player/progress", JSON::stringify(params));
	}
	if (BlaziumGamesWeb::active() || !p_fields_json.strip_edges().is_empty()) {
		return track_event(p_name, p_fields_json);
	}
	Dictionary stop;
	if (!_open_analytics(BlaziumGamesAnalytics::USAGE, stop)) {
		return stop;
	}
	return bg_str1(loader, client_ready, "BlaziumAPI_RecordEvent", p_name);
}

Dictionary BlaziumGames::record_standard_events(const String &p_build_id, const String &p_device_uid) {
	if (BlaziumGamesWeb::active()) {
		Dictionary out = _refused("the play page records the launch, use start_session and end_session for a session");
		out["code"] = "not_supported";
		return out;
	}
	Dictionary stop;
	if (!_open_analytics(BlaziumGamesAnalytics::USAGE, stop)) {
		return stop;
	}
	// Without a device id, an older library counts every player as the same device.
	if (p_device_uid.is_empty() && !loader.get<void *>("BlaziumAPI_SetConsent")) {
		return _refused("library too old");
	}
	return bg_str2(loader, client_ready, "BlaziumAPI_RecordStandardEvents", p_build_id, p_device_uid);
}

Dictionary BlaziumGames::track_event(const String &p_name, const String &p_fields_json) {
	Dictionary stop;
	if (!_open_analytics(BlaziumGamesAnalytics::USAGE, stop)) {
		return stop;
	}
	if (BlaziumGamesWeb::active()) {
		Dictionary fields;
		if (!BlaziumGamesAnalytics::parse_fields(p_fields_json, fields)) {
			return bg_bad_request("fields_json must be a JSON object");
		}
		Dictionary params;
		params["name"] = p_name;
		params["fields"] = fields;
		return _web_analytics("analytics.track", params);
	}
	return bg_str2(loader, client_ready, "BlaziumAPI_TrackEvent", p_name, p_fields_json);
}

Dictionary BlaziumGames::level_start(const String &p_level, const String &p_fields_json) {
	return _named_event("BlaziumAPI_LevelStart", "analytics.levelStart", "level", p_level, p_fields_json);
}

Dictionary BlaziumGames::level_complete(const String &p_level, const String &p_fields_json) {
	return _named_event("BlaziumAPI_LevelComplete", "analytics.levelComplete", "level", p_level, p_fields_json);
}

Dictionary BlaziumGames::level_fail(const String &p_level, const String &p_fields_json) {
	return _named_event("BlaziumAPI_LevelFail", "analytics.levelFail", "level", p_level, p_fields_json);
}

Dictionary BlaziumGames::currency_earned(const String &p_currency, double p_amount, const String &p_fields_json) {
	return _currency_event("BlaziumAPI_CurrencyEarned", "analytics.currencyEarned", p_currency, p_amount, p_fields_json);
}

Dictionary BlaziumGames::currency_spent(const String &p_currency, double p_amount, const String &p_fields_json) {
	return _currency_event("BlaziumAPI_CurrencySpent", "analytics.currencySpent", p_currency, p_amount, p_fields_json);
}

Dictionary BlaziumGames::item_acquired(const String &p_item_id, const String &p_fields_json) {
	return _named_event("BlaziumAPI_ItemAcquired", "analytics.itemAcquired", "item_id", p_item_id, p_fields_json);
}

Dictionary BlaziumGames::item_used(const String &p_item_id, const String &p_fields_json) {
	return _named_event("BlaziumAPI_ItemUsed", "analytics.itemUsed", "item_id", p_item_id, p_fields_json);
}

Dictionary BlaziumGames::purchase(const String &p_currency, int64_t p_amount_cents, const String &p_item_id, const String &p_fields_json) {
	Dictionary stop;
	if (!_open_analytics(BlaziumGamesAnalytics::USAGE, stop)) {
		return stop;
	}
	if (BlaziumGamesWeb::active()) {
		Dictionary required;
		required["currency"] = p_currency;
		required["amount"] = p_amount_cents;
		required["item_id"] = p_item_id;
		return _web_event("analytics.purchase", required, p_fields_json);
	}
	using Fn = const char *(BG_CALL *)(const char *, int64_t, const char *, const char *);
	Fn fn = loader.get<Fn>("BlaziumAPI_Purchase");
	if (!fn) {
		return _refused("library too old");
	}
	const CharString currency = p_currency.utf8();
	const CharString item = p_item_id.utf8();
	const CharString fields = p_fields_json.utf8();
	return _json_copy(fn(currency.get_data(), p_amount_cents, item.get_data(), fields.get_data()));
}

Dictionary BlaziumGames::ad_event(const String &p_action, const String &p_ad_type, const String &p_fields_json) {
	Dictionary stop;
	if (!_open_analytics(BlaziumGamesAnalytics::USAGE, stop)) {
		return stop;
	}
	if (BlaziumGamesWeb::active()) {
		Dictionary required;
		required["action"] = p_action;
		required["ad_type"] = p_ad_type;
		return _web_event("analytics.adEvent", required, p_fields_json);
	}
	return bg_str3(loader, client_ready, "BlaziumAPI_AdEvent", p_action, p_ad_type, p_fields_json);
}

Dictionary BlaziumGames::error_event(const String &p_severity, const String &p_message, const String &p_fields_json) {
	// The page has one choice for every event, so there an error needs both.
	const int need = BlaziumGamesWeb::active() ? BlaziumGamesAnalytics::ERRORS | BlaziumGamesAnalytics::USAGE : BlaziumGamesAnalytics::ERRORS;
	Dictionary stop;
	if (!_open_analytics(need, stop)) {
		return stop;
	}
	if (BlaziumGamesWeb::active()) {
		Dictionary required;
		required["severity"] = p_severity;
		required["message"] = p_message;
		return _web_event("analytics.errorEvent", required, p_fields_json);
	}
	return bg_str3(loader, client_ready, "BlaziumAPI_ErrorEvent", p_severity, p_message, p_fields_json);
}

Dictionary BlaziumGames::screen(const String &p_screen_name, const String &p_fields_json) {
	Dictionary stop;
	if (!_open_analytics(BlaziumGamesAnalytics::USAGE, stop)) {
		return stop;
	}
	if (BlaziumGamesWeb::active()) {
		Dictionary fields;
		if (!BlaziumGamesAnalytics::parse_fields(p_fields_json, fields)) {
			return bg_bad_request("fields_json must be a JSON object");
		}
		Dictionary params;
		params["screen"] = p_screen_name;
		params["fields"] = fields;
		return _web_analytics("analytics.screen", params);
	}
	return bg_str2(loader, client_ready, "BlaziumAPI_Screen", p_screen_name, p_fields_json);
}

Dictionary BlaziumGames::set_global_fields(const String &p_fields_json) {
	Dictionary stop;
	if (!_open_analytics(0, stop)) {
		return stop;
	}
	if (BlaziumGamesWeb::active()) {
		Dictionary fields;
		if (!BlaziumGamesAnalytics::parse_fields(p_fields_json, fields)) {
			return bg_bad_request("fields_json must be a JSON object");
		}
		Dictionary params;
		if (fields.is_empty()) {
			params["clear"] = true;
		} else {
			params["fields"] = fields;
		}
		return _web_analytics("analytics.setGlobalFields", params);
	}
	return bg_str1(loader, client_ready, "BlaziumAPI_SetGlobalFields", p_fields_json);
}

Dictionary BlaziumGames::set_player_group(const String &p_group, const String &p_value) {
	Dictionary stop;
	if (!_open_analytics(0, stop)) {
		return stop;
	}
	if (BlaziumGamesWeb::active()) {
		if (p_group.is_empty()) {
			return bg_bad_request("group must not be empty");
		}
		Dictionary params;
		if (p_group == "experiment" || p_group == "experiment_version") {
			// The page has a name of its own only for the test version.
			params["group"] = p_value;
			return _web_analytics("analytics.setPlayerGroup", params);
		}
		// The library adds a group to each event as a field, and so does this.
		Dictionary fields;
		fields[p_group] = p_value;
		params["fields"] = fields;
		return _web_analytics("analytics.setGlobalFields", params);
	}
	return bg_str2(loader, client_ready, "BlaziumAPI_SetPlayerGroup", p_group, p_value);
}

Dictionary BlaziumGames::start_session() {
	return _plain_analytics("BlaziumAPI_StartSession", "analytics.startSession", BlaziumGamesAnalytics::USAGE);
}

Dictionary BlaziumGames::end_session() {
	return _plain_analytics("BlaziumAPI_EndSession", "analytics.endSession", BlaziumGamesAnalytics::USAGE);
}

Dictionary BlaziumGames::set_consent(const String &p_choices_json) {
	Dictionary choices;
	String error;
	const bool understood = BlaziumGamesAnalytics::parse_consent(p_choices_json, choices, error);
	// The Analytics singleton also deletes what a refused category had stored.
	Object *analytics = Engine::get_singleton()->has_singleton("Analytics") ? Engine::get_singleton()->get_singleton_object("Analytics") : nullptr;
	Error saved;
	if (analytics != nullptr && analytics->has_method("set_telemetry_consent")) {
		saved = Error(int(analytics->call("set_telemetry_consent", choices)));
	} else {
		saved = TelemetryConsent::set_choices(choices);
	}
	if (BlaziumGamesWeb::active()) {
		web_analytics_used = true;
		_hook_frame();
	}
	const bool applied = _sync_consent();
	Dictionary out;
	if (!understood) {
		out = bg_bad_request(error);
	} else if (saved != OK) {
		out = _refused("the choice applies to this run, but could not be saved");
		out["code"] = "not_saved";
	} else if (!applied) {
		out = _refused("the player's choice could not be applied");
		out["code"] = "consent_not_applied";
	} else {
		out["ok"] = true;
	}
	out["consent"] = BlaziumGamesAnalytics::consent_dictionary(BlaziumGamesAnalytics::allowed());
	return out;
}

Dictionary BlaziumGames::flush_events() {
	return _plain_analytics("BlaziumAPI_FlushEvents", "analytics.flush", 0);
}

Dictionary BlaziumGames::reset_install_id() {
	return _plain_analytics("BlaziumAPI_ResetInstallId", "analytics.resetInstallId", 0);
}

Dictionary BlaziumGames::delete_my_data() {
	clear_saved_bug_reports();
	const Dictionary out = _plain_analytics("BlaziumAPI_DeleteMyData", "analytics.deleteMyData", 0);
	// The choice is deleted with the rest, so the next call passes it on again.
	consent_sent = -1;
	return out;
}

Dictionary BlaziumGames::patch_notices() {
	return bg_host_or_connect(this, client_ready, loader, "patches.notices", "{}", "BlaziumAPI_PatchNotices", "GET", String("/games/") + blazium_connect_game_uid() + "/patch/notices", "");
}

Dictionary BlaziumGames::ack_patch_notices(const String &p_uids_json) {
	if (BlaziumGamesWeb::active()) {
		return web_call("patches.ack", p_uids_json.is_empty() ? String("{}") : p_uids_json);
	}
	if (!is_library_loaded()) {
		return blazium_connect_api("POST", String("/games/") + blazium_connect_game_uid() + "/patch/notices/ack", p_uids_json);
	}
	return bg_str1(loader, client_ready, "BlaziumAPI_AckPatchNotices", p_uids_json);
}

Dictionary BlaziumGames::transfer_item(const String &p_body_json) {
	if (BlaziumGamesWeb::active()) {
		return web_call("player.transfer", p_body_json.is_empty() ? String("{}") : p_body_json);
	}
	if (!is_library_loaded()) {
		return blazium_connect_api("POST", "/private/items/transfer", p_body_json);
	}
	if (!client_ready) {
		return _refused("library not loaded");
	}
	using Fn = const char *(BG_CALL *)(const char *, int64_t, int64_t, const char *, const char *);
	Fn fn = loader.get<Fn>("BlaziumAPI_TransferItem");
	if (!fn) {
		return _refused("library too old");
	}
	Dictionary body = p_body_json.is_empty() ? Dictionary() : Dictionary();
	Variant parsed = JSON::parse_string(p_body_json);
	if (parsed.get_type() == Variant::DICTIONARY) {
		body = parsed;
	}
	const String ids = String(body.get("item_ids", String("[]")));
	const int64_t itemdef = (int64_t)body.get("itemdef_id", (int64_t)0);
	const int64_t count = (int64_t)body.get("count", (int64_t)0);
	const String direction = String(body.get("direction", String()));
	const String request_id = String(body.get("request_id", String()));
	const CharString ids_utf8 = ids.utf8();
	const CharString direction_utf8 = direction.utf8();
	const CharString request_utf8 = request_id.utf8();
	return _json_copy(fn(ids_utf8.get_data(), itemdef, count, direction_utf8.get_data(), request_utf8.get_data()));
}

Dictionary BlaziumGames::request_chat_token() {
	return bg_host_or_connect(this, client_ready, loader, "chat.token", "{}", "BlaziumAPI_RequestChatToken", "POST", "/private/irc/token", "{}");
}

static Dictionary bg_lobby_call(const String &p_web_method, const String &p_web_json, const String &p_op, const String &p_payload, const String &p_lobby, bool p_question = false) {
	if (BlaziumGamesWeb::active()) {
		BlaziumGames *games = BlaziumGames::get_singleton();
		return p_question ? games->web_ask(p_web_method, p_web_json) : games->web_call(p_web_method, p_web_json);
	}
	if (BlaziumGames::get_singleton() == nullptr || !BlaziumGames::get_singleton()->is_library_loaded()) {
		return blazium_connect_lobby(p_op, p_payload, p_lobby);
	}
	Dictionary refused;
	refused["ok"] = false;
	refused["code"] = "library_too_old";
	refused["error"] = "library too old";
	return refused;
}

Dictionary BlaziumGames::send_action(const String &p_action_id, const String &p_params_json) {
	Dictionary params;
	params["action_id"] = p_action_id;
	Variant extra = JSON::parse_string(p_params_json);
	params["params"] = extra.get_type() == Variant::DICTIONARY ? extra : Variant(Dictionary());
	Dictionary payload;
	payload["action_id"] = p_action_id;
	payload["params"] = params["params"];
	return bg_lobby_call("lobby.send", JSON::stringify(params), "game_action", JSON::stringify(payload), String());
}

Dictionary BlaziumGames::start_game(const String &p_params_json) {
	Dictionary params;
	Variant extra = JSON::parse_string(p_params_json);
	params["params"] = extra.get_type() == Variant::DICTIONARY ? extra : Variant(Dictionary());
	Dictionary payload;
	payload["action_id"] = "start_game";
	payload["params"] = params["params"];
	return bg_lobby_call("lobby.start", JSON::stringify(params), "game_action", JSON::stringify(payload), String());
}

Dictionary BlaziumGames::set_ready(bool p_ready) {
	Dictionary params;
	params["ready"] = p_ready;
	Dictionary payload;
	payload["action_id"] = "ready";
	Dictionary ready;
	ready["ready"] = p_ready;
	payload["params"] = ready;
	return bg_lobby_call("lobby.ready", JSON::stringify(params), "game_action", JSON::stringify(payload), String());
}

Dictionary BlaziumGames::kick(const String &p_peer_id) {
	Dictionary params;
	params["peer_id"] = p_peer_id;
	Dictionary payload;
	payload["action_id"] = "kick";
	Dictionary who;
	who["peer_id"] = p_peer_id;
	payload["params"] = who;
	return bg_lobby_call("lobby.kick", JSON::stringify(params), "game_action", JSON::stringify(payload), String());
}

Dictionary BlaziumGames::send_chat(const String &p_message) {
	Dictionary params;
	params["message"] = p_message;
	Dictionary payload;
	payload["message"] = p_message;
	return bg_lobby_call("lobby.chat", JSON::stringify(params), "chat_lobby", JSON::stringify(payload), String());
}

Dictionary BlaziumGames::get_lobby_data(const String &p_lobby_id) {
	Dictionary params;
	params["lobby"] = p_lobby_id;
	Dictionary payload;
	payload["scope"] = "lobby";
	payload["lobby_id"] = p_lobby_id;
	return bg_lobby_call("lobby.data", JSON::stringify(params), "get_data", JSON::stringify(payload), p_lobby_id, true);
}
