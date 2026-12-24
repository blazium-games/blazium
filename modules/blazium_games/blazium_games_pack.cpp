/**************************************************************************/
/*  blazium_games_pack.cpp                                                */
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

#include "blazium_games_pack.h"

#include "core/crypto/crypto_core.h"
#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "core/io/json.h"
#include "core/object/class_db.h"
#include "core/os/os.h"

#include "modules/luau_module/lua_state.h"
#include "modules/modules_enabled.gen.h"

#ifdef MODULE_AUTOWORK_ENABLED
#include "modules/autowork/autowork_stubber.h"
#endif

static const char *k_features[] = {
	"hub", "daily", "wheel", "chests", "quests", "leaderboards", "competitions", "economy", "lives", "meta", nullptr
};
static const char *k_capabilities[] = {
	"items", "progress", "inbox", "profiles", "lobby", "lobby_data", nullptr
};

static bool name_in(const char *const *p_list, const String &p_name) {
	for (int i = 0; p_list[i]; i++) {
		if (p_name == p_list[i]) {
			return true;
		}
	}
	return false;
}

static bool logic_name_ok(const String &p_name) {
	if (p_name.is_empty() || p_name.length() > 64) {
		return false;
	}
	for (int i = 0; i < p_name.length(); i++) {
		const char32_t c = p_name[i];
		const bool ok = (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_' || c == '-';
		if (!ok) {
			return false;
		}
	}
	return true;
}

void BlaziumGamesPackHost::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_kind", "kind"), &BlaziumGamesPackHost::set_kind);
	ClassDB::bind_method(D_METHOD("get_kind"), &BlaziumGamesPackHost::get_kind);
	ClassDB::bind_method(D_METHOD("set_pack_dir", "dir"), &BlaziumGamesPackHost::set_pack_dir);
	ClassDB::bind_method(D_METHOD("set_stubber", "stubber"), &BlaziumGamesPackHost::set_stubber);
	ClassDB::bind_method(D_METHOD("set_http_reply", "reply"), &BlaziumGamesPackHost::set_http_reply);
	ClassDB::bind_method(D_METHOD("set_secret", "name", "value"), &BlaziumGamesPackHost::set_secret);
	ClassDB::bind_method(D_METHOD("set_config_value", "name", "value"), &BlaziumGamesPackHost::set_config_value);
	ClassDB::bind_method(D_METHOD("set_http_allow", "hosts", "enabled"), &BlaziumGamesPackHost::set_http_allow);
	ClassDB::bind_method(D_METHOD("set_boards", "names"), &BlaziumGamesPackHost::set_boards);
	ClassDB::bind_method(D_METHOD("begin_callback"), &BlaziumGamesPackHost::begin_callback);
	ClassDB::bind_method(D_METHOD("commit_callback"), &BlaziumGamesPackHost::commit_callback);
	ClassDB::bind_method(D_METHOD("rollback_callback"), &BlaziumGamesPackHost::rollback_callback);
	ClassDB::bind_method(D_METHOD("invoke", "name", "args"), &BlaziumGamesPackHost::invoke);
	ClassDB::bind_method(D_METHOD("require_source", "name"), &BlaziumGamesPackHost::require_source);
	ClassDB::bind_method(D_METHOD("validate_sapi_dir", "dir"), &BlaziumGamesPackHost::validate_sapi_dir);
	ClassDB::bind_method(D_METHOD("validate_lobby_dir", "dir"), &BlaziumGamesPackHost::validate_lobby_dir);
	ClassDB::bind_method(D_METHOD("run_file", "path", "test"), &BlaziumGamesPackHost::run_file);
	ClassDB::bind_method(D_METHOD("run_tests", "dir"), &BlaziumGamesPackHost::run_tests);
	ClassDB::bind_method(D_METHOD("eval", "source"), &BlaziumGamesPackHost::eval);
}

void BlaziumGamesPackHost::set_stubber(const Variant &p_stubber) {
	stubber = p_stubber.get_type() == Variant::OBJECT ? (Object *)p_stubber : nullptr;
}

void BlaziumGamesPackHost::set_secret(const String &p_name, const String &p_value) {
	secrets[p_name] = p_value;
}

void BlaziumGamesPackHost::set_config_value(const String &p_name, const Variant &p_value) {
	config_values[p_name] = p_value;
}

void BlaziumGamesPackHost::set_http_allow(const PackedStringArray &p_hosts, bool p_enabled) {
	allowed_http = p_hosts;
	http_allowed = p_enabled;
}

void BlaziumGamesPackHost::begin_callback() {
	in_callback = true;
	callback_failed = false;
	pending = Dictionary();
}

void BlaziumGamesPackHost::commit_callback() {
	if (!callback_failed) {
		const Array keys = pending.keys();
		for (int i = 0; i < keys.size(); i++) {
			data_store[keys[i]] = pending[keys[i]];
		}
	}
	pending = Dictionary();
	in_callback = false;
	callback_failed = false;
}

void BlaziumGamesPackHost::rollback_callback() {
	callback_failed = true;
	commit_callback();
}

Dictionary BlaziumGamesPackHost::_raise(const String &p_code, const String &p_message, const String &p_scope) const {
	Dictionary err;
	err["ok"] = false;
	err["code"] = p_code;
	err["message"] = p_message;
	if (!p_scope.is_empty()) {
		err["scope"] = p_scope;
	}
	Dictionary wrap;
	wrap["__raise"] = true;
	wrap["err"] = err;
	return wrap;
}

