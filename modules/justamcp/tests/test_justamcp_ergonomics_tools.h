/**************************************************************************/
/*  test_justamcp_ergonomics_tools.cpp                                    */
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

#include "../tools/justamcp_tool_executor.h"

#include "scene/animation/animation_player.h"
#include "scene/gui/control.h"
#include "scene/main/node.h"
#include "tests/test_macros.h"

namespace TestJustAMCPErgonomicsTools {

TEST_CASE("[SceneTree][JustAMCP] node_find, ui_build, script_outline, animation_preset, and shader globals") {
	Node *root = memnew(Node);
	root->set_name("Root");
	AnimationPlayer *ap = memnew(AnimationPlayer);
	ap->set_name("Anim");
	root->add_child(ap);
	ap->set_owner(root);
	JustAMCPToolExecutor::set_test_scene_root(root);

	JustAMCPToolExecutor executor;

	// ui_build builds nested Control tree declaratively.
	Dictionary ui_args;
	ui_args["parent_path"] = ".";
	Dictionary tree;
	tree["type"] = "VBoxContainer";
	tree["name"] = "HUD";
	tree["anchors_preset"] = "full_rect";
	Array children;
	Dictionary lbl;
	lbl["type"] = "Label";
	lbl["name"] = "Title";
	lbl["text"] = "Blazium";
	children.push_back(lbl);
	tree["children"] = children;
	ui_args["tree"] = tree;
	Dictionary built = executor.execute_tool("blazium_ui_build", ui_args);
	CHECK(bool(built.get("ok", false)));
	CHECK(int(built.get("created_nodes", 0)) == 2);

	// node_find locates nodes by class and name.
	Dictionary find_args;
	find_args["class"] = "Label";
	Dictionary found = executor.execute_tool("blazium_node_find", find_args);
	CHECK(bool(found.get("ok", false)));
	CHECK(int(found.get("count", 0)) == 1);

	// animation_preset creates keyframes on AnimationPlayer.
	Dictionary anim_args;
	anim_args["player_path"] = "Anim";
	anim_args["target_path"] = "../HUD";
	anim_args["preset"] = "fade_in";
	anim_args["duration"] = 0.4;
	Dictionary anim_res = executor.execute_tool("blazium_animation_preset", anim_args);
	CHECK(bool(anim_res.get("ok", false)));
	CHECK(int(anim_res.get("track_count", 0)) >= 1);

	// script_outline extracts GDScript structure from inline code.
	Dictionary outline_args;
	outline_args["code"] =
			"class_name Player\n"
			"extends CharacterBody2D\n"
			"signal died(reason: String)\n"
			"const MAX_HP := 100\n"
			"@export var speed: float = 200.0\n"
			"func _physics_process(delta: float) -> void:\n"
			"\tpass\n";
	Dictionary outline = executor.execute_tool("blazium_script_outline", outline_args);
	CHECK(bool(outline.get("ok", false)));
	CHECK(String(outline.get("class_name", "")) == "Player");
	CHECK(String(outline.get("extends", "")) == "CharacterBody2D");
	CHECK(Array(outline.get("signals", Array())).size() == 1);
	CHECK(Array(outline.get("constants", Array())).size() == 1);
	CHECK(Array(outline.get("exports", Array())).size() == 1);
	CHECK(Array(outline.get("functions", Array())).size() == 1);

	// project_shader_global set/get/list/remove cycle.
	Dictionary sg_set;
	sg_set["name"] = "test_wind_strength";
	sg_set["type"] = "float";
	sg_set["value"] = 0.75;
	CHECK(bool(executor.execute_tool("blazium_project_shader_global_set", sg_set).get("ok", false)));
	Dictionary sg_get;
	sg_get["name"] = "test_wind_strength";
	CHECK(bool(executor.execute_tool("blazium_project_shader_global_get", sg_get).get("ok", false)));
	CHECK(bool(executor.execute_tool("blazium_project_shader_global_remove", sg_get).get("ok", false)));

	JustAMCPToolExecutor::set_test_scene_root(nullptr);
	memdelete(root);
}

} // namespace TestJustAMCPErgonomicsTools

#endif
