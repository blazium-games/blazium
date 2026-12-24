/**************************************************************************/
/*  test_justaacp_client.cpp                                              */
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

#pragma once

#ifdef TOOLS_ENABLED

#include "../justaacp_client.h"
#include "../justaacp_security.h"

#include "tests/test_macros.h"

namespace TestJustAACPClient {

TEST_CASE("[JustAACP] Workspace path confinement, high-risk writes, and env filtering") {
	String abs;
	String err;
	CHECK(JustAACPSecurity::resolve_workspace_path("D:/workspace/proj", "scripts/player.gd", abs, err));
	CHECK(abs == "D:/workspace/proj/scripts/player.gd");

	CHECK(JustAACPSecurity::resolve_workspace_path("D:/workspace/proj", "res://scenes/main.tscn", abs, err));
	CHECK(abs == "D:/workspace/proj/scenes/main.tscn");

	CHECK(!JustAACPSecurity::resolve_workspace_path("D:/workspace/proj", "../../etc/passwd", abs, err));
	CHECK(err.begins_with("denied:"));

	CHECK(JustAACPSecurity::is_high_risk_write_path(".git/hooks/pre-commit"));
	CHECK(JustAACPSecurity::is_high_risk_write_path(".mcp.json"));
	CHECK(JustAACPSecurity::is_high_risk_write_path("project.godot"));
	CHECK(!JustAACPSecurity::is_high_risk_write_path("scripts/enemy.gd"));

	CHECK(JustAACPSecurity::is_dangerous_env_var("LD_PRELOAD"));
	CHECK(JustAACPSecurity::is_dangerous_env_var("DYLD_INSERT_LIBRARIES"));
	CHECK(JustAACPSecurity::is_dangerous_env_var("NODE_OPTIONS"));
	CHECK(JustAACPSecurity::is_dangerous_env_var("PYTHONPATH"));
	CHECK(!JustAACPSecurity::is_dangerous_env_var("BLAZIUM_PORT"));

	Dictionary raw_env;
	raw_env["LD_PRELOAD"] = "/tmp/evil.so";
	raw_env["BLAZIUM_PORT"] = "6506";
	Dictionary safe_env = JustAACPSecurity::filter_env(raw_env);
	CHECK(!safe_env.has("LD_PRELOAD"));
	CHECK(String(safe_env.get("BLAZIUM_PORT", "")) == "6506");
}

TEST_CASE("[JustAACP] Session setup injects blazium-cli mcp and protocol handles session updates") {
	JustAACPClient *client = memnew(JustAACPClient);
	client->set_workspace_root("D:/workspace/proj");
	client->set_capture_outbound_for_tests(true);

	Dictionary params = client->build_session_new_params("");
	CHECK(String(params.get("cwd", "")) == "D:/workspace/proj");
	Array mcp_servers = params.get("mcpServers", Array());
	bool found_cli = false;
	for (int i = 0; i < mcp_servers.size(); i++) {
		Dictionary srv = mcp_servers[i];
		if (String(srv.get("name", "")) == "blazium-cli-mcp") {
			found_cli = true;
		}
	}
	CHECK(found_cli);
	Dictionary meta = params.get("_meta", Dictionary());
	Dictionary ai_caps = meta.get("blaziumAiCapabilities", Dictionary());
	CHECK(ai_caps.has("ai_context_enabled"));
	CHECK(ai_caps.has("llama_cpp_enabled"));
	CHECK(ai_caps.has("sherpa_onnx_enabled"));

	// Initialize handshake -> session/new auto-request.
	const int64_t init_id = client->send_initialize();
	client->take_test_outbound_messages();

	Dictionary init_resp;
	init_resp["jsonrpc"] = "2.0";
	init_resp["id"] = init_id;
	init_resp["result"] = Dictionary();
	client->handle_incoming_message(init_resp);
	CHECK(client->is_initialized());

	Array after_init = client->take_test_outbound_messages();
	REQUIRE(after_init.size() == 1);
	Dictionary sess_req = after_init[0];
	CHECK(String(sess_req.get("method", "")) == "session/new");

	// Simulate session/new response + session/update notifications.
	Dictionary sess_resp;
	sess_resp["jsonrpc"] = "2.0";
	sess_resp["id"] = sess_req["id"];
	Dictionary sess_res;
	sess_res["sessionId"] = "sess_123";
	Dictionary modes;
	modes["currentModeId"] = "verify";
	sess_res["modes"] = modes;
	sess_resp["result"] = sess_res;
	client->handle_incoming_message(sess_resp);
	CHECK(client->get_session_id() == "sess_123");
	CHECK(client->get_current_mode() == "verify");

	// High-risk fs/write_text_file without allow_high_risk returns JSON-RPC error.
	Dictionary write_req;
	write_req["jsonrpc"] = "2.0";
	write_req["id"] = 99;
	write_req["method"] = "fs/write_text_file";
	Dictionary wparams;
	wparams["path"] = ".git/hooks/pre-commit";
	wparams["content"] = "#!/bin/sh\n";
	write_req["params"] = wparams;
	client->handle_incoming_message(write_req);

	Array write_out = client->take_test_outbound_messages();
	REQUIRE(write_out.size() == 1);
	Dictionary write_resp = write_out[0];
	CHECK(write_resp.has("error"));

	// Permission response sends ACP selected outcome.
	client->respond_permission(42, "selected", "allow_once");
	Array perm_out = client->take_test_outbound_messages();
	REQUIRE(perm_out.size() == 1);
	Dictionary perm_resp = perm_out[0];
	CHECK(int(perm_resp.get("id", 0)) == 42);

	memdelete(client);
}

} // namespace TestJustAACPClient

#endif