bool BlaziumGamesPackHost::_stubbed(const String &p_method, const Array &p_args, Variant &r_value) const {
#ifdef MODULE_AUTOWORK_ENABLED
	if (stubber == nullptr) {
		return false;
	}
	AutoworkStubber *stub = Object::cast_to<AutoworkStubber>(stubber);
	if (stub == nullptr) {
		return false;
	}
	if (stub->should_call_super(this, StringName(p_method), p_args)) {
		return false;
	}
	if (!stub->has_return(this, StringName(p_method), p_args)) {
		return false;
	}
	r_value = stub->get_return(this, StringName(p_method), p_args);
	return true;
#else
	(void)p_method;
	(void)p_args;
	(void)r_value;
	return false;
#endif
}

Dictionary BlaziumGamesPackHost::_cell(const String &p_scope, bool p_pending) {
	const Dictionary &src = (p_pending && pending.has(p_scope)) ? (Dictionary)pending[p_scope] : (data_store.has(p_scope) ? (Dictionary)data_store[p_scope] : Dictionary());
	return src;
}

void BlaziumGamesPackHost::_put_cell(const String &p_scope, const Dictionary &p_cell, bool p_pending) {
	if (p_pending && in_callback) {
		pending[p_scope] = p_cell;
	} else {
		data_store[p_scope] = p_cell;
	}
}

Variant BlaziumGamesPackHost::_data(const String &p_op, const Array &p_args) {
	if (p_args.size() < 1 || p_args[0].get_type() != Variant::STRING) {
		return _raise("bad_value", "scope is required", "data");
	}
	const String scope = p_args[0];
	Dictionary cell = _cell(scope, in_callback);
	if (p_op == "get") {
		if (p_args.size() < 2) {
			return _raise("bad_value", "key is required", "data");
		}
		const String key = p_args[1];
		Dictionary row = cell.get(key, Dictionary());
		return row.get("value", Variant());
	}
	if (p_op == "get_versioned") {
		const String key = p_args.size() > 1 ? String(p_args[1]) : String();
		Dictionary row = cell.get(key, Dictionary());
		Array both;
		both.push_back(row.get("value", Variant()));
		both.push_back((int)row.get("version", 0));
		return both;
	}
	if (p_op == "get_many") {
		Dictionary out;
		Array keys = p_args.size() > 1 ? Array(p_args[1]) : Array();
		for (int i = 0; i < keys.size() && i < 100; i++) {
			Dictionary row = cell.get(keys[i], Dictionary());
			out[keys[i]] = row.get("value", Variant());
		}
		return out;
	}
	if (p_op == "set" || p_op == "delete") {
		if (p_args.size() < 2) {
			return _raise("bad_value", "key is required", "data");
		}
		const String key = p_args[1];
		const bool drop = p_op == "delete" || (p_args.size() > 2 && p_args[2].get_type() == Variant::NIL);
		if (drop) {
			cell.erase(key);
		} else {
			Dictionary row = cell.get(key, Dictionary());
			row["value"] = p_args[2];
			row["version"] = (int)row.get("version", 0) + 1;
			cell[key] = row;
		}
		_put_cell(scope, cell, in_callback);
		return Variant();
	}
	if (p_op == "incr") {
		const String key = p_args.size() > 1 ? String(p_args[1]) : String();
		const double delta = p_args.size() > 2 && p_args[2].get_type() != Variant::NIL ? (double)p_args[2] : 1.0;
		Dictionary row = cell.get(key, Dictionary());
		const double next = (double)row.get("value", 0) + delta;
		row["value"] = next;
		row["version"] = (int)row.get("version", 0) + 1;
		cell[key] = row;
		_put_cell(scope, cell, in_callback);
		return next;
	}
	if (p_op == "cas") {
		if (p_args.size() < 4) {
			return _raise("bad_value", "cas needs key, version, value", "data");
		}
		const String key = p_args[1];
		const int version = (int)p_args[2];
		Dictionary row = cell.get(key, Dictionary());
		if ((int)row.get("version", 0) != version) {
			return false;
		}
		row["value"] = p_args[3];
		row["version"] = version + 1;
		cell[key] = row;
		_put_cell(scope, cell, in_callback);
		return true;
	}
	if (p_op == "list") {
		String prefix;
		String after;
		int limit = 100;
		if (p_args.size() > 1 && p_args[1].get_type() == Variant::DICTIONARY) {
			Dictionary opt = p_args[1];
			prefix = opt.get("prefix", "");
			after = opt.get("after", "");
			limit = (int)opt.get("limit", 100);
		}
		Array rows;
		Array keys = cell.keys();
		keys.sort();
		for (int i = 0; i < keys.size() && rows.size() < limit; i++) {
			const String key = keys[i];
			if (!prefix.is_empty() && !key.begins_with(prefix)) {
				continue;
			}
			if (!after.is_empty() && key <= after) {
				continue;
			}
			Dictionary row = cell[key];
			Dictionary item;
			item["key"] = key;
			item["value"] = row.get("value", Variant());
			rows.push_back(item);
		}
		Array both;
		both.push_back(rows);
		both.push_back(Variant());
		return both;
	}
	return _raise("bad_value", "unknown data op", "data");
}

