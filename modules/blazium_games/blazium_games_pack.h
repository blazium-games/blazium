/**************************************************************************/
/*  blazium_games_pack.h                                                  */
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

#include "core/object/class_db.h"
#include "core/object/ref_counted.h"
#include "core/variant/dictionary.h"
#include "core/variant/typed_array.h"

class Object;

// In-memory stand-in for every Scripted API and scripted lobby call.
// Nothing here opens a socket. Live execution stays on games_sapi and games_slobby.
class BlaziumGamesPackHost : public RefCounted {
	GDCLASS(BlaziumGamesPackHost, RefCounted);

	String kind; // "sapi" or "lobby"
	String pack_dir;
	int64_t clock_sec = 1700000000;
	bool in_callback = false;
	bool callback_failed = false;

	Dictionary data_store;
	Dictionary pending;
	Dictionary boards;
	Dictionary secrets;
	Dictionary config_values;
	Dictionary items;
	Dictionary progress;
	Dictionary logs;
	Dictionary http_log;
	Dictionary http_reply;
	Dictionary lobby_state;
	Dictionary rpc_handlers;
	PackedStringArray allowed_http;
	PackedStringArray board_names;
	bool http_allowed = false;
	int rate_counts = 0;

	Object *stubber = nullptr;
	int tests_passed = 0;
	int tests_failed = 0;

	Dictionary _cell(const String &p_scope, bool p_pending);
	void _put_cell(const String &p_scope, const Dictionary &p_cell, bool p_pending);
	Dictionary _raise(const String &p_code, const String &p_message, const String &p_scope = String()) const;
	bool _stubbed(const String &p_method, const Array &p_args, Variant &r_value) const;
	Variant _data(const String &p_op, const Array &p_args);
	Variant _board(const String &p_op, const Array &p_args);
	String _sha256(const String &p_text) const;
	String _hmac(const String &p_key, const String &p_text) const;
	static String _b64(const PackedByteArray &p_bytes);
	static PackedByteArray _b64_decode(const String &p_text);
	bool _http_host_allowed(const String &p_url) const;

protected:
	static void _bind_methods();

public:
	void set_kind(const String &p_kind) { kind = p_kind; }
	String get_kind() const { return kind; }
	void set_pack_dir(const String &p_dir) { pack_dir = p_dir; }
	void set_stubber(const Variant &p_stubber);
	void set_http_reply(const Dictionary &p_reply) { http_reply = p_reply; }
	void set_secret(const String &p_name, const String &p_value);
	void set_config_value(const String &p_name, const Variant &p_value);
	void set_http_allow(const PackedStringArray &p_hosts, bool p_enabled);
	void set_boards(const PackedStringArray &p_names) { board_names = p_names; }

	void begin_callback();
	void commit_callback();
	void rollback_callback();

	Variant invoke(const String &p_name, const Array &p_args);
	String require_source(const String &p_name) const;
	PackedStringArray validate_sapi_dir(const String &p_dir) const;
	PackedStringArray validate_lobby_dir(const String &p_dir) const;
	Dictionary run_file(const String &p_path, bool p_test);
	Dictionary run_tests(const String &p_dir);
	Dictionary eval(const String &p_source);
};
