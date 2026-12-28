/**************************************************************************/
/*  blazium_games_connect.cpp                                             */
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

#include "blazium_games_connect.h"

#include "core/config/project_settings.h"
#include "core/crypto/crypto.h"
#include "core/crypto/crypto_core.h"
#include "core/io/http_client.h"
#include "core/io/json.h"
#include "core/os/os.h"

#if !defined(WEB_ENABLED)
#include "modules/websocket/websocket_peer.h"
#endif

namespace {

struct Connect {
	String game_uid;
	String cid;
	String secret;
	String jwt;
	String login_url;
	String user_code;
	String verification_url;
	String gate;
	String error;
	String state = "idle";
	bool sent_getid = false;
	bool http_mode = false;
	bool http_started = false;
	uint64_t http_next_ms = 0;
	String lobby_ticket;
	String lobby_id;
	bool lobby_authed = false;
	int lobby_seq = 1;
	String lobby_pending;
	String lobby_request_id;
#if !defined(WEB_ENABLED)
	Ref<WebSocketPeer> socket;
	Ref<WebSocketPeer> lobby;
#endif
};

Connect &session() {
	static Connect live;
	return live;
}

Dictionary snapshot() {
	Connect &live = session();
	Dictionary out;
	out["ok"] = live.error.is_empty();
	out["state"] = live.state;
	out["login_url"] = live.login_url;
	out["user_code"] = live.user_code;
	out["verification_url"] = live.verification_url;
	out["gate"] = live.gate;
	if (!live.jwt.is_empty()) {
		out["jwt"] = live.jwt;
		out["ok"] = true;
		out["state"] = "complete";
	}
	if (!live.error.is_empty()) {
		out["ok"] = false;
		out["code"] = "connect_failed";
		out["error"] = live.error;
	}
	return out;
}

#if !defined(WEB_ENABLED)

Dictionary parse_object(const String &p_body) {
	Variant parsed = JSON::parse_string(p_body);
	if (parsed.get_type() == Variant::DICTIONARY) {
		return parsed;
	}
	Dictionary wrapped;
	wrapped["text"] = p_body;
	return wrapped;
}

String field_of(const Dictionary &p_body, const String &p_key) {
	if (p_body.has(p_key)) {
		return String(p_body[p_key]);
	}
	if (p_body.has("data") && p_body["data"].get_type() == Variant::DICTIONARY) {
		Dictionary data = p_body["data"];
		if (data.has(p_key)) {
			return String(data[p_key]);
		}
	}
	return String();
}

String socket_text(const Ref<WebSocketPeer> &p_socket) {
	const uint8_t *buffer = nullptr;
	int size = 0;
	if (p_socket.is_null() || p_socket->get_packet(&buffer, size) != OK || buffer == nullptr || size <= 0) {
		return String();
	}
	return String::utf8(reinterpret_cast<const char *>(buffer), size);
}

bool exchange_bytes(const String &p_host, HTTPClient::Method p_method, const String &p_path, const Vector<String> &p_headers, const uint8_t *p_body, int p_body_size, uint64_t p_timeout_ms, const SafeFlag *p_cancel, int &r_status, String &r_body) {
	const auto stopped = [p_cancel]() { return p_cancel != nullptr && p_cancel->is_set(); };
	Ref<HTTPClient> http = HTTPClient::create();
	if (http.is_null()) {
		r_status = 0;
		r_body = "connect failed";
		return false;
	}
	const Error connected = http->connect_to_host(p_host, 443, TLSOptions::client());
	if (connected != OK) {
		r_status = 0;
		r_body = "connect failed";
		return false;
	}
	const uint64_t deadline = OS::get_singleton()->get_ticks_msec() + p_timeout_ms;
	while (OS::get_singleton()->get_ticks_msec() < deadline && !stopped()) {
		http->poll();
		const HTTPClient::Status status = http->get_status();
		if (status == HTTPClient::STATUS_CONNECTED) {
			break;
		}
		if (status == HTTPClient::STATUS_CANT_RESOLVE || status == HTTPClient::STATUS_CANT_CONNECT || status == HTTPClient::STATUS_CONNECTION_ERROR || status == HTTPClient::STATUS_TLS_HANDSHAKE_ERROR) {
			r_status = 0;
			r_body = "the sign-in service could not be reached";
			return false;
		}
		OS::get_singleton()->delay_usec(1000);
	}
	if (http->get_status() != HTTPClient::STATUS_CONNECTED) {
		r_status = 0;
		r_body = "the sign-in service did not connect";
		return false;
	}
	const Error requested = http->request(p_method, p_path, p_headers, p_body, p_body_size);
	if (requested != OK) {
		r_status = 0;
		r_body = "the request could not be started";
		return false;
	}
	PackedByteArray body;
	while (OS::get_singleton()->get_ticks_msec() < deadline && !stopped()) {
		http->poll();
		const HTTPClient::Status status = http->get_status();
		if (status == HTTPClient::STATUS_BODY) {
			const PackedByteArray chunk = http->read_response_body_chunk();
			if (chunk.size() > 0) {
				body.append_array(chunk);
			}
			if (http->get_status() != HTTPClient::STATUS_BODY) {
				break;
			}
		} else if (status == HTTPClient::STATUS_DISCONNECTED || status == HTTPClient::STATUS_CONNECTION_ERROR) {
			break;
		} else if (status == HTTPClient::STATUS_CONNECTED) {
			break;
		}
		OS::get_singleton()->delay_usec(1000);
	}
	r_status = http->get_response_code();
	r_body = String::utf8(reinterpret_cast<const char *>(body.ptr()), body.size());
	http->close();
	return r_status >= 200 && r_status < 300;
}

bool exchange(const String &p_host, HTTPClient::Method p_method, const String &p_path, const Vector<String> &p_headers, const String &p_body, int &r_status, String &r_body) {
	const CharString raw = p_body.utf8();
	return exchange_bytes(p_host, p_method, p_path, p_headers, reinterpret_cast<const uint8_t *>(raw.get_data()), raw.length(), 2500, nullptr, r_status, r_body);
}

void apply_login_body(const Dictionary &p_body) {
	Connect &live = session();
	const String url = field_of(p_body, "login_url");
	if (!url.is_empty()) {
		live.login_url = url;
	}
	const String code = field_of(p_body, "user_code");
	if (!code.is_empty()) {
		live.user_code = code;
	}
	const String verify = field_of(p_body, "verification_url");
	if (!verify.is_empty()) {
		live.verification_url = verify;
	}
	const String gate = field_of(p_body, "gate");
	if (!gate.is_empty()) {
		live.gate = gate;
	}
	const String jwt = field_of(p_body, "jwt");
	if (!jwt.is_empty()) {
		live.jwt = jwt;
		live.state = "complete";
	}
	const String cid = field_of(p_body, "cid");
	if (!cid.is_empty()) {
		live.cid = cid;
	}
	const String secret = field_of(p_body, "secret");
	if (!secret.is_empty()) {
		live.secret = secret;
	}
	const String state = field_of(p_body, "state");
	if (live.jwt.is_empty() && !state.is_empty()) {
		live.state = state;
	}
}

void begin_http() {
	Connect &live = session();
	live.http_mode = true;
	live.http_started = true;
	live.state = "starting";
	int status = 0;
	String body;
	Vector<String> headers;
	headers.push_back("Content-Type: application/json");
	const String payload = String("{\"game_uid\":\"") + live.game_uid + "\"}";
	if (!exchange("login.blazium.online", HTTPClient::METHOD_POST, "/api/v1/session", headers, payload, status, body) || status != 200) {
		live.error = body.is_empty() ? String("the sign-in service could not be reached") : body;
		live.state = "failed";
		return;
	}
	apply_login_body(parse_object(body));
	if (live.state == "starting") {
		live.state = "waiting";
	}
	live.http_next_ms = OS::get_singleton()->get_ticks_msec();
}

void poll_http() {
	Connect &live = session();
	if (!live.http_mode || live.cid.is_empty() || live.secret.is_empty() || !live.jwt.is_empty()) {
		return;
	}
	const uint64_t now = OS::get_singleton()->get_ticks_msec();
	if (now < live.http_next_ms) {
		return;
	}
	live.http_next_ms = now + 1000;
	int status = 0;
	String body;
	Vector<String> headers;
	headers.push_back(String("Authorization: Bearer ") + live.secret);
	const String path = String("/api/v1/session/") + live.cid + "?wait=1&seen=waiting";
	if (!exchange("login.blazium.online", HTTPClient::METHOD_GET, path, headers, String(), status, body)) {
		if (status == 404) {
			live.error = "the sign-in ended";
			live.state = "failed";
		}
		return;
	}
	apply_login_body(parse_object(body));
}

void on_socket_text(const String &p_text) {
	Dictionary message = parse_object(p_text);
	const String action = field_of(message, "action");
	Connect &live = session();
	if (action == "conn_id" || action == "id") {
		if (live.socket.is_valid()) {
			live.socket->send_text("{\"action\":\"getlogin\"}");
		}
		return;
	}
	if (action == "login_url" || action == "getlogin") {
		apply_login_body(message);
		if (live.jwt.is_empty()) {
			live.state = "waiting";
		}
		return;
	}
	if (action == "login_pending") {
		live.gate = field_of(message, "gate");
		live.state = "pending";
		return;
	}
	if (action == "jwt" || action == "login_success") {
		apply_login_body(message);
		if (live.jwt.is_empty()) {
			live.error = "Login response had no token";
			live.state = "failed";
		}
	}
}

void pump_socket() {
	Connect &live = session();
	if (live.http_mode || live.socket.is_null()) {
		return;
	}
	live.socket->poll();
	const WebSocketPeer::State ready = live.socket->get_ready_state();
	if (ready == WebSocketPeer::STATE_OPEN && !live.sent_getid) {
		live.socket->send_text("{\"action\":\"getid\"}");
		live.sent_getid = true;
		live.state = "starting";
	}
	while (live.socket.is_valid() && live.socket->get_available_packet_count() > 0) {
		const String text = socket_text(live.socket);
		if (text.is_empty()) {
			break;
		}
		on_socket_text(text);
	}
	if (ready == WebSocketPeer::STATE_CLOSED && live.jwt.is_empty() && !live.http_started) {
		live.socket.unref();
		begin_http();
	}
}

String user_from_jwt(const String &p_jwt) {
	const PackedStringArray parts = p_jwt.split(".");
	if (parts.size() < 2) {
		return String();
	}
	String payload = parts[1].replace("-", "+").replace("_", "/");
	while (payload.length() % 4 != 0) {
		payload += "=";
	}
	const CharString src = payload.utf8();
	Vector<uint8_t> buf;
	buf.resize(src.length());
	size_t len = 0;
	if (CryptoCore::b64_decode(buf.ptrw(), buf.size(), &len, reinterpret_cast<const uint8_t *>(src.get_data()), src.length()) != OK) {
		return String();
	}
	const String text = String::utf8(reinterpret_cast<const char *>(buf.ptr()), (int)len);
	const Dictionary claims = parse_object(text);
	const String sub = field_of(claims, "sub");
	if (!sub.is_empty()) {
		return sub;
	}
	return field_of(claims, "user_id");
}

String lobby_envelope(const String &p_op, const String &p_payload, const String &p_lobby, int p_id) {
	Dictionary envelope;
	envelope["v"] = 1;
	envelope["id"] = String::num_int64(p_id);
	envelope["ts"] = (int64_t)OS::get_singleton()->get_unix_time() * 1000;
	String layer = "data";
	if (p_op == "game_action") {
		layer = "action";
	} else if (p_op == "chat_lobby") {
		layer = "chat";
	}
	envelope["layer"] = layer;
	envelope["op"] = p_op;
	envelope["lobby"] = p_lobby;
	Variant payload = JSON::parse_string(p_payload);
	envelope["payload"] = payload.get_type() == Variant::DICTIONARY ? payload : Variant(Dictionary());
	return JSON::stringify(envelope);
}

void pump_lobby() {
	Connect &live = session();
	if (live.lobby.is_null()) {
		return;
	}
	live.lobby->poll();
	const WebSocketPeer::State ready = live.lobby->get_ready_state();
	if (ready == WebSocketPeer::STATE_OPEN && !live.lobby_authed && !live.lobby_ticket.is_empty()) {
		Dictionary auth;
		auth["ticket"] = live.lobby_ticket;
		auth["user_id"] = user_from_jwt(live.jwt);
		auth["game_uid"] = live.game_uid;
		const int id = live.lobby_seq++;
		live.lobby->send_text(lobby_envelope("auth", JSON::stringify(auth), String(), id));
		live.lobby_authed = true;
	}
	while (live.lobby.is_valid() && live.lobby->get_available_packet_count() > 0) {
		const String text = socket_text(live.lobby);
		if (text.is_empty()) {
			break;
		}
		if (live.lobby_authed && !live.lobby_pending.is_empty()) {
			live.lobby->send_text(live.lobby_pending);
			live.lobby_pending = String();
		}
	}
	if (ready == WebSocketPeer::STATE_CLOSED) {
		live.lobby.unref();
		live.lobby_authed = false;
	}
}

bool admit_lobby(const String &p_lobby_id) {
	Connect &live = session();
	Dictionary body;
	body["game_uid"] = live.game_uid;
	String path = "/api/v1/private/lobbies";
	if (!p_lobby_id.is_empty()) {
		body["lobby_id"] = p_lobby_id;
		path = String("/api/v1/private/lobbies/") + live.game_uid + "/join";
	}
	Vector<String> headers;
	headers.push_back(String("Authorization: Bearer ") + live.jwt);
	headers.push_back("Content-Type: application/json");
	int status = 0;
	String response;
	if (!exchange("api.blazium.online", HTTPClient::METHOD_POST, path, headers, JSON::stringify(body), status, response) || status < 200 || status >= 300) {
		return false;
	}
	const Dictionary parsed = parse_object(response);
	live.lobby_ticket = field_of(parsed, "ticket");
	const String admitted = field_of(parsed, "lobby_id");
	if (!admitted.is_empty()) {
		live.lobby_id = admitted;
	}
	return !live.lobby_ticket.is_empty();
}

#endif

} // namespace