Variant BlaziumGamesPackHost::_board(const String &p_op, const Array &p_args) {
	if (p_args.is_empty() || p_args[0].get_type() != Variant::STRING) {
		return _raise("bad_value", "board name is required", "board");
	}
	const String name = p_args[0];
	if (kind == "lobby" && board_names.size() > 0 && !board_names.has(name)) {
		return _raise("not_declared", "board is not in blazium.json", "board");
	}
	Dictionary table = boards.get(name, Dictionary());
	if (p_op == "submit") {
		if (p_args.size() < 2) {
			return _raise("bad_value", "score is required", "board");
		}
		const double score = (double)p_args[1];
		String user = "player";
		String mode = "best";
		if (p_args.size() > 2 && p_args[2].get_type() == Variant::DICTIONARY) {
			Dictionary opt = p_args[2];
			user = opt.get("user", user);
			mode = opt.get("mode", mode);
		}
		Dictionary prev = table.get(user, Dictionary());
		double kept = score;
		if (prev.has("score")) {
			const double old = (double)prev["score"];
			if (mode == "best") {
				kept = MAX(old, score);
			} else if (mode == "lowest") {
				kept = MIN(old, score);
			} else if (mode == "sum") {
				kept = old + score;
			}
		}
		prev["score"] = kept;
		prev["user"] = user;
		table[user] = prev;
		boards[name] = table;
		return Variant();
	}
	if (p_op == "count") {
		return table.size();
	}
	if (p_op == "reset") {
		boards.erase(name);
		return Variant();
	}
	struct Row {
		String user;
		double score = 0;
	};
	Vector<Row> rows;
	const Array users = table.keys();
	for (int i = 0; i < users.size(); i++) {
		Dictionary rec = table[users[i]];
		Row row;
		row.user = users[i];
		row.score = (double)rec.get("score", 0);
		rows.push_back(row);
	}
	for (int i = 1; i < rows.size(); i++) {
		Row key = rows[i];
		int j = i - 1;
		while (j >= 0 && rows[j].score < key.score) {
			rows.ptrw()[j + 1] = rows[j];
			j--;
		}
		rows.ptrw()[j + 1] = key;
	}
	auto entry = [](const Row &row, int rank) {
		Dictionary item;
		item["rank"] = rank;
		item["user"] = row.user;
		item["score"] = row.score;
		return item;
	};
	if (p_op == "rank") {
		const String user = p_args.size() > 1 ? String(p_args[1]) : String("player");
		for (int i = 0; i < rows.size(); i++) {
			if (rows[i].user == user) {
				Array both;
				both.push_back(i + 1);
				both.push_back(rows[i].score);
				return both;
			}
		}
		Array both;
		both.push_back(Variant());
		both.push_back(Variant());
		return both;
	}
	int offset = 0;
	int limit = rows.size();
	if (p_op == "top") {
		limit = p_args.size() > 1 && p_args[1].get_type() != Variant::NIL ? (int)p_args[1] : rows.size();
		if (p_args.size() > 2 && p_args[2].get_type() == Variant::DICTIONARY) {
			offset = (int)Dictionary(p_args[2]).get("offset", 0);
		}
	}
	Array out;
	for (int i = offset; i < rows.size() && out.size() < limit; i++) {
		out.push_back(entry(rows[i], i + 1));
	}
	return out;
}

String BlaziumGamesPackHost::_sha256(const String &p_text) const {
	const CharString utf8 = p_text.utf8();
	unsigned char hash[32];
	CryptoCore::sha256((const uint8_t *)utf8.get_data(), utf8.length(), hash);
	String hex;
	for (int i = 0; i < 32; i++) {
		hex += vformat("%02x", hash[i]);
	}
	return hex;
}

String BlaziumGamesPackHost::_hmac(const String &p_key, const String &p_text) const {
	PackedByteArray key = p_key.to_utf8_buffer();
	if (key.size() > 64) {
		unsigned char hashed[32];
		CryptoCore::sha256(key.ptr(), key.size(), hashed);
		key.resize(32);
		memcpy(key.ptrw(), hashed, 32);
	}
	PackedByteArray ipad;
	PackedByteArray opad;
	ipad.resize(64);
	opad.resize(64);
	for (int i = 0; i < 64; i++) {
		const uint8_t b = i < key.size() ? key[i] : 0;
		ipad.ptrw()[i] = b ^ 0x36;
		opad.ptrw()[i] = b ^ 0x5c;
	}
	ipad.append_array(p_text.to_utf8_buffer());
	unsigned char inner[32];
	CryptoCore::sha256(ipad.ptr(), ipad.size(), inner);
	PackedByteArray inner_bytes;
	inner_bytes.resize(32);
	memcpy(inner_bytes.ptrw(), inner, 32);
	opad.append_array(inner_bytes);
	unsigned char outer[32];
	CryptoCore::sha256(opad.ptr(), opad.size(), outer);
	String hex;
	for (int i = 0; i < 32; i++) {
		hex += vformat("%02x", outer[i]);
	}
	return hex;
}

String BlaziumGamesPackHost::_b64(const PackedByteArray &p_bytes) {
	static const char *table = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
	String out;
	int val = 0;
	int valb = -6;
	for (int i = 0; i < p_bytes.size(); i++) {
		val = (val << 8) + p_bytes[i];
		valb += 8;
		while (valb >= 0) {
			out += table[(val >> valb) & 0x3F];
			valb -= 6;
		}
	}
	if (valb > -6) {
		out += table[((val << 8) >> (valb + 8)) & 0x3F];
	}
	while (out.length() % 4) {
		out += "=";
	}
	return out;
}

