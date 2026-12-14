/**************************************************************************/
/*  justamcp_session_manager_http_post.cpp                                */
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

#include "core/config/project_settings.h"
#include "core/io/json.h"
#include "core/os/time.h"
#include "justamcp_json_rpc_transport.h"
#ifdef TOOLS_ENABLED
#include "tools/justamcp_agent_policy.h"
#endif
#include "justamcp_server.h"
#include "justamcp_session_manager.h"
#include "modules/modules_enabled.gen.h"
#if defined(MODULE_HTTPSERVER_ENABLED)
#include "modules/httpserver/http_request_context.h"
#include "modules/httpserver/http_response.h"
#include "modules/httpserver/http_server.h"
#endif

#if defined(MODULE_HTTPSERVER_ENABLED)

void MCPSessionManager::_process_post_sse_opened(int p_connection_id, const String &p_session_id) {
	PendingPostSse pending;
	{
		MutexLock lock(mutex);
		if (!pending_post_sse_by_session.has(p_session_id)) {
			return;
		}
		pending = pending_post_sse_by_session[p_session_id];
		pending_post_sse_by_session.erase(p_session_id);
		post_sse_upgrade_sessions.erase(p_session_id);
	}

	Variant request_id;
	Dictionary payload;
	{
		Ref<JSON> json;
		json.instantiate();
		if (json->parse(pending.body) == OK && json->get_data().get_type() == Variant::DICTIONARY) {
			payload = json->get_data();
			if (payload.has("id")) {
				request_id = payload["id"];
			}
		}
	}

	{
		MutexLock lock(mutex);
		_expire_sessions();
		MCPSession *session = _get_session(p_session_id);
		if (!session) {
			if (HTTPServer::get_singleton()) {
				HTTPServer::get_singleton()->close_sse_connection(p_connection_id);
			}
			return;
		}
		MCPSSEStream *stream = nullptr;
		if (!_register_stream(*session, p_connection_id, true, stream) || stream == nullptr) {
			lock.temp_unlock();
			if (HTTPServer::get_singleton()) {
				HTTPServer::get_singleton()->close_sse_connection(p_connection_id);
			}
			return;
		}
		_touch_session(*session);
		if (request_id.get_type() != Variant::NIL) {
			bind_request_tool_route(request_id, p_session_id, p_connection_id);
		} else {
			set_session_active_tool_connection(p_session_id, p_connection_id);
		}
	}

	if (HTTPServer::get_singleton()) {
		_send_priming_event(p_connection_id);
	}

	if (!payload.is_empty()) {
		owner->call_deferred("_deferred_post_sse_json_rpc", p_connection_id, p_session_id, payload);
	} else {
		complete_post_sse_stream(p_connection_id);
	}
}

void MCPSessionManager::complete_post_sse_stream(int p_connection_id) {
	MutexLock lock(mutex);
	MCPSSEStream *stream = _get_stream_for_connection(p_connection_id);
	if (stream) {
		stream->response_sent = true;
	}
	lock.temp_unlock();

	if (HTTPServer::get_singleton()) {
		HTTPServer::get_singleton()->send_sse_retry(p_connection_id, 3000);
		HTTPServer::get_singleton()->close_sse_connection(p_connection_id);
	}
}

bool MCPSessionManager::is_post_stream_connection(int p_connection_id) const {
	MutexLock lock(mutex);
	if (!connection_to_session.has(p_connection_id)) {
		return false;
	}
	const String session_id = connection_to_session[p_connection_id];
	const MCPSession *session = _get_session(session_id);
	if (!session || !session->connection_to_stream.has(p_connection_id)) {
		return false;
	}
	const String stream_id = session->connection_to_stream[p_connection_id];
	if (!session->streams.has(stream_id)) {
		return false;
	}
	return session->streams[stream_id].is_post_stream;
}

void MCPSessionManager::complete_post_sse_stream_if_needed(int p_connection_id) {
	if (p_connection_id < 0) {
		return;
	}
	bool should_complete = false;
	{
		MutexLock lock(mutex);
		MCPSSEStream *stream = _get_stream_for_connection(p_connection_id);
		if (stream && stream->is_post_stream && !stream->response_sent) {
			should_complete = true;
		}
	}
	if (should_complete) {
		complete_post_sse_stream(p_connection_id);
	}
}