Dictionary blazium_connect_start(const String &p_game_uid) {
#if defined(WEB_ENABLED)
	(void)p_game_uid;
	Dictionary denied;
	denied["ok"] = false;
	denied["code"] = "NO_HOST";
	denied["error"] = "the play page signs in through the host";
	return denied;
#else
	Connect &live = session();
	live = Connect();
	live.game_uid = p_game_uid;
	if (live.game_uid.is_empty()) {
		live.error = "the game uid is not set";
		live.state = "failed";
		return snapshot();
	}
	WebSocketPeer *created = WebSocketPeer::create();
	if (created != nullptr) {
		live.socket = created;
		PackedStringArray protocols;
		protocols.push_back("blazium");
		protocols.push_back(live.game_uid);
		live.socket->set_supported_protocols(protocols);
		const Error opened = live.socket->connect_to_url("wss://login.blazium.online/api/v1/connect");
		if (opened == OK) {
			live.state = "starting";
			pump_socket();
			return snapshot();
		}
		live.socket.unref();
	}
	begin_http();
	return snapshot();
#endif
}

Dictionary blazium_connect_state() {
#if defined(WEB_ENABLED)
	Dictionary denied;
	denied["ok"] = false;
	denied["code"] = "NO_HOST";
	return denied;
#else
	blazium_connect_pump();
	return snapshot();
#endif
}

