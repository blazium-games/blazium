/**************************************************************************/
/*  test_justamcp_http_integration.cpp                                    */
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

#include "test_justamcp_http_integration.h"

#include "test_justamcp_fixture.h"

#ifdef TESTS_ENABLED

#if defined(MODULE_HTTPSERVER_ENABLED)

#include "../justamcp_server.h"
#include "../justamcp_session_manager.h"

#ifdef TOOLS_ENABLED
#include "../justamcp_cli_args.h"
#include "../justamcp_editor_plugin.h"
#include "../tools/justamcp_agent_policy.h"
#endif

#include "core/config/project_settings.h"
#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "core/io/json.h"
#include "core/os/time.h"
#include "tests/test_macros.h"

#include "modules/httpserver/http_request_context.h"
#include "modules/httpserver/http_response.h"

static Ref<HTTPRequestContext> _make_test_context(const String &p_method, const Dictionary &p_headers, const String &p_body = String()) {
	Ref<HTTPRequestContext> context;
	context.instantiate();
	context->set_method(p_method);
	context->set_path("/mcp");
	context->set_headers(p_headers);
	context->set_body(p_body);
	return context;
}

static Dictionary _streamable_headers(const String &p_session_id = String()) {
	Dictionary headers;
	headers["Accept"] = "application/json, text/event-stream";
	headers["Content-Type"] = "application/json";
	if (!p_session_id.is_empty()) {
		headers["MCP-Session-Id"] = p_session_id;
	}
	return headers;
}

static String _get_response_header(const Ref<HTTPResponse> &p_response, const String &p_name) {
	const Dictionary headers = p_response->get_headers();
	if (headers.has(p_name)) {
		return String(headers[p_name]);
	}
	const String lower = p_name.to_lower();
	for (const Variant &key : headers.keys()) {
		if (String(key).to_lower() == lower) {
			return String(headers[key]);
		}
	}
	return String();
}

void test_justamcp_http_initialize_creates_session() {
	JustAMCPTestServerFixture fixture;
	JustAMCPServer &server = fixture.get_server();
	MCPSessionManager *session_manager = server.test_get_session_manager();
	TEST_FAIL_COND(session_manager == nullptr, "Session manager is required");

	const String body = "{\"jsonrpc\":\"2.0\",\"id\":1,\"method\":\"initialize\",\"params\":{\"protocolVersion\":\"2024-11-05\",\"capabilities\":{},\"clientInfo\":{\"name\":\"test\",\"version\":\"1.0\"}}}";
	Ref<HTTPResponse> response;
	response.instantiate();
	const bool handled = session_manager->handle_mcp_post(_make_test_context("POST", _streamable_headers(), body), response);
	CHECK(handled);
	const int status = response->get_status();
	const bool acceptable_status = status == 200 ? true : status == 202;
	CHECK(acceptable_status);
	const String session_header = _get_response_header(response, "MCP-Session-Id");
	CHECK(!session_header.is_empty());
	CHECK(session_manager->session_exists(session_header));
}

void test_justamcp_http_initialize_json_only_accept_creates_session() {
	JustAMCPTestServerFixture fixture;
	JustAMCPServer &server = fixture.get_server();
	MCPSessionManager *session_manager = server.test_get_session_manager();
	TEST_FAIL_COND(session_manager == nullptr, "Session manager is required");

	Dictionary headers;
	headers["Accept"] = "application/json";
	headers["Content-Type"] = "application/json";

	const String body = "{\"jsonrpc\":\"2.0\",\"id\":1,\"method\":\"initialize\",\"params\":{\"protocolVersion\":\"2024-11-05\",\"capabilities\":{},\"clientInfo\":{\"name\":\"json-only\",\"version\":\"1.0\"}}}";
	Ref<HTTPResponse> response;
	response.instantiate();
	const bool handled = session_manager->handle_mcp_post(_make_test_context("POST", headers, body), response);
	CHECK(handled);
	const String session_header = _get_response_header(response, "MCP-Session-Id");
	CHECK(!session_header.is_empty());
	CHECK(session_manager->session_exists(session_header));
}

