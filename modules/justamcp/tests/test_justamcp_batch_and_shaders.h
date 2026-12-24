/**************************************************************************/
/*  test_justamcp_batch_and_shaders.cpp                                   */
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

#include "../tools/justamcp_batch_validator.h"
#include "../tools/justamcp_shader_tools.h"
#include "../tools/justamcp_tool_executor.h"

#include "scene/main/node.h"
#include "tests/test_macros.h"

namespace TestJustAMCPBatchAndShaders {

TEST_CASE("[JustAMCP] Batch capability classification and Virtual SceneModel pre-validation") {
	CHECK(JustAMCPBatchValidator::get_tool_capability("blazium_batch_execute") == JUSTAMCP_BATCH_CAP_DISALLOWED);
	CHECK(JustAMCPBatchValidator::get_tool_capability("blazium_runtime_quit") == JUSTAMCP_BATCH_CAP_DISALLOWED);
	CHECK(JustAMCPBatchValidator::get_tool_capability("blazium_debug_status") == JUSTAMCP_BATCH_CAP_READ_ONLY);
	CHECK(JustAMCPBatchValidator::get_tool_capability("blazium_create_script") == JUSTAMCP_BATCH_CAP_NONE);
	CHECK(JustAMCPBatchValidator::get_tool_capability("blazium_add_node") == JUSTAMCP_BATCH_CAP_UNDO);

	Node *root = memnew(Node);
	root->set_name("Root");

	Array valid_steps;
	{
		Dictionary s1;
		s1["tool"] = "add_node";
		Dictionary a1;
		a1["parent_path"] = ".";
		a1["name"] = "Player";
		a1["type"] = "Node2D";
		s1["args"] = a1;
		valid_steps.push_back(s1);

		Dictionary s2;
		s2["tool"] = "set_node_property";
		Dictionary a2;
		a2["node_path"] = "Player";
		a2["property"] = "visible";
		a2["value"] = true;
		s2["args"] = a2;
		valid_steps.push_back(s2);
	}
	Dictionary report_ok = JustAMCPBatchValidator::prevalidate_steps(valid_steps, root, true, true);
	CHECK(bool(report_ok.get("valid", false)));
	CHECK(String(report_ok.get("rollback_scope", "")) == "full");

	// Deleting a node and then targeting it must fail pre-validation.
	Array broken_steps = valid_steps.duplicate(true);
	{
		Dictionary s3;
		s3["tool"] = "delete_node";
		Dictionary a3;
		a3["node_path"] = "Player";
		s3["args"] = a3;
		broken_steps.push_back(s3);

		Dictionary s4;
		s4["tool"] = "set_node_property";
		Dictionary a4;
		a4["node_path"] = "Player";
		s4["args"] = a4;
		broken_steps.push_back(s4);
	}
	Dictionary report_bad = JustAMCPBatchValidator::prevalidate_steps(broken_steps, root, false, false);
	CHECK(!bool(report_bad.get("valid", true)));
	CHECK(Array(report_bad.get("errors", Array())).size() >= 1);

	// Strict rollback_on_failure rejects mixing non-undoable file writes.
	Array mixed_steps = valid_steps.duplicate(true);
	{
		Dictionary s_file;
		s_file["tool"] = "create_script";
		Dictionary a_file;
		a_file["path"] = "res://tmp_batch_test.gd";
		s_file["args"] = a_file;
		mixed_steps.push_back(s_file);
	}
	Dictionary strict_mixed = JustAMCPBatchValidator::prevalidate_steps(mixed_steps, root, true, true);
	CHECK(!bool(strict_mixed.get("valid", true)));
	Dictionary loose_mixed = JustAMCPBatchValidator::prevalidate_steps(mixed_steps, root, false, true);
	CHECK(bool(loose_mixed.get("valid", false)));
	CHECK(String(loose_mixed.get("rollback_scope", "")) == "partial");

	memdelete(root);
}

TEST_CASE("[JustAMCP] Shader compile-before-write validation rejects invalid shader source") {
	String err_text;
	int err_line = -1;
	const String valid_shader = "shader_type canvas_item;\nvoid fragment() {\n\tCOLOR = vec4(1.0);\n}\n";
	CHECK(JustAMCPShaderTools::validate_shader_code(valid_shader, false, err_text, err_line));

	const String missing_type = "void fragment() { COLOR = vec4(1.0); }\n";
	CHECK(!JustAMCPShaderTools::validate_shader_code(missing_type, false, err_text, err_line));
	CHECK(!err_text.is_empty());

	const String unbalanced = "shader_type spatial;\nvoid fragment() {\n\tALBEDO = vec3(1.0);\n";
	CHECK(!JustAMCPShaderTools::validate_shader_code(unbalanced, false, err_text, err_line));
}

} // namespace TestJustAMCPBatchAndShaders

#endif