void blazium_connect_pump() {
#if !defined(WEB_ENABLED)
	if (session().http_mode) {
		poll_http();
	} else {
		pump_socket();
	}
	pump_lobby();
#endif
}

Dictionary blazium_connect_cancel() {
#if defined(WEB_ENABLED)
	return Dictionary();
#else
	Connect &live = session();
	if (live.socket.is_valid()) {
		live.socket->close();
		live.socket.unref();
	}
	if (live.http_mode && !live.cid.is_empty() && !live.secret.is_empty()) {
		int status = 0;
		String body;
		Vector<String> headers;
		headers.push_back(String("Authorization: Bearer ") + live.secret);
		exchange("login.blazium.online", HTTPClient::METHOD_DELETE, String("/api/v1/session/") + live.cid, headers, String(), status, body);
	}
	live = Connect();
	live.state = "cancelled";
	Dictionary out;
	out["ok"] = true;
	out["state"] = "cancelled";
	return out;
#endif
}

Dictionary blazium_connect_logout() {
#if defined(WEB_ENABLED)
	Dictionary denied;
	denied["ok"] = false;
	denied["code"] = "NO_HOST";
	return denied;
#else
	Dictionary result = blazium_connect_api("POST", "/private/logout", "");
	session() = Connect();
	return result;
#endif
}