bool MCPSessionManager::handle_mcp_post(const Ref<HTTPRequestContext> &p_context, Ref<HTTPResponse> p_response) {
	const String body = p_context->get_body();
	if (body.is_empty()) {
		p_response->set_status(400);
		Dictionary err;
		err["jsonrpc"] = "2.0";
		Dictionary error_dict;
		error_dict["code"] = -32700;
		error_dict["message"] = "Invalid JSON or empty body";
		err["error"] = error_dict;
		p_response->set_json(err);
		return true;
	}

	if (!validate_origin(p_context)) {
		p_response->set_status(403);
		return true;
	}

	Ref<JSON> json;
	json.instantiate();
	if (json->parse(body) != OK) {
		p_response->set_status(400);
		Dictionary err;
		err["jsonrpc"] = "2.0";
		Dictionary error_dict;
		error_dict["code"] = -32700;
		error_dict["message"] = "Invalid JSON or empty body";
		err["error"] = error_dict;
		p_response->set_json(err);
		return true;
	}
	const Variant parsed = json->get_data();
	if (parsed.get_type() != Variant::DICTIONARY) {
		p_response->set_status(400);
		Dictionary err;
		err["jsonrpc"] = "2.0";
		Dictionary error_dict;
		error_dict["code"] = -32600;
		error_dict["message"] = "Invalid Request: JSON-RPC payload must be an object";
		err["error"] = error_dict;
		p_response->set_json(err);
		return true;
	}
	const Dictionary payload = parsed;
	const String method = payload.has("method") ? String(payload["method"]) : String();
	const bool is_notification = !payload.has("id");
	const bool is_initialize = method == "initialize";

	String protocol_error;
	if (!validate_protocol_header(p_context, protocol_error)) {
		Dictionary err = unsupported_protocol_version_error(first_protocol_version_token(get_header(p_context, "MCP-Protocol-Version")));
		if (payload.has("id")) {
			err["id"] = payload["id"];
		}
		apply_cors_headers(p_response, p_context);
		p_response->set_status(400);
		p_response->set_json(err);
		return true;
	}

	String requested_version = first_protocol_version_token(get_header(p_context, "MCP-Protocol-Version"));
	if (requested_version.is_empty()) {
		requested_version = protocol_version_from_payload(payload);
	}
	if (!is_initialize && !requested_version.is_empty() && !is_legacy_protocol_version(requested_version)) {
		return _handle_modern_post(p_context, p_response, payload, body, requested_version);
	}

	String session_id = get_header(p_context, "MCP-Session-Id");

	const bool streamable_client = !session_id.is_empty() || is_initialize || accepts_json_and_sse(p_context);

	if (!streamable_client) {
		return false;
	}

	if (!session_id.is_empty()) {
		MutexLock lock(mutex);
		_expire_sessions();
		MCPSession *session = _get_session(session_id);
		if (!session) {
			p_response->set_status(404);
			p_response->set_body("Unknown or expired MCP session");
			return true;
		}
		_touch_session(*session);

		owner->transport_negotiated_protocol = session->negotiated_protocol;
	} else if (!is_initialize) {
		p_response->set_status(400);
		p_response->set_body("Missing MCP-Session-Id");
		return true;
	}

	if (is_initialize && session_id.is_empty()) {
		MCPSession session;
		session.session_id = _generate_session_id();
		session.created_usec = Time::get_singleton()->get_ticks_usec();
		session.last_activity_usec = session.created_usec;
		session.negotiated_protocol = negotiate_legacy_initialize(
				payload.has("params") && Dictionary(payload["params"]).has("protocolVersion")
						? String(Dictionary(payload["params"])["protocolVersion"])
						: latest_legacy_protocol_version());
		{
			MutexLock lock(mutex);
			sessions.insert(session.session_id, session);
			session_id = session.session_id;
		}
		owner->transport_negotiated_protocol = session.negotiated_protocol;
		apply_cors_headers(p_response, p_context);
		p_response->add_header("MCP-Session-Id", session_id);
#ifdef TOOLS_ENABLED
		String agent_name = "agent";
		if (payload.has("params") && Dictionary(payload["params"]).has("clientInfo")) {
			const Dictionary client_info = Dictionary(payload["params"])["clientInfo"];
			agent_name = String(client_info.get("name", agent_name));
		}
		JustAMCPAgentPolicy::open_session(session_id, agent_name, true);
#endif
	}

	const bool async_rpc = (method == "tools/call");
	const bool wants_sse = accepts_json_and_sse(p_context) && !is_notification && method != "initialize" && async_rpc;
	if (wants_sse) {
		{
			MutexLock lock(mutex);
			if (pending_post_sse_by_session.has(session_id)) {
				p_response->set_status(409);
				p_response->set_body("Concurrent streamable POST already pending for this MCP session");
				return true;
			}
			PendingPostSse pending;
			pending.body = body;
			pending.session_id = session_id;
			pending.wants_sse_response = true;
			pending.requires_json_and_sse_accept = true;
			pending.claim_armed = false;
			pending.created_usec = Time::get_singleton()->get_ticks_usec();
			pending_post_sse_by_session.insert(session_id, pending);
			post_sse_upgrade_sessions.insert(session_id);
		}
		apply_cors_headers(p_response, p_context);
		p_response->add_header("MCP-Session-Id", session_id);
		p_response->start_sse();
		return true;
	}

	apply_cors_headers(p_response, p_context);
	if (!session_id.is_empty()) {
		p_response->add_header("MCP-Session-Id", session_id);
	}

	if (!is_notification && !session_id.is_empty()) {
		Variant request_id;
		if (payload.has("id")) {
			request_id = payload["id"];
		}
		if (request_id.get_type() != Variant::NIL) {
			bind_request_tool_route(request_id, session_id, -1);
		} else {
			set_session_active_tool_connection(session_id, -1);
		}
	}

	const int client_id = p_context->get_client_id();
	if (client_id >= 0 && HTTPServer::get_singleton()) {
		p_response->hold();
		owner->call_deferred("_deferred_held_json_rpc", client_id, body, session_id, p_response);
		return true;
	}

	Dictionary result = JustAMCPJsonRpcTransport::handle_json_rpc_parsed(owner, payload, p_response, session_id);
	if (method == "notifications/initialized" && !session_id.is_empty()) {
		MutexLock lock(mutex);
		MCPSession *session = _get_session(session_id);
		if (session) {
			session->initialized = true;
		}
	}

	if (!p_response->is_sent()) {
		if (result.is_empty()) {
			p_response->set_status(202);
			p_response->set_body("");
		} else {
			p_response->set_status(200);
			p_response->set_json(JustAMCPJsonRpcTransport::sanitize_wire_rpc(result));
		}
	}
	return true;
}

