/**************************************************************************/
/*  blazium_games.h                                                       */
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

#include "blazium_games_loader.h"
#include "blazium_games_saved_bugs.h"

#include "core/object/class_db.h"
#include "core/object/object.h"
#include "core/os/thread.h"
#include "core/templates/hash_map.h"
#include "core/templates/local_vector.h"
#include "core/templates/safe_refcount.h"
#include "core/variant/dictionary.h"

class BlaziumGames : public Object {
	GDCLASS(BlaziumGames, Object);

	static BlaziumGames *singleton;

	BlaziumGamesLoader loader;
	bool client_ready = false;
	bool server_ready = false;
	bool frame_hooked = false;

public:
	using BugSender = Dictionary (*)(const String &p_path, const Vector<String> &p_headers, const PackedByteArray &p_body, uint64_t p_timeout_ms, const SafeFlag &p_cancel);

private:
	// The bug report being sent. The thread only reads path, headers and body, and writes result
	// before it sets done.
	struct BugUpload {
		Thread thread;
		SafeFlag done;
		SafeFlag cancel;
		String path;
		Vector<String> headers;
		PackedByteArray body;
		Dictionary result;
		BugSender send = nullptr; // Null: over the network.
	};
	BugUpload bug_upload;
	bool bug_pending = false;
	int bug_call = 0;
	uint64_t bug_call_deadline = 0;
	String bug_missing;
	// A report keeps its id until it arrived, so sending the same one again makes no second ticket.
	String bug_id;
	String bug_id_text;
	BlaziumGamesBug bug_to_keep; // Kept when the report being sent finds no connection. No key: not kept.
	String bug_keep_missing;

	// A report that waited on this device is sent beside a new one, so the player never waits for it.
	BugUpload saved_upload;
	bool saved_sending = false;
	bool saved_due = true; // Look for reports: at the start, after a sign-in and after a report that arrived.
	String saved_key;
	String saved_jwt;
	PackedStringArray saved_queue;

	// What was last told to the library or the play page, or -1.
	int consent_sent = -1;
	bool web_analytics_used = false;
	uint64_t next_consent_check = 0;
	bool web_lobby_listening = false;
	uint64_t web_lobby_generation = 0;
	struct WebCall {
		uint64_t lobby_generation = 0;
		int id = 0;
		String method;
		uint64_t deadline = 0;
		String question; // Filled when the answer is kept for the next call with the same question.
		bool announce = false; // Tell the game with web_call_finished.
	};
	LocalVector<WebCall> web_calls;
	struct WebAnswer {
		Dictionary reply;
		uint64_t expires = 0;
	};
	HashMap<String, WebAnswer> web_answers;
	// What the page last said about the player.
	Dictionary web_player;
	uint64_t next_web_player = 0;

	Dictionary _web_start(const WebCall &p_call, const String &p_params_json);
	void _ask_web_player();
	Variant _web_player_field(const String &p_field, const Variant &p_default);
	void _finish_web_call(const WebCall &p_call, const Dictionary &p_reply);
	void _poll_web();
	void _stop_web_lobby();
	void _forget_web();

	bool _sync_consent();
	bool _open_analytics(int p_need, Dictionary &r_stop);
	void _poll_analytics();
	Dictionary _web_analytics(const String &p_method, const Dictionary &p_params);
	Dictionary _web_event(const String &p_method, const Dictionary &p_required, const String &p_fields_json);
	Dictionary _named_event(const char *p_symbol, const String &p_web_method, const String &p_key, const String &p_value, const String &p_fields_json);
	Dictionary _currency_event(const char *p_symbol, const String &p_web_method, const String &p_currency, double p_amount, const String &p_fields_json);
	Dictionary _plain_analytics(const char *p_symbol, const String &p_web_method, int p_need);

	static void _bug_thread(void *p_upload);
	void _hook_frame();
	void _poll_bug();
	void _finish_bug(Dictionary p_result);
	Dictionary _bug_started();
	String _bug_report_id(const String &p_message, const String &p_build_id);
	String _bug_page_session() const;
	bool _fill_bug_upload(BugUpload &r_upload, const BlaziumGamesBug &p_bug, const String &p_jwt, const String &p_session);
	void _start_bug_upload(BugUpload &r_upload);
	void _poll_saved_bugs();
	int library_holds_bugs = -1; // What the library was last told. -1: nothing yet.
	void _hold_library_bugs();
	void _clear_library_bugs();
	void _emit_bug(const Dictionary &p_result);

	Dictionary _refused(const String &p_error) const;
	Dictionary _json_copy(const char *p_text) const;
	String _result_name(int p_code) const;
	bool _ensure_symbol(const char *p_name, Dictionary &r_error);

protected:
	static void _bind_methods();
#ifndef DISABLE_DEPRECATED
	Dictionary _record_event_bind_compat_952(const String &p_name);
	static void _bind_compatibility_methods();
#endif

public:
	static BlaziumGames *get_singleton() { return singleton; }

	BlaziumGames();
	~BlaziumGames();

	void poll();
	void frame();
	// Runs in every frame of a game, also before it has called init.
	static void idle();