void test_justamcp_http_post_sse_conflict_409() {
	JustAMCPTestServerFixture fixture;
	JustAMCPServer &server = fixture.get_server();
	MCPSessionManager *session_manager = server.test_get_session_manager();
	TEST_FAIL_COND(session_manager == nullptr, "Session manager is required");

	const String init_body = "{\"jsonrpc\":\"2.0\",\"id\":1,\"method\":\"initialize\",\"params\":{\"protocolVersion\":\"2024-11-05\",\"capabilities\":{},\"clientInfo\":{\"name\":\"test\",\"version\":\"1.0\"}}}";
	Ref<HTTPResponse> init_response;
	init_response.instantiate();
	CHECK(session_manager->handle_mcp_post(_make_test_context("POST", _streamable_headers(), init_body), init_response));
	const String session_id = _get_response_header(init_response, "MCP-Session-Id");
	CHECK(!session_id.is_empty());

	const String tool_body = "{\"jsonrpc\":\"2.0\",\"id\":2,\"method\":\"tools/call\",\"params\":{\"name\":\"blazium_logs_read\",\"arguments\":{}}}";
	Ref<HTTPResponse> first_sse;
	first_sse.instantiate();
	CHECK(session_manager->handle_mcp_post(_make_test_context("POST", _streamable_headers(session_id), tool_body), first_sse));
	CHECK(first_sse->get_status() != 409);

	Ref<HTTPResponse> second_sse;
	second_sse.instantiate();
	CHECK(session_manager->handle_mcp_post(_make_test_context("POST", _streamable_headers(session_id), tool_body), second_sse));
	CHECK(second_sse->get_status() == 409);
}

void test_justamcp_http_delete_teardown() {
	JustAMCPTestServerFixture fixture;
	JustAMCPServer &server = fixture.get_server();
	MCPSessionManager *session_manager = server.test_get_session_manager();
	TEST_FAIL_COND(session_manager == nullptr, "Session manager is required");

	session_manager->test_register_stream_for_session("delete-http-session", 901);
	CHECK(session_manager->session_exists("delete-http-session"));

	Dictionary headers;
	headers["MCP-Session-Id"] = "delete-http-session";
	Ref<HTTPResponse> response;
	response.instantiate();
	CHECK(session_manager->handle_mcp_delete(_make_test_context("DELETE", headers), response));
	CHECK(response->get_status() == 200);
	CHECK(!session_manager->session_exists("delete-http-session"));
}

void test_justamcp_http_cors_preflight() {
	JustAMCPTestServerFixture fixture;
	JustAMCPServer &server = fixture.get_server();
	MCPSessionManager *session_manager = server.test_get_session_manager();
	TEST_FAIL_COND(session_manager == nullptr, "Session manager is required");

	Dictionary headers;
	headers["Origin"] = "http://127.0.0.1";
	Ref<HTTPResponse> response;
	response.instantiate();
	session_manager->handle_cors_preflight(_make_test_context("OPTIONS", headers), response);
	CHECK(response->get_status() == 204);
}

void test_justamcp_http_stateless_empty_body_400() {
	JustAMCPTestServerFixture fixture;
	JustAMCPServer &server = fixture.get_server();
	Dictionary headers;
	headers["Content-Type"] = "application/json";
	Ref<HTTPResponse> response;
	response.instantiate();
	ERR_PRINT_OFF;
	server.test_handle_mcp_stateless_post(_make_test_context("POST", headers, String()), response);
	ERR_PRINT_ON;
	CHECK(response->get_status() == 400);
}