PackedByteArray BlaziumGamesPackHost::_b64_decode(const String &p_text) {
	PackedByteArray out;
	int val = 0;
	int valb = -8;
	for (int i = 0; i < p_text.length(); i++) {
		const char32_t c = p_text[i];
		int d = -1;
		if (c >= 'A' && c <= 'Z') {
			d = c - 'A';
		} else if (c >= 'a' && c <= 'z') {
			d = c - 'a' + 26;
		} else if (c >= '0' && c <= '9') {
			d = c - '0' + 52;
		} else if (c == '+') {
			d = 62;
		} else if (c == '/') {
			d = 63;
		} else {
			continue;
		}
		val = (val << 6) + d;
		valb += 6;
		if (valb >= 0) {
			out.push_back((val >> valb) & 0xFF);
			valb -= 8;
		}
	}
	return out;
}

bool BlaziumGamesPackHost::_http_host_allowed(const String &p_url) const {
	if (!http_allowed) {
		return false;
	}
	if (allowed_http.is_empty()) {
		return false;
	}
	for (int i = 0; i < allowed_http.size(); i++) {
		if (p_url.contains(allowed_http[i])) {
			return true;
		}
	}
	return false;
}

Variant BlaziumGamesPackHost::invoke(const String &p_name, const Array &p_args) {
	Variant stubbed;
	if (_stubbed(p_name, p_args, stubbed)) {
		return stubbed;
	}
	if (p_name == "api.http" || p_name == "system.http_request") {
		String url;
		if (!p_args.is_empty()) {
			url = p_args[0].get_type() == Variant::DICTIONARY ? String(Dictionary(p_args[0]).get("url", "")) : String(p_args[0]);
		}
		if (p_name == "system.http_request" && !http_allowed) {
			return _raise("http_disabled", "http is not in uses", "http");
		}
		if (p_name == "system.http_request" && !_http_host_allowed(url)) {
			return _raise("not_declared", "host is not in http.allow", "http");
		}
		Array logged = http_log.get("urls", Array());
		logged.push_back(url);
		http_log["urls"] = logged;
		Dictionary reply = http_reply;
		if (reply.is_empty()) {
			reply["ok"] = true;
			reply["status"] = 200;
			reply["body"] = "{}";
			reply["headers"] = Dictionary();
			reply["json"] = Dictionary();
		}
		return reply;
	}
	if (p_name.begins_with("data.")) {
		return _data(p_name.substr(5), p_args);
	}
	if (p_name.begins_with("board.")) {
		return _board(p_name.substr(6), p_args);
	}
	if (p_name == "secrets.get") {
		if (p_args.is_empty()) {
			return _raise("bad_value", "name is required", "secrets");
		}
		return secrets.get(p_args[0], Variant());
	}
	if (p_name == "config.get") {
		if (p_args.is_empty()) {
			return _raise("bad_value", "name is required", "config");
		}
		if (p_args.size() > 1 && !config_values.has(p_args[0])) {
			return p_args[1];
		}
		return config_values.get(p_args[0], Variant());
	}
	if (p_name == "progress.unlock" || p_name == "progress.stat" || p_name == "progress.event" || p_name == "lobby.unlock_achievement" || p_name == "lobby.set_stat" || p_name == "lobby.record_event" || p_name == "lobby.set_presence" || p_name == "items.grant") {
		Array recorded = progress.get(p_name, Array());
		recorded.push_back(p_args.duplicate());
		progress[p_name] = recorded;
		if (p_name == "items.grant") {
			Array owned = items.get("owned", Array());
			owned.push_back(p_args.is_empty() ? Variant() : p_args[0]);
			items["owned"] = owned;
		}
		return p_name == "lobby.unlock_achievement" || p_name.begins_with("lobby.set") || p_name == "lobby.record_event" || p_name == "lobby.set_presence" ? Variant(true) : Variant();
	}
	if (p_name == "items.list") {
		return items.get("owned", Array());
	}
	if (p_name == "webhook.send") {
		Array recorded = logs.get("webhook", Array());
		recorded.push_back(p_args.duplicate());
		logs["webhook"] = recorded;
		return Variant();
	}
	if (p_name.begins_with("log.")) {
		Array recorded = logs.get(p_name, Array());
		recorded.push_back(p_args.is_empty() ? Variant() : p_args[0]);
		logs[p_name] = recorded;
		return Variant();
	}
	if (p_name == "api.call") {
		return Dictionary();
	}
	if (p_name == "api.json.encode" || p_name == "std.json.encode" || p_name == "system.encode_json") {
		return JSON::stringify(p_args.is_empty() ? Variant() : p_args[0]);
	}
	if (p_name == "api.json.decode" || p_name == "std.json.decode" || p_name == "system.decode_json") {
		return JSON::parse_string(p_args.is_empty() ? String() : String(p_args[0]));
	}
	if (p_name == "std.time.now") {
		return clock_sec;
	}
	if (p_name == "std.time.now_ms" || p_name == "system.get_time_since_epoch") {
		return clock_sec * 1000;
	}
	if (p_name == "t.clock.set") {
		clock_sec = p_args.is_empty() ? clock_sec : (int64_t)p_args[0];
		return Variant();
	}
	if (p_name == "t.clock.advance") {
		clock_sec += p_args.is_empty() ? 0 : (int64_t)p_args[0];
		return Variant();
	}
	if (p_name == "t.clock.now") {
		return clock_sec;
	}
	if (p_name == "std.time.date" || p_name == "std.time.iso" || p_name == "std.time.start_of_day" || p_name == "std.time.start_of_week" || p_name == "std.time.start_of_month" || p_name == "std.time.add_days") {
		int64_t t = p_args.is_empty() || p_args[0].get_type() == Variant::NIL ? clock_sec : (int64_t)p_args[0];
		if (p_name == "std.time.add_days") {
			const int64_t days = p_args.size() > 1 ? (int64_t)p_args[1] : 0;
			return t + days * 86400;
		}
		if (p_name == "std.time.iso") {
			return String::num_int64(t);
		}
		if (p_name == "std.time.date") {
			Dictionary date;
			date["year"] = 2023;
			date["month"] = 11;
			date["day"] = 14;
			date["hour"] = 0;
			date["min"] = 0;
			date["sec"] = (int)(t % 60);
			date["wday"] = 2;
			date["yday"] = 318;
			return date;
		}
		return t - (t % 86400);
	}
	if (p_name == "std.crypto.sha256") {
		return _sha256(p_args.is_empty() ? String() : String(p_args[0]));
	}
	if (p_name == "std.crypto.hmac_sha256") {
		if (p_args.size() < 2) {
			return _raise("bad_value", "hmac needs key and text", "crypto");
		}
		return _hmac(p_args[0], p_args[1]);
	}
	if (p_name == "std.crypto.uuid" || p_name == "std.crypto.random_hex") {
		const int n = p_name == "std.crypto.uuid" ? 16 : (p_args.is_empty() ? 16 : (int)p_args[0]);
		PackedByteArray bytes;
		bytes.resize(MAX(n, 1));
		OS::get_singleton()->get_entropy(bytes.ptrw(), bytes.size());
		String hex;
		for (int i = 0; i < bytes.size(); i++) {
			hex += vformat("%02x", bytes[i]);
		}
		return hex;
	}
	if (p_name == "std.crypto.equal") {
		if (p_args.size() < 2) {
			return false;
		}
		const String a = p_args[0];
		const String b = p_args[1];
		const int n = MAX(a.length(), b.length());
		int diff = a.length() ^ b.length();
		for (int i = 0; i < n; i++) {
			const char32_t ca = i < a.length() ? a[i] : 0;
			const char32_t cb = i < b.length() ? b[i] : 0;
			diff |= ca ^ cb;
		}
		return diff == 0;
	}
	if (p_name == "std.crypto.base64_encode") {
		return _b64(p_args.is_empty() ? PackedByteArray() : String(p_args[0]).to_utf8_buffer());
	}
	if (p_name == "std.crypto.base64_decode") {
		const PackedByteArray decoded = _b64_decode(p_args.is_empty() ? String() : String(p_args[0]));
		return String::utf8((const char *)decoded.ptr(), decoded.size());
	}
	if (p_name == "std.random.int") {
		if (p_args.is_empty()) {
			return 0;
		}
		return p_args[0];
	}
	if (p_name == "std.random.float") {
		return 0.5;
	}
	if (p_name == "std.random.pick") {
		Array list = p_args.size() > 1 ? Array(p_args[1]) : Array();
		return list.is_empty() ? Variant() : list[0];
	}
	if (p_name == "std.random.shuffle") {
		if (p_args.size() > 1) {
			return p_args[1];
		}
		return Array();
	}
	if (p_name == "std.validate") {
		if (p_args.size() < 2 || p_args[1].get_type() != Variant::DICTIONARY) {
			Array both;
			both.push_back(false);
			both.push_back(String("schema is required"));
			return both;
		}
		Dictionary schema = p_args[1];
		const String type = schema.get("type", "any");
		bool ok = true;
		if (type == "string" && p_args[0].get_type() != Variant::STRING) {
			ok = false;
		}
		if (type == "number" && p_args[0].get_type() != Variant::FLOAT && p_args[0].get_type() != Variant::INT) {
			ok = false;
		}
		if (ok && schema.has("min") && (double)p_args[0] < (double)schema["min"]) {
			ok = false;
		}
		Array both;
		both.push_back(ok);
		both.push_back(ok ? Variant() : Variant(String("invalid")));
		return both;
	}
	if (p_name == "std.ratelimit") {
		rate_counts += 1;
		const int limit = p_args.size() > 1 ? (int)p_args[1] : 1;
		return rate_counts <= limit;
	}
	if (p_name == "lobby.list") {
		return lobby_state.get("list", Array());
	}
	if (p_name == "lobby.get" || p_name == "lobby.broadcast" || p_name == "lobby.send_user" || p_name == "lobby.kick" || p_name == "lobby.set_data" || p_name == "lobby.call" || p_name == "lobby.ban" || p_name == "lobby.analytics") {
		Dictionary rec = lobby_state.get(p_name, Dictionary());
		rec["args"] = p_args.duplicate();
		lobby_state[p_name] = rec;
		if (p_name == "lobby.broadcast") {
			Dictionary out;
			out["players"] = 1;
			return out;
		}
		if (p_name == "lobby.send_user") {
			Dictionary out;
			out["lobby_id"] = String("lobby");
			return out;
		}
		if (p_name == "lobby.get") {
			Dictionary out = lobby_state.get("summary", Dictionary());
			if (out.is_empty()) {
				out["id"] = p_args.is_empty() ? String("lobby") : String(p_args[0]);
				out["players"] = 1;
			}
			return out;
		}
		return true;
	}
	if (p_name == "lobby.get_members") {
		Array members;
		members.push_back("player");
		return members;
	}
	if (p_name == "user.get_id") {
		return String("player");
	}
	if (p_name == "user.get_data" || p_name == "lobby.get_data") {
		Dictionary bag = lobby_state.get("bag", Dictionary());
		return bag.get(p_args.is_empty() ? Variant() : p_args[0], Variant());
	}
	if (p_name == "user.set_data" || p_name == "lobby.set_state" || p_name == "lobby.set_max_players" || p_name == "lobby.start_timer" || p_name == "lobby.set_turn_order" || p_name == "lobby.rotate_turn_to" || p_name == "lobby.skip_turn" || p_name == "lobby.end_turn" || p_name == "lobby.is_banned") {
		lobby_state[p_name] = p_args.duplicate();
		if (p_name == "user.set_data" || p_name == "lobby.get_data") {
			Dictionary bag = lobby_state.get("bag", Dictionary());
			if (p_args.size() > 1) {
				bag[p_args[0]] = p_args[1];
			}
			lobby_state["bag"] = bag;
		}
		return p_name == "lobby.is_banned" ? false : true;
	}
	if (p_name == "system.read_file_as_string") {
		return Variant();
	}
	if (p_name == "sapi.call" || p_name == "sapi.read") {
		Dictionary result;
		result["ok"] = true;
		result["status"] = 200;
		result["body"] = Dictionary();
		return result;
	}
	if (p_name == "_lobby_rpc_register") {
		if (p_args.size() > 0) {
			rpc_handlers[p_args[0]] = true;
		}
		return Variant();
	}
	if (p_name == "_lobby_get_current") {
		Dictionary lobby;
		lobby["id"] = "lobby";
		return lobby;
	}
	if (p_name == "t.pass") {
		tests_passed += 1;
		return Variant();
	}
	if (p_name == "t.fail") {
		tests_failed += 1;
		Array recorded = logs.get("fail", Array());
		recorded.push_back(p_args.is_empty() ? Variant() : p_args[0]);
		logs["fail"] = recorded;
		return Variant();
	}
	if (p_name == "print" || p_name == "t.eq" || p_name == "t.ok" || p_name == "t.call") {
		return Variant();
	}
	return _raise("bad_value", "unknown call " + p_name);
}