String blazium_connect_export() {
#if defined(WEB_ENABLED)
	return String();
#else
	return session().jwt;
#endif
}

Dictionary blazium_connect_restore(const String &p_token, const String &p_game_uid) {
	Connect &live = session();
	live.jwt = p_token;
	// The token does not say which game this is. Without the id every call for the game goes to a wrong address.
	if (!p_game_uid.is_empty()) {
		live.game_uid = p_game_uid;
	}
	live.state = p_token.is_empty() ? String("idle") : String("complete");
	live.error = String();
	return snapshot();
}

bool blazium_connect_signed_in() {
	return !session().jwt.is_empty();
}

String blazium_connect_game_uid() {
	if (!session().game_uid.is_empty()) {
		return session().game_uid;
	}
	const ProjectSettings *settings = ProjectSettings::get_singleton();
	if (settings != nullptr && settings->has_setting("blazium/game/game_uid")) {
		return String(settings->get_setting("blazium/game/game_uid")).strip_edges();
	}
	return String();
}

String blazium_connect_jwt() {
	return session().jwt;
}

String blazium_connect_owner() {
#if defined(WEB_ENABLED)
	return String();
#else
	const String &jwt = session().jwt;
	if (jwt.is_empty()) {
		return String();
	}
	const String user = user_from_jwt(jwt);
	return ("login:" + (user.is_empty() ? jwt : user)).sha256_text();
#endif
}