void test_justamcp_http_oauth_rejects_invalid_credentials() {
	JustAMCPTestServerFixture fixture;
	JustAMCPServer &server = fixture.get_server();
	const bool prev_enabled = bool(GLOBAL_GET("blazium/justamcp/oauth_enabled"));
	const String prev_id = String(GLOBAL_GET("blazium/justamcp/client_id"));
	const String prev_secret = String(GLOBAL_GET("blazium/justamcp/client_secret"));
	ProjectSettings::get_singleton()->set_setting("blazium/justamcp/oauth_enabled", true);
	ProjectSettings::get_singleton()->set_setting("blazium/justamcp/client_id", "test-client");
	ProjectSettings::get_singleton()->set_setting("blazium/justamcp/client_secret", "test-secret");

	Dictionary headers;
	headers["authorization"] = "Bearer wrong-secret";
	headers["x-client-id"] = "test-client";
	Ref<HTTPResponse> response;
	response.instantiate();
	ERR_PRINT_OFF;
	CHECK(!server.test_validate_mcp_oauth(_make_test_context("POST", headers), response));
	ERR_PRINT_ON;
	CHECK(response->get_status() == 401);

	ProjectSettings::get_singleton()->set_setting("blazium/justamcp/oauth_enabled", prev_enabled);
	ProjectSettings::get_singleton()->set_setting("blazium/justamcp/client_id", prev_id);
	ProjectSettings::get_singleton()->set_setting("blazium/justamcp/client_secret", prev_secret);
}

void test_justamcp_http_two_session_pending_isolation() {
	JustAMCPTestServerFixture fixture;
	JustAMCPServer &server = fixture.get_server();
	MCPSessionManager *session_manager = server.test_get_session_manager();
	TEST_FAIL_COND(session_manager == nullptr, "Session manager is required");

	CHECK(session_manager->test_try_set_pending_post_sse("iso-session-a", "{\"id\":1}"));
	CHECK(session_manager->test_try_set_pending_post_sse("iso-session-b", "{\"id\":2}"));
	CHECK(session_manager->test_peek_pending_post_sse_body("iso-session-a").contains("\"id\":1"));
	CHECK(session_manager->test_peek_pending_post_sse_body("iso-session-b").contains("\"id\":2"));
}

void test_justamcp_orphan_send_tool_result_route_fallback() {
	JustAMCPTestServerFixture fixture;
	JustAMCPServer &server = fixture.get_server();
	MCPSessionManager *session_manager = server.test_get_session_manager();
	TEST_FAIL_COND(session_manager == nullptr, "Session manager is required");

	session_manager->bind_request_tool_route(909, "orphan-session", 77);
	server.test_clear_last_send_tool_result();
	Dictionary ok;
	ok["ok"] = true;
	server.send_tool_result(909, true, ok, "");
	const Dictionary rpc_result = server.test_peek_last_send_tool_result();
	CHECK(rpc_result.has("result"));
}

void test_justamcp_legacy_sse_broadcast_tracking() {
	JustAMCPTestServerFixture fixture;
	JustAMCPServer &server = fixture.get_server();
	MCPSessionManager *session_manager = server.test_get_session_manager();
	TEST_FAIL_COND(session_manager == nullptr, "Session manager is required");

	server.test_set_current_sse_connection_id(44);
	session_manager->track_legacy_broadcast_connection(44);
	CHECK(server.test_count_notification_broadcast_targets() == 1);
	server.test_set_current_sse_connection_id(55);
	CHECK(server.test_count_notification_broadcast_targets() == 2);
	session_manager->untrack_legacy_broadcast_connection(44);
	CHECK(server.test_count_notification_broadcast_targets() == 1);
}

void test_justamcp_mcp_config_json_uses_streamable_mcp_path() {
#ifdef TOOLS_ENABLED
	const String cursor_cfg = JustAMCPEditorPlugin::get_mcp_config_json(JustAMCPEditorPlugin::MCP_CONFIG_CURSOR);
	const String ag_cfg = JustAMCPEditorPlugin::get_mcp_config_json(JustAMCPEditorPlugin::MCP_CONFIG_ANTIGRAVITY);
	const String opencode_cfg = JustAMCPEditorPlugin::get_mcp_config_json(JustAMCPEditorPlugin::MCP_CONFIG_OPENCODE);
	CHECK(cursor_cfg.contains("/mcp"));
	CHECK(!cursor_cfg.contains("/sse"));
	CHECK(ag_cfg.contains("/mcp"));
	CHECK(!ag_cfg.contains("\"/sse\""));
	CHECK(opencode_cfg.contains("\"$schema\": \"https://opencode.ai/config.json\""));
	CHECK(opencode_cfg.contains("\"type\": \"remote\""));
	CHECK(opencode_cfg.contains("/mcp"));
	CHECK(opencode_cfg.contains("\"disabled\": false"));
	CHECK(!opencode_cfg.contains("\"enabled\""));
#else
	SUCCEED();
#endif
}

