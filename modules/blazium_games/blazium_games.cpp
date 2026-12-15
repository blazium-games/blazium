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

#define BLAZIUM_API_STATIC
#include "blazium/blazium_api_common.h"
#include "blazium/blazium_wire.h"

#include "core/config/engine.h"
#include "core/io/json.h"
#if __has_include("core/object/callable_mp.h")
#include "core/object/callable_mp.h"
#else
#include "core/object/callable_method_pointer.h"
#endif
#include "core/object/class_db.h"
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
	if (bg_singleton_frame && bg_singleton_frame->is_ready()) {
		bg_singleton_frame->poll();
	}
}

BlaziumGames *BlaziumGames::singleton = nullptr;

BlaziumGames::BlaziumGames() {
	singleton = this;
	bg_singleton_frame = this;
}

BlaziumGames::~BlaziumGames() {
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
	ClassDB::bind_method(D_METHOD("start_login"), &BlaziumGames::start_login);
	ClassDB::bind_method(D_METHOD("login_state"), &BlaziumGames::login_state);
	ClassDB::bind_method(D_METHOD("cancel_login"), &BlaziumGames::cancel_login);
	ClassDB::bind_method(D_METHOD("logout"), &BlaziumGames::logout);
	ClassDB::bind_method(D_METHOD("export_session"), &BlaziumGames::export_session);
	ClassDB::bind_method(D_METHOD("restore_session", "token"), &BlaziumGames::restore_session);
	ClassDB::bind_method(D_METHOD("create_lobby", "lobby_type"), &BlaziumGames::create_lobby);
	ClassDB::bind_method(D_METHOD("join_lobby", "lobby_id"), &BlaziumGames::join_lobby);
	ClassDB::bind_method(D_METHOD("lobby_status", "lobby_id"), &BlaziumGames::lobby_status);
	ClassDB::bind_method(D_METHOD("fetch_ice", "session_id"), &BlaziumGames::fetch_ice);
	ClassDB::bind_method(D_METHOD("lobby_seat"), &BlaziumGames::lobby_seat);
	ClassDB::bind_method(D_METHOD("leave_lobby"), &BlaziumGames::leave_lobby);
	ClassDB::bind_method(D_METHOD("report_bug", "message", "client_version", "os_name", "arch", "log_text"), &BlaziumGames::report_bug);
	ClassDB::bind_static_method("BlaziumGames", D_METHOD("redact", "text"), &BlaziumGames::redact);
	ClassDB::bind_method(D_METHOD("poll"), &BlaziumGames::poll);

	ADD_SIGNAL(MethodInfo("connection_changed", PropertyInfo(Variant::BOOL, "connected")));
	ADD_SIGNAL(MethodInfo("user_changed", PropertyInfo(Variant::BOOL, "logged_on")));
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

void BlaziumGames::poll() {
	if (!is_ready()) {
		return;
	}
	BgVoid fn = loader.get<BgVoid>("BlaziumAPI_RunCallbacks");
	if (fn) {
		fn();
	}
}

String BlaziumGames::init() {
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
	BlaziumErrMsg err{};
	const int code = (int)fn(&err);
	if (code != 0) {
		return _result_name(code);
	}
	client_ready = true;
	BgConn conn = loader.get<BgConn>("BlaziumAPI_SetConnectionCallback");
	BgConn user = loader.get<BgConn>("BlaziumAPI_SetUserChangedCallback");
	if (conn) {
		conn(&bg_on_connection);
	}
	if (user) {
		user(&bg_on_user);
	}
	if (!frame_hooked) {
		if (SceneTree *tree = SceneTree::get_singleton()) {
			tree->connect("process_frame", callable_mp_static(&bg_frame));
			frame_hooked = true;
		}
	}
	return "OK";
}

String BlaziumGames::init_server(int p_port, const String &p_version) {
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
	BlaziumErrMsg err{};
	const CharString version = p_version.utf8();
	const int code = (int)fn((uint16_t)p_port, version.get_data(), &err);
	if (code != 0) {
		return _result_name(code);
	}
	server_ready = true;
	if (!frame_hooked) {
		if (SceneTree *tree = SceneTree::get_singleton()) {
			tree->connect("process_frame", callable_mp_static(&bg_frame));
			frame_hooked = true;
		}
	}
	return "OK";
}

void BlaziumGames::shutdown() {
	if (client_ready || server_ready) {
		if (server_ready) {
			if (BgVoid fn = loader.get<BgVoid>("BlaziumGameServer_Shutdown")) {
				fn();
			}
		} else if (BgVoid fn = loader.get<BgVoid>("BlaziumAPI_Shutdown")) {
			fn();
		}
	}
	client_ready = false;
	server_ready = false;
	if (frame_hooked) {
		if (SceneTree *tree = SceneTree::get_singleton()) {
			tree->disconnect("process_frame", callable_mp_static(&bg_frame));
		}
		frame_hooked = false;
	}
	loader.unload();
}

bool BlaziumGames::logged_on() {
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
	return bg_user_string(loader, client_ready, "BlaziumAPI_IBlaziumUser_GetUserUid");
}
String BlaziumGames::display_name() {
	return bg_user_string(loader, client_ready, "BlaziumAPI_IBlaziumUser_GetDisplayName");
}
String BlaziumGames::avatar_url() {
	return bg_user_string(loader, client_ready, "BlaziumAPI_IBlaziumUser_GetAvatarUrl");
}
String BlaziumGames::username() {
	return bg_user_string(loader, client_ready, "BlaziumAPI_IBlaziumUser_GetUsername");
}
String BlaziumGames::game_uid() {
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
	return bg_str1(loader, client_ready, "BlaziumAPI_RequestToken", p_audience);
}

void BlaziumGames::forget_tokens() {
	if (!client_ready) {
		return;
	}
	if (BgVoid fn = loader.get<BgVoid>("BlaziumAPI_ForgetTokens")) {
		fn();
	}
}

Dictionary BlaziumGames::start_login() {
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

Dictionary BlaziumGames::restore_session(const String &p_token) {
	return bg_str1(loader, client_ready, "BlaziumAPI_RestoreSession", p_token);
}

Dictionary BlaziumGames::create_lobby(const String &p_type) {
	return bg_str1(loader, client_ready, "BlaziumAPI_CreateLobby", p_type);
}
Dictionary BlaziumGames::join_lobby(const String &p_lobby_id) {
	return bg_str1(loader, client_ready, "BlaziumAPI_JoinLobby", p_lobby_id);
}
Dictionary BlaziumGames::lobby_status(const String &p_lobby_id) {
	return bg_str1(loader, client_ready, "BlaziumAPI_LobbyStatus", p_lobby_id);
}
Dictionary BlaziumGames::fetch_ice(const String &p_session_id) {
	return bg_str1(loader, client_ready, "BlaziumAPI_FetchIce", p_session_id);
}
Dictionary BlaziumGames::lobby_seat() {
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
	if (!client_ready) {
		return _refused("library not loaded");
	}
	BgStr0 fn = loader.get<BgStr0>("BlaziumAPI_LeaveLobby");
	if (!fn) {
		return _refused("library too old");
	}
	return _json_copy(fn());
}

Dictionary BlaziumGames::report_bug(const String &p_message, const String &p_client_version, const String &p_os, const String &p_arch, const String &p_log) {
	if (!client_ready) {
		return _refused("library not loaded");
	}
	using Fn = const char *(BG_CALL *)(const char *, const char *, const char *, const char *, const char *);
	Fn fn = loader.get<Fn>("BlaziumAPI_ReportBug");
	if (!fn) {
		return _refused("library too old");
	}
	const CharString a = p_message.utf8();
	const CharString b = p_client_version.utf8();
	const CharString c = p_os.utf8();
	const CharString d = p_arch.utf8();
	const CharString e = redact(p_log).utf8();
	return _json_copy(fn(a.get_data(), b.get_data(), c.get_data(), d.get_data(), e.get_data()));
}