Dictionary blazium_connect_upload(const String &p_path, const Vector<String> &p_headers, const PackedByteArray &p_body, uint64_t p_timeout_ms, const SafeFlag &p_cancel) {
	Dictionary out;
#if defined(WEB_ENABLED)
	out["ok"] = false;
	out["code"] = "NO_HOST";
#else
	int status = 0;
	String body;
	const bool ok = exchange_bytes("api.blazium.online", HTTPClient::METHOD_POST, String("/api/v1") + p_path, p_headers, p_body.ptr(), p_body.size(), p_timeout_ms, &p_cancel, status, body);
	const Dictionary parsed = status == 0 ? Dictionary() : parse_object(body);
	out["ok"] = ok;
	out["status"] = status;
	if (ok) {
		const Variant data = parsed.get("data", parsed);
		out["bug_uid"] = data.get_type() == Variant::DICTIONARY ? Dictionary(data).get("bug_uid", String()) : Variant(String());
		return out;
	}
	const Variant error = parsed.get("error", String());
	String message = error.get_type() == Variant::DICTIONARY ? String(Dictionary(error).get("message", String())) : String(error);
	if (message.is_empty()) {
		message = status == 0 ? "the service could not be reached" : "the report was refused";
	}
	out["code"] = status == 0 ? String("NETWORK") : String("request_failed");
	out["error"] = message;
	out["retryable"] = status == 0 || status == 429 || status >= 500;
#endif
	return out;
}

Dictionary blazium_connect_api(const String &p_method, const String &p_path, const String &p_body) {
#if defined(WEB_ENABLED)
	(void)p_method;
	(void)p_path;
	(void)p_body;
	Dictionary denied;
	denied["ok"] = false;
	denied["code"] = "NO_HOST";
	return denied;
#else
	Connect &live = session();
	if (live.jwt.is_empty()) {
		Dictionary missing;
		missing["ok"] = false;
		missing["code"] = "not_logged_on";
		missing["error"] = "sign in before this call";
		return missing;
	}
	HTTPClient::Method verb = HTTPClient::METHOD_POST;
	if (p_method == "GET") {
		verb = HTTPClient::METHOD_GET;
	} else if (p_method == "DELETE") {
		verb = HTTPClient::METHOD_DELETE;
	}
	Vector<String> headers;
	headers.push_back(String("Authorization: Bearer ") + live.jwt);
	headers.push_back("Content-Type: application/json");
	int status = 0;
	String body;
	const bool ok = exchange("api.blazium.online", verb, String("/api/v1") + p_path, headers, p_body, status, body);
	Dictionary parsed = parse_object(body);
	if (!parsed.has("ok")) {
		parsed["ok"] = ok;
	}
	if (!ok) {
		parsed["code"] = parsed.has("code") ? parsed["code"] : Variant(String("request_failed"));
		parsed["status"] = status;
	}
	return parsed;
#endif
}