void test_justamcp_http_catalogs_after_initialize() {
	JustAMCPTestServerFixture fixture;
	JustAMCPServer &server = fixture.get_server();
	MCPSessionManager *session_manager = server.test_get_session_manager();
	TEST_FAIL_COND(session_manager == nullptr, "Session manager is required");

	Dictionary init_headers;
	init_headers["Accept"] = "application/json";
	init_headers["Content-Type"] = "application/json";
	const String init_body = "{\"jsonrpc\":\"2.0\",\"id\":1,\"method\":\"initialize\",\"params\":{\"protocolVersion\":\"2024-11-05\",\"capabilities\":{},\"clientInfo\":{\"name\":\"catalog\",\"version\":\"1.0\"}}}";
	Ref<HTTPResponse> init_response;
	init_response.instantiate();
	CHECK(session_manager->handle_mcp_post(_make_test_context("POST", init_headers, init_body), init_response));
	const String session_id = _get_response_header(init_response, "MCP-Session-Id");
	CHECK(!session_id.is_empty());

	Dictionary headers = init_headers;
	headers["MCP-Session-Id"] = session_id;

	const char *methods[] = { "tools/list", "prompts/list", "resources/list", "resources/templates/list", nullptr };
	const char *result_keys[] = { "tools", "prompts", "resources", "resourceTemplates", nullptr };
	for (int i = 0; methods[i]; i++) {
		const String body = "{\"jsonrpc\":\"2.0\",\"id\":" + itos(i + 2) + ",\"method\":\"" + String(methods[i]) + "\",\"params\":{}}";
		Ref<HTTPResponse> response;
		response.instantiate();
		CHECK(session_manager->handle_mcp_post(_make_test_context("POST", headers, body), response));
		const int status = response->get_status();
		const bool ok_status = status == 200 || status == 202;
		CHECK(ok_status);
		if (response->get_body().is_empty()) {
			continue;
		}
		Ref<JSON> json;
		json.instantiate();
		CHECK(json->parse(response->get_body()) == OK);
		CHECK(json->get_data().get_type() == Variant::DICTIONARY);
		Dictionary root = json->get_data();
		CHECK(!root.has("error"));
		CHECK(root.has("result"));
		CHECK(Dictionary(root["result"]).has(result_keys[i]));
	}
}

void test_justamcp_http_dual_accept_tools_list_returns_json() {
	JustAMCPTestServerFixture fixture;
	JustAMCPServer &server = fixture.get_server();
	MCPSessionManager *session_manager = server.test_get_session_manager();
	TEST_FAIL_COND(session_manager == nullptr, "Session manager is required");

	const String init_body = "{\"jsonrpc\":\"2.0\",\"id\":1,\"method\":\"initialize\",\"params\":{\"protocolVersion\":\"2024-11-05\",\"capabilities\":{},\"clientInfo\":{\"name\":\"dual-list\",\"version\":\"1.0\"}}}";
	Ref<HTTPResponse> init_response;
	init_response.instantiate();
	CHECK(session_manager->handle_mcp_post(_make_test_context("POST", _streamable_headers(), init_body), init_response));
	const String session_id = _get_response_header(init_response, "MCP-Session-Id");
	CHECK(!session_id.is_empty());

	const String list_body = "{\"jsonrpc\":\"2.0\",\"id\":2,\"method\":\"tools/list\",\"params\":{}}";
	Ref<HTTPResponse> response;
	response.instantiate();
	CHECK(session_manager->handle_mcp_post(_make_test_context("POST", _streamable_headers(session_id), list_body), response));
	CHECK(!response->is_sse_response());
	CHECK(response->get_status() == 200);
	CHECK(!response->get_body().is_empty());
	CHECK(session_manager->test_peek_pending_post_sse_body(session_id).is_empty());

	Ref<JSON> json;
	json.instantiate();
	CHECK(json->parse(response->get_body()) == OK);
	CHECK(json->get_data().get_type() == Variant::DICTIONARY);
	Dictionary root = json->get_data();
	CHECK(!root.has("error"));
	CHECK(!root.has("handled"));
	CHECK(root.has("jsonrpc"));
	CHECK(root.has("result"));
	Dictionary result = root["result"];
	CHECK(result.has("tools"));
	CHECK(Array(result["tools"]).size() > 0);
}

