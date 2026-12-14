/**************************************************************************/
/*  test_justamcp_hang_fixes.cpp                                          */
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

#include "test_justamcp_hang_fixes.h"

#include "test_justamcp_fixture.h"

#ifdef TESTS_ENABLED

#include "../justamcp_cli_args.h"
#include "../justamcp_server.h"
#include "../tools/justamcp_agent_policy.h"
#include "../tools/justamcp_readonly_tools.h"
#include "../tools/justamcp_settings_resolver.h"

#include "core/config/project_settings.h"
#include "tests/test_macros.h"

void test_justamcp_reused_request_id_does_not_leak_write_slot() {
#if defined(MODULE_HTTPSERVER_ENABLED)
	JustAMCPTestServerFixture fixture;
	JustAMCPServer &server = fixture.get_server();

	Dictionary queue_full;
	MCPToolQueueEntry *first = server.test_enqueue_tool_request(3, "blazium_create_node", Dictionary(), queue_full);
	REQUIRE(first != nullptr);
	server.test_set_in_flight_entries(first, nullptr);
	server.test_clear_last_send_tool_result();
	server.send_tool_result(3, true, Dictionary(), "");
	CHECK(!server.test_peek_last_send_tool_result().is_empty());
	CHECK(server.test_get_in_flight_write() == nullptr);

	// Reusing JSON-RPC id=3 on a new request must clear the prior tombstone, send the result,
	// and release current_write cleanly.
	MCPToolQueueEntry *second = server.test_enqueue_tool_request(3, "blazium_create_node", Dictionary(), queue_full);
	REQUIRE(second != nullptr);
	server.test_set_in_flight_entries(second, nullptr);
	server.test_clear_last_send_tool_result();
	server.send_tool_result(3, true, Dictionary(), "");
	CHECK(!server.test_peek_last_send_tool_result().is_empty());
	CHECK(server.test_get_in_flight_write() == nullptr);
#endif
}

void test_justamcp_policy_unwraps_call_toolset_and_execute_tool() {
#ifdef TOOLS_ENABLED
	const String sid = "test-readonly-unwrap-session";
	JustAMCPAgentPolicy::open_session(sid, "test-agent", true);

	// Readonly inner tool via call_toolset must succeed on a read-only session.
	Dictionary ro_args;
	ro_args["_session_id"] = sid;
	ro_args["toolset_name"] = "Session";
	ro_args["tool_name"] = "blazium_session_capabilities";
	ro_args["arguments"] = Dictionary();
	Dictionary early;
	CHECK(!JustAMCPAgentPolicy::before_execute("blazium_call_toolset", ro_args, early));
	JustAMCPAgentPolicy::after_execute("blazium_call_toolset", ro_args, Dictionary());

	// Control tool (session_set_access) via call_toolset must succeed on a read-only session.
	Dictionary ctrl_args;
	ctrl_args["_session_id"] = sid;
	ctrl_args["toolset_name"] = "Session";
	ctrl_args["tool_name"] = "blazium_session_set_access";
	Dictionary inner;
	inner["mode"] = "write";
	ctrl_args["arguments"] = inner;
	early.clear();
	CHECK(!JustAMCPAgentPolicy::before_execute("blazium_call_toolset", ctrl_args, early));
	JustAMCPAgentPolicy::after_execute("blazium_call_toolset", ctrl_args, Dictionary());

	// Mutating inner tool via call_toolset must still be rejected on a read-only session.
	Dictionary write_args;
	write_args["_session_id"] = sid;
	write_args["toolset_name"] = "Scene";
	write_args["tool_name"] = "blazium_create_node";
	write_args["arguments"] = Dictionary();
	early.clear();
	CHECK(JustAMCPAgentPolicy::before_execute("blazium_call_toolset", write_args, early));
	CHECK(bool(early.get("read_only", false)));
	// The executor always pairs before_execute with after_execute (even on early
	// rejection) so the session stack is popped. Mirror that here.
	JustAMCPAgentPolicy::after_execute("blazium_call_toolset", write_args, early);

	JustAMCPAgentPolicy::close_session(sid);
#endif
}

void test_justamcp_instance_bearer_has_128_bit_entropy() {
#ifdef TOOLS_ENABLED
	const String bearer = JustAMCPAgentPolicy::instance_bearer();
	CHECK(bearer.begins_with("jamcp-"));
	const String hex = bearer.substr(6);
	CHECK(hex.length() == 32);
	for (int i = 0; i < hex.length(); i++) {
		const char32_t c = hex[i];
		const bool is_hex = (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f');
		CHECK(is_hex);
	}
#endif
}

void test_justamcp_cli_oauth_override_does_not_mutate_project_settings() {
	ProjectSettings *ps = ProjectSettings::get_singleton();
	REQUIRE(ps != nullptr);
	const Variant prev_enabled = ps->get_setting("blazium/justamcp/oauth_enabled", false);
	const Variant prev_id = ps->get_setting("blazium/justamcp/client_id", "");
	const Variant prev_secret = ps->get_setting("blazium/justamcp/client_secret", "");

	ps->set_setting("blazium/justamcp/oauth_enabled", false);
	ps->set_setting("blazium/justamcp/client_id", "");
	ps->set_setting("blazium/justamcp/client_secret", "");

	JustAMCPCliArgs::set_test_mcp_oauth("cli-test-id", "cli-test-secret");
	CHECK(JustAMCPCliArgs::has_mcp_oauth_override());
	CHECK(JustAMCPSettingsResolver::resolve_bool("blazium/justamcp/oauth_enabled", false));
	CHECK(JustAMCPSettingsResolver::resolve_string("blazium/justamcp/client_id") == "cli-test-id");
	CHECK(JustAMCPSettingsResolver::resolve_string("blazium/justamcp/client_secret") == "cli-test-secret");

	// ProjectSettings itself must remain untouched (no secret persisted to project.godot).
	CHECK(!bool(ps->get_setting("blazium/justamcp/oauth_enabled", false)));
	CHECK(String(ps->get_setting("blazium/justamcp/client_id", "")).is_empty());
	CHECK(String(ps->get_setting("blazium/justamcp/client_secret", "")).is_empty());

	JustAMCPCliArgs::clear_test_overrides();
	ps->set_setting("blazium/justamcp/oauth_enabled", prev_enabled);
	ps->set_setting("blazium/justamcp/client_id", prev_id);
	ps->set_setting("blazium/justamcp/client_secret", prev_secret);
}

void test_justamcp_readonly_registry_includes_probes() {
	CHECK(JustAMCPReadonlyTools::is_readonly_tool("blazium_editor_is_playing"));
	CHECK(JustAMCPReadonlyTools::is_readonly_tool("blazium_autowork_is_running"));
	CHECK(JustAMCPReadonlyTools::is_readonly_tool("blazium_autowork_list_tests"));
	CHECK(JustAMCPReadonlyTools::is_readonly_tool("blazium_get_runtime_status"));
	CHECK(JustAMCPReadonlyTools::is_readonly_tool("blazium_project_state"));
}

#endif
