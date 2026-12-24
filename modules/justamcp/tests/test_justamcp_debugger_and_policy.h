/**************************************************************************/
/*  test_justamcp_debugger_and_policy.cpp                                 */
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

#include "../justamcp_image_registry.h"
#include "../tools/justamcp_agent_policy.h"
#include "../tools/justamcp_category_registry.h"
#include "../tools/justamcp_debugger_tools.h"
#include "../tools/justamcp_error_taxonomy.h"
#include "../tools/justamcp_json_rpc_helpers.h"
#include "../tools/justamcp_readonly_tools.h"
#include "../tools/justamcp_tool_executor.h"

#include "tests/test_macros.h"

namespace TestJustAMCPDebuggerAndPolicy {

static bool _has_tool(const Array &p_schemas, const String &p_name) {
	for (int i = 0; i < p_schemas.size(); i++) {
		const Dictionary s = p_schemas[i];
		if (String(s.get("name", "")) == p_name) {
			return true;
		}
	}
	return false;
}

TEST_CASE("[JustAMCP] Error taxonomy prefixes and formatting") {
	CHECK(justamcp_has_standard_error_prefix("validation: missing arg"));
	CHECK(justamcp_has_standard_error_prefix("denied: eval disabled"));
	CHECK(justamcp_has_standard_error_prefix("no_game_session: not running"));
	CHECK(!justamcp_has_standard_error_prefix("some unstructured message"));

	const String formatted = justamcp_format_error(JUSTAMCP_ERR_VALIDATION, "path required");
	CHECK(formatted == "validation: path required");
	CHECK(justamcp_format_error(JUSTAMCP_ERR_TIMEOUT, formatted) == formatted);

	Dictionary err = justamcp_make_error(JUSTAMCP_ERR_NOT_READY, "editor initializing");
	CHECK(!bool(err.get("ok", true)));
	CHECK(String(err.get("error_category", "")) == "not_ready");
	CHECK(String(err.get("error", "")) == "not_ready: editor initializing");
}

TEST_CASE("[JustAMCP] ImageRegistry redacts base64 payloads into handles and MCP ImageContent") {
	JustAMCPImageRegistry::clear();
	const String fake_b64 = "iVBORw0KGgoAAAANSUhEUgAAAAEAAAABCAYAAAAfFcSJAAAADUlEQVR42mP8z8BQDwAEhQGAhKmMIQAAAABJRU5ErkJggg==";

	Dictionary payload;
	payload["ok"] = true;
	payload["path"] = "res://captures/shot.png";
	payload["image_base64"] = fake_b64;
	payload["width"] = 1;
	payload["height"] = 1;

	Dictionary rpc = JustAMCPJsonRpcHelpers::format_tool_result(true, payload, "");
	Dictionary res = rpc.get("result", Dictionary());
	Array content = res.get("content", Array());
	REQUIRE(content.size() == 2);

	Dictionary text_block = content[0];
	CHECK(String(text_block.get("type", "")) == "text");
	CHECK(!String(text_block.get("text", "")).contains(fake_b64));
	CHECK(String(text_block.get("text", "")).contains("__blazium_image_id"));
	CHECK(String(text_block.get("text", "")).contains("res://captures/shot.png"));

	Dictionary image_block = content[1];
	CHECK(String(image_block.get("type", "")) == "image");
	CHECK(String(image_block.get("data", "")) == fake_b64);
	CHECK(String(image_block.get("mimeType", "")) == "image/png");

	Array many;
	for (int i = 0; i < 12; i++) {
		Dictionary item;
		item["image_data"] = fake_b64;
		many.push_back(item);
	}
	Dictionary big;
	big["images"] = many;
	Array collected;
	JustAMCPImageRegistry::redact_result(big, collected);
	CHECK(collected.size() == JustAMCPImageRegistry::MAX_IMAGES_PER_CALL);
}

TEST_CASE("[JustAMCP] Debugger RPC schemas, readonly metadata, openWorldHint, and breakpoint fallback") {
	CHECK(JustAMCPCategoryRegistry::is_registered_category("debugger_tools"));

	Array schemas = JustAMCPToolExecutor::get_tool_schemas(false, true, false, true);
	CHECK(_has_tool(schemas, "blazium_debug_run"));
	CHECK(_has_tool(schemas, "blazium_debug_stop"));
	CHECK(_has_tool(schemas, "blazium_debug_status"));
	CHECK(_has_tool(schemas, "blazium_debug_breakpoint_set"));
	CHECK(_has_tool(schemas, "blazium_debug_breakpoint_list"));
	CHECK(_has_tool(schemas, "blazium_debug_breakpoint_clear"));
	CHECK(_has_tool(schemas, "blazium_debug_eval"));
	CHECK(_has_tool(schemas, "blazium_editor_state"));
	CHECK(_has_tool(schemas, "blazium_editor_dialog_close"));

	CHECK(JustAMCPReadonlyTools::is_readonly_tool("blazium_debug_status"));
	CHECK(JustAMCPReadonlyTools::is_readonly_tool("blazium_debug_breakpoint_list"));
	CHECK(JustAMCPReadonlyTools::is_readonly_tool("blazium_debug_stack"));
	CHECK(!JustAMCPReadonlyTools::is_readonly_tool("blazium_debug_pause"));
	CHECK(!JustAMCPReadonlyTools::is_readonly_tool("blazium_debug_eval"));

	Dictionary sample;
	sample["name"] = "blazium_debug_status";
	JustAMCPAgentPolicy::attach_annotations(sample);
	Dictionary ann = sample.get("annotations", Dictionary());
	CHECK(ann.has("openWorldHint"));
	CHECK(!bool(ann.get("openWorldHint", true)));

	Dictionary net_sample;
	net_sample["name"] = "blazium_network_http_get";
	JustAMCPAgentPolicy::attach_annotations(net_sample);
	Dictionary net_ann = net_sample.get("annotations", Dictionary());
	CHECK(bool(net_ann.get("openWorldHint", false)));

	JustAMCPToolExecutor executor;
	Dictionary bp_args;
	bp_args["path"] = "res://scripts/player.gd";
	bp_args["line"] = 42;
	Dictionary set_res = executor.execute_tool("blazium_debug_breakpoint_set", bp_args);
	CHECK(bool(set_res.get("ok", false)));

	Dictionary list_res = executor.execute_tool("blazium_debug_breakpoint_list", Dictionary());
	CHECK(bool(list_res.get("ok", false)));
	CHECK(int(list_res.get("count", 0)) >= 1);

	Dictionary clear_args;
	clear_args["all"] = true;
	Dictionary clr_res = executor.execute_tool("blazium_debug_breakpoint_clear", clear_args);
	CHECK(bool(clr_res.get("ok", false)));
}

} // namespace TestJustAMCPDebuggerAndPolicy

#endif