void test_justamcp_http_dual_accept_tools_call_uses_sse() {
	JustAMCPTestServerFixture fixture;
	JustAMCPServer &server = fixture.get_server();
	MCPSessionManager *session_manager = server.test_get_session_manager();
	TEST_FAIL_COND(session_manager == nullptr, "Session manager is required");

	const String init_body = "{\"jsonrpc\":\"2.0\",\"id\":1,\"method\":\"initialize\",\"params\":{\"protocolVersion\":\"2024-11-05\",\"capabilities\":{},\"clientInfo\":{\"name\":\"dual-call\",\"version\":\"1.0\"}}}";
	Ref<HTTPResponse> init_response;
	init_response.instantiate();
	CHECK(session_manager->handle_mcp_post(_make_test_context("POST", _streamable_headers(), init_body), init_response));
	const String session_id = _get_response_header(init_response, "MCP-Session-Id");
	CHECK(!session_id.is_empty());

	const String tool_body = "{\"jsonrpc\":\"2.0\",\"id\":2,\"method\":\"tools/call\",\"params\":{\"name\":\"blazium_list_toolsets\",\"arguments\":{}}}";
	Ref<HTTPResponse> sse;
	sse.instantiate();
	CHECK(session_manager->handle_mcp_post(_make_test_context("POST", _streamable_headers(session_id), tool_body), sse));
	CHECK(sse->is_sse_response());
	CHECK(sse->get_status() != 409);
	CHECK(session_manager->test_peek_pending_post_sse_body(session_id).contains("tools/call"));
}