String BlaziumGamesPackHost::require_source(const String &p_name) const {
	if (pack_dir.is_empty()) {
		return String();
	}
	String rel = p_name.replace(".", "/");
	if (rel.contains("..")) {
		return String();
	}
	const String path = pack_dir.path_join(rel + ".luau");
	if (!FileAccess::exists(path)) {
		return String();
	}
	return FileAccess::get_file_as_string(path);
}

PackedStringArray BlaziumGamesPackHost::validate_sapi_dir(const String &p_dir) const {
	PackedStringArray errors;
	Ref<DirAccess> dir = DirAccess::open(p_dir);
	if (dir.is_null()) {
		errors.push_back("directory missing");
		return errors;
	}
	dir->list_dir_begin();
	for (String name = dir->get_next(); !name.is_empty(); name = dir->get_next()) {
		if (dir->current_is_dir() || name.begins_with(".")) {
			continue;
		}
		if (!name.ends_with(".luau") && !name.ends_with(".lua")) {
			continue;
		}
		if (name.ends_with(".test.luau") || name.ends_with(".test.lua")) {
			continue;
		}
		const String stem = name.get_basename();
		if (!logic_name_ok(stem)) {
			errors.push_back(name + " is not a logic name");
		}
		if (name_in(k_features, stem)) {
			errors.push_back(stem + " is a feature id");
		}
		if (name_in(k_capabilities, stem)) {
			errors.push_back(stem + " is a capability id");
		}
	}
	return errors;
}