Dictionary blazium_connect_token_answer(const Dictionary &p_answer) {
	Dictionary out;
	const Variant data = p_answer.get("data", p_answer);
	const Dictionary source = data.get_type() == Variant::DICTIONARY ? Dictionary(data) : p_answer;
	const String token = source.get("token", String());
	if (bool(p_answer.get("ok", false)) && !token.is_empty()) {
		out["ok"] = true;
		out["token"] = token;
		for (const char *key : { "audience", "game_uid", "expires_at", "expires_in" }) {
			if (source.has(key)) {
				out[key] = source[key];
			}
		}
		return out;
	}
	String code = p_answer.get("code", "refused");
	String message;
	const Variant error = p_answer.get("error", String());
	if (error.get_type() == Variant::DICTIONARY) {
		const Dictionary refusal = error;
		message = refusal.get("message", String());
		if (int(refusal.get("code", 0)) != 0) {
			code = itos(int(refusal["code"]));
		}
	} else {
		message = error;
	}
	if (int(p_answer.get("status", 0)) == 401) {
		code = "not_logged_on";
	}
	out["ok"] = false;
	out["code"] = code;
	out["error"] = message.is_empty() ? String("the token was refused") : message;
	return out;
}

Dictionary blazium_connect_lobby(const String &p_op, const String &p_payload_json, const String &p_lobby_id) {
#if defined(WEB_ENABLED)
	(void)p_op;
	(void)p_payload_json;
	(void)p_lobby_id;
	Dictionary denied;
	denied["ok"] = false;
	denied["code"] = "NO_HOST";
	denied["error"] = "the play page opens the lobby socket";
	return denied;
#else
	Connect &live = session();
	if (live.jwt.is_empty()) {
		Dictionary missing;
		missing["ok"] = false;
		missing["code"] = "not_logged_on";
		missing["error"] = "sign in before this call";
		return missing;
	}
	if (!p_lobby_id.is_empty()) {
		live.lobby_id = p_lobby_id;
	}
	if (live.lobby_ticket.is_empty() && !admit_lobby(live.lobby_id)) {
		Dictionary refused;
		refused["ok"] = false;
		refused["code"] = "request_failed";
		refused["error"] = "the lobby did not admit this player";
		return refused;
	}
	if (live.lobby.is_null()) {
		WebSocketPeer *created = WebSocketPeer::create();
		if (created == nullptr) {
			Dictionary missing;
			missing["ok"] = false;
			missing["code"] = "socket_unavailable";
			missing["error"] = "this build cannot open a lobby socket";
			missing["ticket"] = live.lobby_ticket;
			return missing;
		}
		live.lobby = created;
		live.lobby_authed = false;
		if (live.lobby->connect_to_url("wss://lobby.blazium.online/") != OK) {
			live.lobby.unref();
			Dictionary missing;
			missing["ok"] = false;
			missing["code"] = "socket_unavailable";
			missing["error"] = "the lobby socket could not be opened";
			missing["ticket"] = live.lobby_ticket;
			return missing;
		}
	}
	const int id = live.lobby_seq++;
	live.lobby_request_id = String::num_int64(id);
	live.lobby_pending = lobby_envelope(p_op, p_payload_json, live.lobby_id, id);
	pump_lobby();
	Dictionary out;
	out["ok"] = true;
	out["request_id"] = live.lobby_request_id;
	out["lobby"] = live.lobby_id;
	out["ticket"] = live.lobby_ticket;
	out["state"] = live.lobby_pending.is_empty() ? String("sent") : String("connecting");
	return out;
#endif
}
