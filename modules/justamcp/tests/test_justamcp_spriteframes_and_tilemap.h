/**************************************************************************/
/*  test_justamcp_spriteframes_and_tilemap.cpp                            */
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

#include "../tools/justamcp_category_registry.h"
#include "../tools/justamcp_tool_executor.h"

#include "scene/2d/animated_sprite_2d.h"
#include "scene/main/node.h"
#include "scene/resources/sprite_frames.h"
#include "tests/test_macros.h"

#include "modules/tilemap/tile_map.h"
#include "modules/tilemap/tile_map_layer.h"
#include "modules/tilemap/tile_set.h"

namespace TestJustAMCPSpriteFramesAndTileMap {

TEST_CASE("[SceneTree][JustAMCP] SpriteFrames and AnimatedSprite tools manage animations on scene node") {
	CHECK(JustAMCPCategoryRegistry::is_registered_category("spriteframes_tools"));

	Node *root = memnew(Node);
	root->set_name("Root");
	JustAMCPToolExecutor::set_test_scene_root(root);

	JustAMCPToolExecutor executor;

	Dictionary create_args;
	create_args["parent_path"] = ".";
	create_args["name"] = "Hero";
	Dictionary created = executor.execute_tool("blazium_animated_sprite_create", create_args);
	CHECK(bool(created.get("ok", false)));

	Dictionary add_anim;
	add_anim["node_path"] = "Hero";
	add_anim["animation"] = "run";
	add_anim["fps"] = 12.0;
	add_anim["loop"] = true;
	Dictionary added = executor.execute_tool("blazium_spriteframes_add_animation", add_anim);
	CHECK(bool(added.get("ok", false)));
	CHECK(double(added.get("fps", 0.0)) == doctest::Approx(12.0));

	Dictionary info_args;
	info_args["node_path"] = "Hero";
	Dictionary info = executor.execute_tool("blazium_animated_sprite_info", info_args);
	CHECK(bool(info.get("ok", false)));
	CHECK(String(info.get("type", "")) == "AnimatedSprite2D");

	Dictionary rename_args;
	rename_args["node_path"] = "Hero";
	rename_args["animation"] = "run";
	rename_args["new_name"] = "sprint";
	Dictionary renamed = executor.execute_tool("blazium_spriteframes_rename_animation", rename_args);
	CHECK(bool(renamed.get("ok", false)));

	JustAMCPToolExecutor::set_test_scene_root(nullptr);
	memdelete(root);
}

TEST_CASE("[SceneTree][JustAMCP] TileSet terrain/pattern and legacy TileMap conversion work on scene nodes") {
	Node *root = memnew(Node);
	root->set_name("World");

	Ref<TileSet> ts;
	ts.instantiate();
	ts->set_tile_size(Size2i(16, 16));

	TileMap *legacy = memnew(TileMap);
	legacy->set_name("LegacyMap");
	legacy->set_tileset(ts);
	root->add_child(legacy);
	legacy->set_owner(root);

	JustAMCPToolExecutor::set_test_scene_root(root);
	JustAMCPToolExecutor executor;

	Dictionary tset_args;
	tset_args["node_path"] = "LegacyMap";
	tset_args["mode"] = "corners_and_sides";
	Dictionary tset_res = executor.execute_tool("blazium_tileset_add_terrain_set", tset_args);
	CHECK(bool(tset_res.get("ok", false)));
	CHECK(int(tset_res.get("terrain_set", -1)) == 0);

	Dictionary terr_args;
	terr_args["node_path"] = "LegacyMap";
	terr_args["terrain_set"] = 0;
	terr_args["name"] = "Grass";
	Dictionary terr_res = executor.execute_tool("blazium_tileset_add_terrain", terr_args);
	CHECK(bool(terr_res.get("ok", false)));
	CHECK(String(terr_res.get("name", "")) == "Grass");

	Dictionary conv_args;
	conv_args["node_path"] = "LegacyMap";
	Dictionary conv_res = executor.execute_tool("blazium_tilemap_convert_legacy", conv_args);
	CHECK(bool(conv_res.get("ok", false)));
	CHECK(int(conv_res.get("layer_count", 0)) >= 1);

	JustAMCPToolExecutor::set_test_scene_root(nullptr);
	memdelete(root);
}

} // namespace TestJustAMCPSpriteFramesAndTileMap

#endif