bool MCPSessionManager::_validate_modern_headers(const Ref<HTTPRequestContext> &p_context, const Dictionary &p_payload, String &r_error) {
	const String method = p_payload.has("method") ? String(p_payload["method"]) : String();
	const String protocol = first_protocol_version_token(get_header(p_context, "MCP-Protocol-Version"));
	if (protocol.is_empty()) {
		r_error = "Missing MCP-Protocol-Version";
		return false;
	}
	if (!is_modern_protocol_version(protocol) || !is_accepted_protocol_version(protocol)) {
		r_error = "Unsupported MCP-Protocol-Version: " + protocol;
		return false;
	}
	const String mcp_method = decode_mcp_header_value(get_header(p_context, "Mcp-Method"));
	// Clients cancel a dead subscriptions/listen stream with Mcp-Method still set to that call.
	const bool cancel_for_listen = method == "notifications/cancelled" && mcp_method == "subscriptions/listen";
	if ((mcp_method.is_empty() || mcp_method != method) && !cancel_for_listen) {
		r_error = "Mcp-Method does not match JSON-RPC method";
		return false;
	}

	Dictionary params;
	if (p_payload.has("params") && p_payload["params"].get_type() == Variant::DICTIONARY) {
		params = p_payload["params"];
	}
	if (method == "tools/call" || method == "prompts/get") {
		const String expected = String(params.get("name", ""));
		if (decode_mcp_header_value(get_header(p_context, "Mcp-Name")) != expected) {
			r_error = "Mcp-Name does not match params.name";
			return false;
		}
	} else if (method == "resources/read") {
		const String expected = String(params.get("uri", ""));
		if (decode_mcp_header_value(get_header(p_context, "Mcp-Name")) != expected) {
			r_error = "Mcp-Name does not match params.uri";
			return false;
		}
	}

	const Dictionary headers = p_context->get_headers();
	for (const Variant &key_var : headers.keys()) {
		const String key = String(key_var);
		const String lower = key.to_lower();
		if (!lower.begins_with("mcp-param-")) {
			continue;
		}
		const int prefix_idx = lower.find("mcp-param-");
		const String raw_name = key.substr(prefix_idx + 10);
		Variant expected;
		if (params.has(raw_name)) {
			expected = params[raw_name];
		} else if (params.has(raw_name.to_lower())) {
			expected = params[raw_name.to_lower()];
		} else {
			continue;
		}
		if (decode_mcp_header_value(String(headers[key_var])) != String(expected)) {
			r_error = "Mcp-Param mismatch for " + raw_name;
			return false;
		}
	}
	return true;
}