	// The play page answers later. An action is sent each time, and web_call_finished has the outcome.
	Dictionary web_call(const String &p_method, const String &p_params_json = "{}");
	// A question returns pending until the page has answered, then the answer once.
	Dictionary web_ask(const String &p_method, const String &p_params_json = "{}");

	bool is_library_loaded();
	// Tests stand a function in for the network. It runs on the upload thread. Null removes it.
	void set_fake_bug_sender(BugSender p_send) {
		bug_upload.send = p_send;
		saved_upload.send = p_send;
	}
	bool is_bug_pending() const { return bug_pending; }
	bool is_saved_bug_pending() const;
	void fake_next_start() {
		bug_id = String();
		saved_due = true;
	}
	void poll_saved_bugs() { _poll_saved_bugs(); }
	void load_fake_library(const HashMap<String, void *> &p_symbols) { loader.load_fake(p_symbols); }
	PackedStringArray symbol_names() const;
	Dictionary probe_symbols();

	String init();
	String init_server(int p_port, const String &p_version);
	void shutdown();
	bool is_ready() const { return client_ready || server_ready; }
	bool is_server() const { return server_ready; }

	bool logged_on();
	String user_uid();
	String display_name();
	String avatar_url();
	String username();
	String game_uid();

	Dictionary request_token(const String &p_audience);
	void forget_tokens();
	Dictionary start_login(const String &p_game_uid = String());
	Dictionary login_state();
	Dictionary cancel_login();
	Dictionary logout();
	String export_session();
	Dictionary restore_session(const String &p_token, const String &p_game_uid = String());

	Dictionary create_lobby(const String &p_type);
	Dictionary join_lobby(const String &p_lobby_id);
	Dictionary lobby_status(const String &p_lobby_id);
	Dictionary fetch_ice(const String &p_session_id);
	Dictionary lobby_seat();
	Dictionary leave_lobby();

	Dictionary report_bug(const String &p_message, const String &p_client_version, const String &p_os, const String &p_arch, const String &p_log, const String &p_build_id = String(), const String &p_screenshot_path = String());
	// Reports that wait on this device for a connection.
	int saved_bug_report_count();
	void clear_saved_bug_reports();
	// Reads a PNG, JPEG or WebP. r_type stays empty and r_reason says why when it cannot be sent.
	static PackedByteArray read_screenshot(const String &p_path, uint64_t p_most, String &r_type, String &r_reason);
	// The play session the engine's own analytics may name in a report: only after a yes to usage events.
	static String bug_session(const Dictionary &p_analytics);
	static PackedByteArray bug_form(const String &p_boundary, const Dictionary &p_fields, const PackedByteArray &p_picture, const String &p_type);
	Dictionary bug_notices();
	Dictionary ack_bug_notices(const String &p_uids_json);
	Dictionary ownership();
	Dictionary progress();
	Dictionary unlock_achievement(const String &p_slug);
	Dictionary set_stat(const String &p_slug, int64_t p_value);
	Dictionary record_event(const String &p_name, const String &p_fields_json = String());
	Dictionary record_standard_events(const String &p_build_id, const String &p_device_uid = String());
	Dictionary track_event(const String &p_name, const String &p_fields_json = String());
	Dictionary level_start(const String &p_level, const String &p_fields_json = String());
	Dictionary level_complete(const String &p_level, const String &p_fields_json = String());
	Dictionary level_fail(const String &p_level, const String &p_fields_json = String());
	Dictionary currency_earned(const String &p_currency, double p_amount, const String &p_fields_json = String());
	Dictionary currency_spent(const String &p_currency, double p_amount, const String &p_fields_json = String());
	Dictionary item_acquired(const String &p_item_id, const String &p_fields_json = String());
	Dictionary item_used(const String &p_item_id, const String &p_fields_json = String());
	Dictionary purchase(const String &p_currency, int64_t p_amount_cents, const String &p_item_id, const String &p_fields_json = String());
	Dictionary ad_event(const String &p_action, const String &p_ad_type, const String &p_fields_json = String());
	Dictionary error_event(const String &p_severity, const String &p_message, const String &p_fields_json = String());
	Dictionary screen(const String &p_screen_name, const String &p_fields_json = String());
	Dictionary set_global_fields(const String &p_fields_json);
	Dictionary set_player_group(const String &p_group, const String &p_value);
	Dictionary start_session();
	Dictionary end_session();
	Dictionary set_consent(const String &p_choices_json);
	Dictionary flush_events();
	Dictionary reset_install_id();
	Dictionary delete_my_data();
	Dictionary patch_notices();
	Dictionary ack_patch_notices(const String &p_uids_json);
	Dictionary transfer_item(const String &p_body_json);
	Dictionary request_chat_token();
	Dictionary send_action(const String &p_action_id, const String &p_params_json);
	Dictionary start_game(const String &p_params_json);
	Dictionary set_ready(bool p_ready);
	Dictionary kick(const String &p_peer_id);
	Dictionary send_chat(const String &p_message);
	Dictionary get_lobby_data(const String &p_lobby_id);
	static String redact(const String &p_text);
};