PackedStringArray BlaziumGamesPackHost::validate_lobby_dir(const String &p_dir) const {
	PackedStringArray errors;
	int64_t bytes = 0;
	Ref<DirAccess> dir = DirAccess::open(p_dir);
	if (dir.is_null()) {
		errors.push_back("directory missing");
		return errors;
	}
	dir->list_dir_begin();
	for (String name = dir->get_next(); !name.is_empty(); name = dir->get_next()) {
		if (dir->current_is_dir() || name.begins_with(".") || name.ends_with(".uid")) {
			continue;
		}
		if (name.ends_with(".luau") || name.ends_with(".lua")) {
			bytes += FileAccess::get_file_as_bytes(p_dir.path_join(name)).size();
		} else if (name != "blazium.json") {
			errors.push_back(name + " is not a lobby pack file");
		}
	}
	if (bytes > 2 * 1024 * 1024) {
		errors.push_back("lua source is over 2 MiB");
	}
	const String manifest_path = p_dir.path_join("blazium.json");
	if (FileAccess::exists(manifest_path)) {
		const PackedByteArray raw = FileAccess::get_file_as_bytes(manifest_path);
		if (raw.size() > 16 * 1024) {
			errors.push_back("blazium.json is over 16 KiB");
		}
		Variant parsed = JSON::parse_string(String::utf8((const char *)raw.ptr(), raw.size()));
		if (parsed.get_type() != Variant::DICTIONARY) {
			errors.push_back("blazium.json is not an object");
		} else {
			Dictionary doc = parsed;
			if (doc.has("uses") && doc["uses"].get_type() == Variant::ARRAY) {
				Array uses = doc["uses"];
				for (int i = 0; i < uses.size(); i++) {
					const String use = uses[i];
					if (use != "config" && use != "secrets" && use != "sapi" && use != "http") {
						errors.push_back("unknown uses entry " + use);
					}
				}
			}
		}
	}
	return errors;
}

static const char *k_bootstrap = R"lua(
local host = _bg_host
local function call(name, args)
  local result = host.invoke(name, args or {})
  if type(result) == "table" and result.__raise then
    error(result.err)
  end
  return result