void test_justamcp_mcp_config_client_field_shapes() {
#ifdef TOOLS_ENABLED
	struct Case {
		const char *client;
		const char *root;
		const char *url_key;
		const char *type;
	};
	const Case examples[] = {
		{ "antigravity", "mcpServers", "serverUrl", "" },
		{ "cursor", "mcpServers", "url", "" },
		{ "opencode", "mcp", "url", "remote" },
		{ "claude", "mcpServers", "url", "http" },
		{ "vscode", "servers", "url", "http" },
		{ "gemini", "mcpServers", "httpUrl", "" },
		{ "grok", "mcp_servers", "url", "" },
		{ "devin", "mcpServers", "url", "" },
		{ "codex", "mcp_servers", "url", "" },
		{ "opencode-v1", "mcp", "url", "remote" },
		{ "copilot", "mcpServers", "url", "http" },
		{ "kiro", "mcpServers", "url", "" },
		{ "zed", "context_servers", "url", "" },
		{ "amp", "amp.mcpServers", "url", "" },
		{ "cline", "mcpServers", "url", "streamableHttp" },
		{ "roo", "mcpServers", "url", "streamable-http" },
		{ "openclaw", "mcp", "url", "streamable-http" },
	};
	const Array profiles = JustAMCPAgentPolicy::client_profiles();
	CHECK(profiles.size() == JustAMCPEditorPlugin::MCP_CONFIG_COUNT);
	CHECK(profiles.size() == int(sizeof(examples) / sizeof(Case)));
	int slot = 0;
	for (const Case &example : examples) {
		const String id = example.client;
		const Dictionary profile = profiles[slot];
		CHECK(String(profile["id"]) == id);
		CHECK(!String(profile["path"]).is_empty());
		const String snippet = JustAMCPAgentPolicy::client_config(id);
		const String preview = JustAMCPEditorPlugin::get_mcp_config_json(static_cast<JustAMCPEditorPlugin::MCPConfigClient>(slot++));
		CHECK(preview.contains("/mcp"));
		CHECK(!snippet.contains("blazium-mcp"));
		if (id == "codex" || id == "grok") {
			CHECK(snippet.begins_with("[mcp_servers.blazium]\nurl = \"http://127.0.0.1:"));
			CHECK(snippet.contains(id == "codex" ? "bearer_token_env_var = \"BLAZIUM_MCP_TOKEN\"" : "Bearer ${BLAZIUM_MCP_TOKEN}"));
			CHECK(!snippet.contains("bearer_token ="));
			CHECK(!snippet.contains(JustAMCPAgentPolicy::instance_bearer()));
			continue;
		}
		const Dictionary config = JSON::parse_string(snippet);
		Dictionary servers = config[example.root];
		if (id == "opencode" || id == "openclaw") {
			servers = servers["servers"];
		}
		Dictionary server = servers["blazium"];
		if (id == "cline") {
			server = server["transport"];
		}
		if (id == "opencode") {
			CHECK(!server.has("enabled"));
			CHECK(!bool(server.get("disabled", true)));
		} else if (id == "opencode-v1") {
			CHECK(!server.has("disabled"));
			CHECK(bool(server.get("enabled", false)));
		}
		CHECK(String(server[example.url_key]).begins_with("http://127.0.0.1:"));
		CHECK(String(server[example.url_key]).ends_with("/mcp"));
		CHECK(String(server.get(id == "openclaw" ? "transport" : "type", "")) == example.type);
		const Dictionary headers = server["headers"];
		CHECK(JustAMCPAgentPolicy::bearer_authorizes(headers["Authorization"]));
	}
	CHECK(JustAMCPAgentPolicy::client_config("windsurf") == JustAMCPAgentPolicy::client_config("devin"));
	CHECK(JustAMCPAgentPolicy::client_config("unknown").is_empty());
	CHECK(!bool(JustAMCPAgentPolicy::write_client_config("unknown", "")["ok"]));
	CHECK(!bool(JustAMCPAgentPolicy::write_client_config("cursor", "../outside")["ok"]));

	const String path = "user://justamcp-test-config-" + itos(Time::get_singleton()->get_ticks_usec());
	// Filtered test runs start without a user folder. Exercise first-install
	// creation before opening the existing-file fixtures.
	const Dictionary created = JustAMCPAgentPolicy::write_client_config("cursor", path);
	CHECK(bool(created["written"]));
	if (!bool(created["written"])) {
		return;
	}
#ifdef UNIX_ENABLED
	// The file holds the key of the local server, so only its owner may read it.
	const bool safe_saving = FileAccess::is_backup_save_enabled();
	for (const bool safe : { false, true }) {
		FileAccess::set_backup_save(safe);
		CHECK(FileAccess::set_unix_permissions(path, 0644) == OK);
		CHECK(bool(JustAMCPAgentPolicy::write_client_config("cursor", path)["written"]));
		CHECK(int64_t(FileAccess::get_unix_permissions(path)) == 0600);
	}
	FileAccess::set_backup_save(safe_saving);
#endif
	auto verify_merge = [&path](const String &p_id, const String &p_original, bool p_valid) {
		Ref<FileAccess> fixture = FileAccess::open(path, FileAccess::WRITE);
		CHECK(fixture.is_valid());
		if (fixture.is_null()) {
			return;
		}
		fixture->store_string(p_original);
		fixture.unref();
		const Dictionary updated = JustAMCPAgentPolicy::write_client_config(p_id, path);
		CHECK(bool(updated["ok"]) == p_valid);
		CHECK(bool(updated["written"]) == p_valid);
		CHECK(!String(updated.get("config", "")).contains("untouched"));
		const String merged = FileAccess::get_file_as_string(path);
		if (p_valid) {
			CHECK(merged.contains("untouched"));
			CHECK(merged.contains("blazium"));
			CHECK(merged.contains("/mcp"));
			CHECK(bool(JustAMCPAgentPolicy::write_client_config(p_id, path)["ok"]));
			CHECK(FileAccess::get_file_as_string(path) == merged);
		} else {
			CHECK(merged == p_original);
		}
	};
	verify_merge("claude", R"({"theme":"light","mcpServers":{"other":{"command":"untouched"}}})", true);
	verify_merge("opencode", R"({"mcp":{"servers":{"other":{"url":"untouched"}}}})", true);
	verify_merge("opencode", R"({"mcp":{"servers":{"blazium":{"type":"remote","url":"http://127.0.0.1:1234/mcp","disabled":true},"other":{"type":"remote","url":"http://untouched.invalid/mcp"}}}})", true);
	CHECK(FileAccess::get_file_as_string(path).contains("\"disabled\": true"));
	verify_merge("opencode", R"({"mcp":{"servers":{"blazium":{"type":"remote","url":"http://127.0.0.1:1234/mcp","enabled":false},"other":{"type":"remote","url":"http://untouched.invalid/mcp"}}}})", true);
	CHECK(FileAccess::get_file_as_string(path).contains("\"disabled\": true"));
	CHECK(!FileAccess::get_file_as_string(path).contains("\"enabled\""));
	verify_merge("opencode", R"({"mcp":{"servers":{"blazium":{"type":"remote","url":"http://127.0.0.1:1234/mcp","enabled":true},"other":{"type":"remote","url":"http://untouched.invalid/mcp"}}}})", true);
	CHECK(FileAccess::get_file_as_string(path).contains("\"disabled\": false"));
	verify_merge("opencode-v1", R"({"mcp":{"blazium":{"type":"remote","url":"http://127.0.0.1:1234/mcp","enabled":false},"other":{"type":"remote","url":"http://untouched.invalid/mcp"}}})", true);
	CHECK(FileAccess::get_file_as_string(path).contains("\"enabled\": false"));
	verify_merge("opencode", R"({"mcp":{"servers":{"blazium":{"enabled":true,"disabled":true}}}})", false);
	verify_merge("opencode", R"({"mcp":{"servers":{"blazium":{"disabled":"false"}}}})", false);
	verify_merge("opencode", R"({"mcp":{"servers":{"blazium":{"command":["other"]}}}})", false);
	verify_merge("opencode", R"({"mcp":{"blazium":{"enabled":true}}})", false);
	verify_merge("opencode-v1", R"({"mcp":{"blazium":{"enabled":null}}})", false);
	verify_merge("opencode", R"({"mcp":{"other":{"type":"remote","url":"http://untouched.invalid/mcp"}}})", false);
	verify_merge("opencode", R"({"mcp":{"servers":{},"other":{"type":"remote","url":"http://untouched.invalid/mcp"}}})", false);
	verify_merge("opencode", R"({"mcp":{"servers":{"type":"remote","url":"http://untouched.invalid/mcp"}}})", false);
	verify_merge("opencode", R"({"mcp":{"timeout":{"type":"remote","url":"http://untouched.invalid/mcp"}}})", false);
	verify_merge("opencode", R"({"mcp":{"timeout":{"catalog":0}}})", false);
	verify_merge("opencode-v1", R"({"mcp":{"timeout":{"startup":30000}}})", false);
	verify_merge("opencode-v1", R"({"mcp":{"timeout":{"execution":45000},"other":{"type":"remote","url":"http://untouched.invalid/mcp"}}})", false);
	verify_merge("opencode", R"({"mcp":{"timeout":{"startup":30000,"catalog":10000,"execution":45000},"servers":{"other":{"type":"remote","url":"http://untouched.invalid/mcp"}}}})", true);
	const Dictionary refreshed = JSON::parse_string(FileAccess::get_file_as_string(path));
	const Dictionary mcp = refreshed["mcp"];
	const Dictionary timeout = mcp["timeout"];
	CHECK(int(timeout["startup"]) == 30000);
	CHECK(int(timeout["catalog"]) == 10000);
	CHECK(int(timeout["execution"]) == 45000);
	const Dictionary peers = mcp["servers"];
	const Dictionary other = peers["other"];
	CHECK(String(other["url"]) == "http://untouched.invalid/mcp");
	CHECK(peers.has("blazium"));
	verify_merge("grok", "[mcp_servers.other]\nurl = \"untouched\"\n", true);
	verify_merge("codex", "[mcp_servers.blazium]\nurl = \"old\"\n[mcp_servers.other]\nurl = \"untouched\"\n", true);
	verify_merge("vscode", "{broken", false);
	verify_merge("cursor", R"({"mcpServers":[]})", false);
	verify_merge("opencode-v1", R"({"mcp":{"servers":{"other":{}}}})", false);
	verify_merge("codex", "[mcp_servers.blazium.headers]\nextra=\"untouched\"", false);
	DirAccess::remove_absolute(ProjectSettings::get_singleton()->globalize_path(path));
#else
	SUCCEED();
#endif
}

void test_justamcp_mcp_config_json_uses_cli_port() {
#ifdef TOOLS_ENABLED
	JustAMCPCliArgs::set_test_mcp_port(16526);
	const String cursor_cfg = JustAMCPEditorPlugin::get_mcp_config_json(JustAMCPEditorPlugin::MCP_CONFIG_CURSOR);
	const String ag_cfg = JustAMCPEditorPlugin::get_mcp_config_json(JustAMCPEditorPlugin::MCP_CONFIG_ANTIGRAVITY);
	JustAMCPCliArgs::clear_test_overrides();
	CHECK(cursor_cfg.contains("http://127.0.0.1:16526/mcp"));
	CHECK(ag_cfg.contains("http://127.0.0.1:16526/mcp"));
#else
	SUCCEED();
#endif
}

#else
void test_justamcp_http_initialize_creates_session() {
	TEST_FAIL_COND(true, "MODULE_HTTPSERVER_ENABLED is required for HTTP integration tests");
}
void test_justamcp_http_initialize_json_only_accept_creates_session() {
	TEST_FAIL_COND(true, "MODULE_HTTPSERVER_ENABLED is required for HTTP integration tests");
}
void test_justamcp_http_post_sse_conflict_409() {
	TEST_FAIL_COND(true, "MODULE_HTTPSERVER_ENABLED is required for HTTP integration tests");
}
void test_justamcp_http_delete_teardown() {
	TEST_FAIL_COND(true, "MODULE_HTTPSERVER_ENABLED is required for HTTP integration tests");
}
void test_justamcp_http_cors_preflight() {
	TEST_FAIL_COND(true, "MODULE_HTTPSERVER_ENABLED is required for HTTP integration tests");
}
void test_justamcp_http_stateless_empty_body_400() {
	TEST_FAIL_COND(true, "MODULE_HTTPSERVER_ENABLED is required for HTTP integration tests");
}
void test_justamcp_http_oauth_rejects_invalid_credentials() {
	TEST_FAIL_COND(true, "MODULE_HTTPSERVER_ENABLED is required for HTTP integration tests");
}
void test_justamcp_http_two_session_pending_isolation() {
	TEST_FAIL_COND(true, "MODULE_HTTPSERVER_ENABLED is required for HTTP integration tests");
}
void test_justamcp_orphan_send_tool_result_route_fallback() {
	TEST_FAIL_COND(true, "MODULE_HTTPSERVER_ENABLED is required for HTTP integration tests");
}
void test_justamcp_legacy_sse_broadcast_tracking() {
	TEST_FAIL_COND(true, "MODULE_HTTPSERVER_ENABLED is required for HTTP integration tests");
}
void test_justamcp_mcp_config_json_uses_streamable_mcp_path() {
	TEST_FAIL_COND(true, "MODULE_HTTPSERVER_ENABLED is required for HTTP integration tests");
}
void test_justamcp_http_catalogs_after_initialize() {
	TEST_FAIL_COND(true, "MODULE_HTTPSERVER_ENABLED is required for HTTP integration tests");
}
void test_justamcp_mcp_config_client_field_shapes() {
	TEST_FAIL_COND(true, "MODULE_HTTPSERVER_ENABLED is required for HTTP integration tests");
}
void test_justamcp_mcp_config_json_uses_cli_port() {
	TEST_FAIL_COND(true, "MODULE_HTTPSERVER_ENABLED is required for HTTP integration tests");
}
#endif

#endif
