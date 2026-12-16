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

#include "core/object/class_db.h"
#include "core/object/object.h"
#include "core/variant/dictionary.h"

class BlaziumGames : public Object {
	GDCLASS(BlaziumGames, Object);

	static BlaziumGames *singleton;

	BlaziumGamesLoader loader;
	bool client_ready = false;
	bool server_ready = false;
	bool frame_hooked = false;

	Dictionary _refused(const String &p_error) const;
	Dictionary _json_copy(const char *p_text) const;
	String _result_name(int p_code) const;
	bool _ensure_symbol(const char *p_name, Dictionary &r_error);

protected:
	static void _bind_methods();

public:
	static BlaziumGames *get_singleton() { return singleton; }

	BlaziumGames();
	~BlaziumGames();

	void poll();

	bool is_library_loaded();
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
	Dictionary restore_session(const String &p_token);

	Dictionary create_lobby(const String &p_type);
	Dictionary join_lobby(const String &p_lobby_id);
	Dictionary lobby_status(const String &p_lobby_id);
	Dictionary fetch_ice(const String &p_session_id);
	Dictionary lobby_seat();
	Dictionary leave_lobby();

	Dictionary report_bug(const String &p_message, const String &p_client_version, const String &p_os, const String &p_arch, const String &p_log);
	Dictionary bug_notices();
	Dictionary ack_bug_notices(const String &p_uids_json);
	Dictionary ownership();
	Dictionary progress();
	Dictionary unlock_achievement(const String &p_slug);
	Dictionary set_stat(const String &p_slug, int64_t p_value);
	Dictionary record_event(const String &p_name);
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