end
local function scope(id)
  local s = {}
  function s:get(key) return call("data.get", {id, key}) end
  function s:get_versioned(key)
    local both = call("data.get_versioned", {id, key})
    return both[1], both[2]
  end
  function s:get_many(keys) return call("data.get_many", {id, keys}) end
  function s:set(key, value) return call("data.set", {id, key, value}) end
  function s:delete(key) return call("data.delete", {id, key}) end
  function s:incr(key, delta) return call("data.incr", {id, key, delta}) end
  function s:cas(key, version, value) return call("data.cas", {id, key, version, value}) end
  function s:list(options)
    local both = call("data.list", {id, options})
    return both[1], both[2]
  end
  return s
end
local function make_board(name)
  local b = {}
  function b:submit(score, options) return call("board.submit", {name, score, options}) end
  function b:top(limit, options) return call("board.top", {name, limit, options}) end
  function b:rank(user) local both = call("board.rank", {name, user}); return both[1], both[2] end
  function b:around(user, radius) return call("board.around", {name, user, radius}) end
  function b:count() return call("board.count", {name}) end
  function b:reset() return call("board.reset", {name}) end
  return b
end
if _bg_kind == "sapi" then
  data = { global = scope("global"), channel = function(id) return scope("channel:" .. tostring(id)) end, user = function(id) return scope("user:" .. tostring(id)) end }
  secrets = { get = function(name) return call("secrets.get", {name}) end }
  config = { get = function(name, default) return call("config.get", {name, default}) end }
  progress = { unlock = function(slug) return call("progress.unlock", {slug}) end, stat = function(slug, value, mode) return call("progress.stat", {slug, value, mode}) end, event = function(name, props) return call("progress.event", {name, props}) end }
  items = { grant = function(slug, count) return call("items.grant", {slug, count}) end, list = function() return call("items.list", {}) end }
  webhook = { send = function(url, body) return call("webhook.send", {url, body}) end }
  lobby = { list = function(opts) return call("lobby.list", {opts}) end, get = function(id) return call("lobby.get", {id}) end, broadcast = function(id, payload) return call("lobby.broadcast", {id, payload}) end, send_user = function(user, payload) return call("lobby.send_user", {user, payload}) end, kick = function(id, user) return call("lobby.kick", {id, user}) end, set_data = function(id, key, value) return call("lobby.set_data", {id, key, value}) end, call = function(id, user, name, payload) return call("lobby.call", {id, user, name, payload}) end }
  log = { debug = function(m) return call("log.debug", {m}) end, info = function(m) return call("log.info", {m}) end, warn = function(m) return call("log.warn", {m}) end, error = function(m) return call("log.error", {m}) end }
  api = { game = "game", channel = "preview", plan = "free", request_id = "preview", http = function(req) return call("api.http", {req}) end, call = function(logic, req) return call("api.call", {logic, req}) end, json = { encode = function(v) return call("api.json.encode", {v}) end, decode = function(s) return call("api.json.decode", {s}) end } }
else
  User = { get_id = function() return call("user.get_id", {}) end, set_data = function(k, v) return call("user.set_data", {k, v}) end, get_data = function(k) return call("user.get_data", {k}) end }
  Lobby = { broadcast = function(p) return call("lobby.broadcast", {p}) end, set_state = function(s) return call("lobby.set_state", {s}) end, get_members = function() return call("lobby.get_members", {}) end, kick = function(id) return call("lobby.kick", {id}) end, ban = function(id) return call("lobby.ban", {id}) end, is_banned = function(id) return call("lobby.is_banned", {id}) end, set_turn_order = function(ids) return call("lobby.set_turn_order", {ids}) end, rotate_turn_to = function(id) return call("lobby.rotate_turn_to", {id}) end, skip_turn = function() return call("lobby.skip_turn", {}) end, end_turn = function() return call("lobby.end_turn", {}) end, get_data = function(k) return call("lobby.get_data", {k}) end, set_data = function(k, v) return call("lobby.set_data", {k, v}) end, set_max_players = function(n) return call("lobby.set_max_players", {n}) end, start_timer = function(sec, name) return call("lobby.start_timer", {sec, name}) end, unlock_achievement = function(u, s) return call("lobby.unlock_achievement", {u, s}) end, set_stat = function(u, s, v) return call("lobby.set_stat", {u, s, v}) end, record_event = function(u, n) return call("lobby.record_event", {u, n}) end, analytics = function(n, p) return call("lobby.analytics", {n, p}) end, set_presence = function(u, s) return call("lobby.set_presence", {u, s}) end }
  system = { get_time_since_epoch = function() return call("system.get_time_since_epoch", {}) end, encode_json = function(v) return call("system.encode_json", {v}) end, decode_json = function(s) return call("system.decode_json", {s}) end, read_file_as_string = function(p) return call("system.read_file_as_string", {p}) end, http_request = function(url, headers, body, cb) local result = call("system.http_request", {url, headers, body}); if cb then cb(result) end; return result end }
  data = { global = scope("global"), game = scope("global"), channel = function(id) return scope("channel:" .. tostring(id)) end, user = function(id) return scope("user:" .. tostring(id)) end, lobby = scope("lobby") }
  secrets = { get = function(name) return call("secrets.get", {name}) end }
  config = { get = function(name, default) return call("config.get", {name, default}) end }
  sapi = { call = function(logic, options, cb) local result = call("sapi.call", {logic, options}); if cb then cb(result) end; return result end, read = function(scope_name, key, user, cb) local result = call("sapi.read", {scope_name, key, user}); if cb then cb(result) end; return result end }
  function _lobby_rpc_register(name, handler) return call("_lobby_rpc_register", {name}) end
  function _lobby_get_current() return call("_lobby_get_current", {}) end