bool MCPSessionManager::_handle_modern_post(const Ref<HTTPRequestContext> &p_context, Ref<HTTPResponse> p_response, const Dictionary &p_payload, const String &p_body, const String &p_requested_version) {
	const Variant req_id = p_payload.has("id") ? p_payload["id"] : Variant();
	if (!is_accepted_protocol_version(p_requested_version) || !is_modern_protocol_version(p_requested_version)) {
		Dictionary err = unsupported_protocol_version_error(p_requested_version);
		if (req_id.get_type() != Variant::NIL) {
			err["id"] = req_id;
		}
		apply_cors_headers(p_response, p_context);
		p_response->set_status(400);
		p_response->set_json(err);
		return true;
	}

	String header_error;
	if (!_validate_modern_headers(p_context, p_payload, header_error)) {
		apply_cors_headers(p_response, p_context);
		p_response->set_status(400);
		p_response->set_json(header_mismatch_error(req_id, header_error));
		return true;
	}

	if (owner) {
		owner->transport_negotiated_protocol = p_requested_version;
	}

	const String method = p_payload.has("method") ? String(p_payload["method"]) : String();
	if (method == "subscriptions/listen") {
		{
			MutexLock lock(mutex);
			pending_modern_listen++;
		}
		apply_cors_headers(p_response, p_context);
		p_response->add_header("X-Accel-Buffering", "no");
		p_response->start_sse();
		return true;
	}

	const bool wants_sse = method == "tools/call" && p_payload.has("id") && accepts_json_and_sse(p_context);
	if (wants_sse) {
		String session_id = get_header(p_context, "MCP-Session-Id");
		if (session_id.is_empty()) {
			session_id = "__modern_post__";
		}
		{
			MutexLock lock(mutex);
			_expire_sessions();
			MCPSession *session = _get_session(session_id);
			if (!session) {
				MCPSession created;
				created.session_id = session_id;
				created.created_usec = Time::get_singleton()->get_ticks_usec();
				created.last_activity_usec = created.created_usec;
				created.negotiated_protocol = p_requested_version;
				created.initialized = true;
				sessions.insert(session_id, created);
			} else {
				session->negotiated_protocol = p_requested_version;
				_touch_session(*session);
			}
			if (pending_post_sse_by_session.has(session_id)) {
				apply_cors_headers(p_response, p_context);
				p_response->set_status(409);
				p_response->set_body("Concurrent streamable POST already pending for this MCP session");
				return true;
			}
			PendingPostSse pending;
			pending.body = p_body;
			pending.session_id = session_id;
			pending.wants_sse_response = true;
			pending.requires_json_and_sse_accept = true;
			pending.claim_armed = false;
			pending.created_usec = Time::get_singleton()->get_ticks_usec();
			pending_post_sse_by_session.insert(session_id, pending);
			post_sse_upgrade_sessions.insert(session_id);
		}
		apply_cors_headers(p_response, p_context);
		if (session_id != "__modern_post__") {
			p_response->add_header("MCP-Session-Id", session_id);
		}
		p_response->start_sse();
		return true;
	}

	apply_cors_headers(p_response, p_context);

	const int client_id = p_context->get_client_id();
	if (client_id >= 0 && HTTPServer::get_singleton()) {
		p_response->hold();
		owner->call_deferred("_deferred_held_json_rpc", client_id, p_body, String(), p_response);
		return true;
	}

	Dictionary result = JustAMCPJsonRpcTransport::handle_json_rpc_parsed(owner, p_payload, p_response, String());
	if (!p_response->is_sent()) {
		if (result.is_empty()) {
			p_response->set_status(202);
			p_response->set_body("");
		} else {
			p_response->set_status(modern_http_status_for_rpc(result));
			p_response->set_json(JustAMCPJsonRpcTransport::sanitize_wire_rpc(result));
		}
	}
	return true;
}

#endif