end
board = make_board
std = {
  time = { now = function() return call("std.time.now", {}) end, now_ms = function() return call("std.time.now_ms", {}) end, date = function(t) return call("std.time.date", {t}) end, iso = function(t) return call("std.time.iso", {t}) end, start_of_day = function(t) return call("std.time.start_of_day", {t}) end, start_of_week = function(t) return call("std.time.start_of_week", {t}) end, start_of_month = function(t) return call("std.time.start_of_month", {t}) end, add_days = function(t, d) return call("std.time.add_days", {t, d}) end },
  crypto = { sha256 = function(s) return call("std.crypto.sha256", {s}) end, hmac_sha256 = function(k, s) return call("std.crypto.hmac_sha256", {k, s}) end, uuid = function() return call("std.crypto.uuid", {}) end, random_hex = function(n) return call("std.crypto.random_hex", {n}) end, equal = function(a, b) return call("std.crypto.equal", {a, b}) end, base64_encode = function(s) return call("std.crypto.base64_encode", {s}) end, base64_decode = function(s) return call("std.crypto.base64_decode", {s}) end },
  random = { int = function(a, b) return call("std.random.int", {a, b}) end, float = function() return call("std.random.float", {}) end, new = function(seed) local r = { seed = seed or 1 }; function r:int(a, b) return call("std.random.int", {a, b, self.seed}) end; function r:float() return call("std.random.float", {self.seed}) end; function r:pick(list) return call("std.random.pick", {self.seed, list}) end; function r:shuffle(list) return call("std.random.shuffle", {self.seed, list}) end; return r end },
  validate = function(value, schema) local both = call("std.validate", {value, schema}); return both[1], both[2] end,
  ratelimit = function(key, limit, window) return call("std.ratelimit", {key, limit, window}) end,
  json = { encode = function(v) return call("std.json.encode", {v}) end, decode = function(s) return call("std.json.decode", {s}) end },
}
if _bg_test then
  t = { clock = {} }
  function t.eq(a, b, msg) if a ~= b then call("t.fail", {msg or "not equal"}) else call("t.pass", {}) end end
  function t.ok(value, msg) if not value then call("t.fail", {msg or "not ok"}) else call("t.pass", {}) end end
  function t.call(mod, req, cb) local status, body = mod.handler(req or {}); if cb then cb(status, body) end; return status, body end
  function t.clock.set(unix) return call("t.clock.set", {unix}) end
  function t.clock.advance(sec) return call("t.clock.advance", {sec}) end
  function t.clock.now() return call("t.clock.now", {}) end
end
function print(...) return call("print", {...}) end
)lua";

Dictionary BlaziumGamesPackHost::eval(const String &p_source) {
	Dictionary out;
	tests_passed = 0;
	tests_failed = 0;
	Ref<luau_module::LuaState> state;
	state.instantiate();
	const BitField<luau_module::LuaState::LibraryFlags> libs = luau_module::LuaState::LIB_BASE | luau_module::LuaState::LIB_STRING | luau_module::LuaState::LIB_TABLE | luau_module::LuaState::LIB_MATH | luau_module::LuaState::LIB_BUFFER;
	state->open_libs(libs);
	state->push_variant(this);
	state->set_global(SNAME("_bg_host"));
	state->push_variant(kind.is_empty() ? String("sapi") : kind);
	state->set_global(SNAME("_bg_kind"));
	state->push_variant(true);
	state->set_global(SNAME("_bg_test"));
	if (state->do_string(String::utf8(k_bootstrap), "blazium_games_bootstrap") != luau_module::LuaState::STATUS_OK) {
		out["ok"] = false;
		out["error"] = String("bootstrap failed");
		return out;
	}
	state->sandbox();
	const luau_module::LuaState::Status status = state->do_string(p_source, "blazium_games_preview");
	out["ok"] = status == luau_module::LuaState::STATUS_OK;
	out["passed"] = tests_passed;
	out["failed"] = tests_failed;
	if (status != luau_module::LuaState::STATUS_OK) {
		out["error"] = String("runtime error");
	}
	return out;
}

Dictionary BlaziumGamesPackHost::run_file(const String &p_path, bool p_test) {
	if (!FileAccess::exists(p_path)) {
		Dictionary missing;
		missing["ok"] = false;
		missing["error"] = "missing";
		missing["path"] = p_path;
		missing["test"] = p_test;
		return missing;
	}
	Dictionary out = eval(FileAccess::get_file_as_string(p_path));
	out["path"] = p_path;
	out["test"] = p_test;
	return out;
}

Dictionary BlaziumGamesPackHost::run_tests(const String &p_dir) {
	Dictionary out;
	int passed = 0;
	int failed = 0;
	PackedStringArray files;
	Ref<DirAccess> dir = DirAccess::open(p_dir);
	if (dir.is_valid()) {
		dir->list_dir_begin();
		for (String name = dir->get_next(); !name.is_empty(); name = dir->get_next()) {
			if (name.ends_with(".test.luau") || name.ends_with(".test.lua")) {
				files.push_back(name);
				Dictionary one = run_file(p_dir.path_join(name), true);
				passed += (int)one.get("passed", 0);
				failed += (int)one.get("failed", 0);
				if (!bool(one.get("ok", false))) {
					failed += 1;
				}
			}
		}
	}
	out["files"] = files;
	out["passed"] = passed;
	out["failed"] = failed;
	return out;
}
