/**************************************************************************/
/*  justamcp_tilemap_extended.cpp                                         */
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

#ifdef TOOLS_ENABLED

#include "../justamcp_editor_filesystem.h"
#include "../justamcp_editor_scene_access.h"
#include "../justamcp_mcp_tool_macros.h"
#include "justamcp_agent_helpers.h"
#include "justamcp_error_taxonomy.h"
#include "justamcp_scene_file_io.h"
#include "justamcp_tilemap_tools.h"

#include "core/io/dir_access.h"
#include "core/io/resource_loader.h"
#include "core/io/resource_saver.h"
#include "core/math/math_funcs.h"
#include "core/templates/hash_set.h"
#include "scene/resources/packed_scene.h"
#include "scene/resources/texture.h"

#include "modules/tilemap/tile_map.h"
#include "modules/tilemap/tile_map_layer.h"
#include "modules/tilemap/tile_set.h"

static Ref<TileSet> _resolve_tileset(const Dictionary &p_params, String &r_save_path, Dictionary &r_error) {
	const String path = String(p_params.get("tileset_path", p_params.get("path", "")));
	if (!path.is_empty()) {
		Ref<Resource> res = ResourceLoader::load(path, "TileSet");
		Ref<TileSet> ts = res;
		if (ts.is_null()) {
			r_error = justamcp_make_error(JUSTAMCP_ERR_VALIDATION, "Could not load TileSet: " + path);
			return Ref<TileSet>();
		}
		r_save_path = path;
		return ts;
	}
	const String node_path = String(p_params.get("node_path", p_params.get("tilemap_node", "")));
	if (node_path.is_empty()) {
		r_error = justamcp_make_error(JUSTAMCP_ERR_VALIDATION, "Either tileset_path (path) or node_path is required.");
		return Ref<TileSet>();
	}
	Node *root = JustAMCPEditorSceneAccess::get_edited_root();
	if (!root) {
		r_error = justamcp_make_error(JUSTAMCP_ERR_NOT_READY, "No scene is currently open.");
		return Ref<TileSet>();
	}
	Node *node = justamcp_find_node_in_root(root, node_path);
	if (!node) {
		r_error = justamcp_make_error(JUSTAMCP_ERR_VALIDATION, "Node not found: " + node_path);
		return Ref<TileSet>();
	}
	Ref<TileSet> ts;
	if (TileMapLayer *layer = Object::cast_to<TileMapLayer>(node)) {
		ts = layer->get_tile_set();
	} else if (TileMap *tm = Object::cast_to<TileMap>(node)) {
		ts = tm->get_tileset();
	}
	if (ts.is_null()) {
		r_error = justamcp_make_error(JUSTAMCP_ERR_VALIDATION, "Node has no TileSet assigned: " + node_path);
		return Ref<TileSet>();
	}
	r_save_path = ts->get_path();
	return ts;
}

static void _save_tileset_if_external(const Ref<TileSet> &p_ts, const String &p_save_path) {
	if (p_ts.is_valid() && !p_save_path.is_empty() && !p_save_path.contains("::")) {
		if (ResourceSaver::save(p_ts, p_save_path) == OK) {
			JustAMCPEditorFilesystem::refresh_path(p_save_path);
		}
	}
}

Dictionary JustAMCPTileMapTools::tileset_info(const Dictionary &p_params) {
	String save_path;
	Dictionary err;
	Ref<TileSet> ts = _resolve_tileset(p_params, save_path, err);
	if (ts.is_null()) {
		return err;
	}
	Array sources;
	for (int i = 0; i < ts->get_source_count(); i++) {
		const int sid = ts->get_source_id(i);
		Ref<TileSetSource> src = ts->get_source(sid);
		Dictionary s;
		s["id"] = sid;
		s["type"] = src.is_valid() ? src->get_class() : String("null");
		if (Ref<TileSetAtlasSource> atlas = src; atlas.is_valid()) {
			s["texture"] = atlas->get_texture().is_valid() ? atlas->get_texture()->get_path() : String();
			s["tile_count"] = atlas->get_tiles_count();
			s["texture_region_size"] = atlas->get_texture_region_size();
		} else if (Ref<TileSetScenesCollectionSource> sc = src; sc.is_valid()) {
			s["scene_tile_count"] = sc->get_scene_tiles_count();
		}
		sources.push_back(s);
	}
	Array terrain_sets;
	for (int i = 0; i < ts->get_terrain_sets_count(); i++) {
		Dictionary tset;
		tset["index"] = i;
		tset["mode"] = int(ts->get_terrain_set_mode(i));
		Array terrains;
		for (int t = 0; t < ts->get_terrains_count(i); t++) {
			Dictionary td;
			td["index"] = t;
			td["name"] = ts->get_terrain_name(i, t);
			td["color"] = ts->get_terrain_color(i, t).to_html();
			terrains.push_back(td);
		}
		tset["terrains"] = terrains;
		terrain_sets.push_back(tset);
	}
	Dictionary ret;
	ret["ok"] = true;
	ret["path"] = save_path;
	ret["tile_size"] = ts->get_tile_size();
	ret["tile_shape"] = int(ts->get_tile_shape());
	ret["source_count"] = sources.size();
	ret["sources"] = sources;
	ret["physics_layers"] = ts->get_physics_layers_count();
	ret["navigation_layers"] = ts->get_navigation_layers_count();
	ret["custom_data_layers"] = ts->get_custom_data_layers_count();
	ret["terrain_sets"] = terrain_sets;
	ret["pattern_count"] = ts->get_patterns_count();
	return ret;
}

Dictionary JustAMCPTileMapTools::tileset_create(const Dictionary &p_params) {
	const String path = String(p_params.get("path", ""));
	if (path.is_empty() || (!path.ends_with(".tres") && !path.ends_with(".res"))) {
		return justamcp_make_error(JUSTAMCP_ERR_VALIDATION, "path must end with .tres or .res.");
	}
	Ref<TileSet> ts;
	ts.instantiate();
	const int tw = MAX(1, int(p_params.get("tile_width", p_params.get("tile_size_x", 16))));
	const int th = MAX(1, int(p_params.get("tile_height", p_params.get("tile_size_y", 16))));
	ts->set_tile_size(Size2i(tw, th));
	const String shape = String(p_params.get("tile_shape", "square")).to_lower();
	if (shape == "isometric") {
		ts->set_tile_shape(TileSet::TILE_SHAPE_ISOMETRIC);
	} else if (shape == "half_offset_square") {
		ts->set_tile_shape(TileSet::TILE_SHAPE_HALF_OFFSET_SQUARE);
	} else if (shape == "hexagon") {
		ts->set_tile_shape(TileSet::TILE_SHAPE_HEXAGON);
	} else {
		ts->set_tile_shape(TileSet::TILE_SHAPE_SQUARE);
	}
	const int physics_layers = CLAMP(int(p_params.get("physics_layers", 0)), 0, 16);
	for (int i = 0; i < physics_layers; i++) {
		ts->add_physics_layer();
	}
	const String dir = path.get_base_dir();
	Ref<DirAccess> da = DirAccess::create(DirAccess::ACCESS_RESOURCES);
	if (da.is_valid() && !da->dir_exists(dir)) {
		da->make_dir_recursive(dir);
	}
	Error err = ResourceSaver::save(ts, path);
	if (err != OK) {
		return justamcp_make_error(JUSTAMCP_ERR_VALIDATION, vformat("Failed to save TileSet to %s (err %d).", path, int(err)));
	}
	JustAMCPEditorFilesystem::refresh_path(path);
	Dictionary ret;
	ret["ok"] = true;
	ret["path"] = path;
	ret["tile_size"] = ts->get_tile_size();
	return ret;
}

Dictionary JustAMCPTileMapTools::tileset_add_atlas_source(const Dictionary &p_params) {
	String save_path;
	Dictionary err;
	Ref<TileSet> ts = _resolve_tileset(p_params, save_path, err);
	if (ts.is_null()) {
		return err;
	}
	const String tex_path = String(p_params.get("texture_path", ""));
	Ref<Texture2D> tex = ResourceLoader::load(tex_path, "Texture2D");
	if (tex.is_null()) {
		return justamcp_make_error(JUSTAMCP_ERR_VALIDATION, "Could not load Texture2D: " + tex_path);
	}
	Ref<TileSetAtlasSource> atlas;
	atlas.instantiate();
	atlas->set_texture(tex);
	const Vector2i region_size(MAX(1, int(p_params.get("region_width", ts->get_tile_size().x))),
			MAX(1, int(p_params.get("region_height", ts->get_tile_size().y))));
	atlas->set_texture_region_size(region_size);
	if (p_params.has("margins_x") || p_params.has("margins_y")) {
		atlas->set_margins(Vector2i(int(p_params.get("margins_x", 0)), int(p_params.get("margins_y", 0))));
	}
	if (p_params.has("separation_x") || p_params.has("separation_y")) {
		atlas->set_separation(Vector2i(int(p_params.get("separation_x", 0)), int(p_params.get("separation_y", 0))));
	}
	const int requested_id = int(p_params.get("source_id", TileSet::INVALID_SOURCE));
	const int sid = ts->add_source(atlas, requested_id);
	int created_tiles = 0;
	if (bool(p_params.get("auto_create_tiles", true))) {
		const Vector2i grid = atlas->get_atlas_grid_size();
		for (int y = 0; y < grid.y; y++) {
			for (int x = 0; x < grid.x; x++) {
				if (!atlas->has_tile(Vector2i(x, y))) {
					atlas->create_tile(Vector2i(x, y));
					created_tiles++;
				}
			}
		}
	}
	_save_tileset_if_external(ts, save_path);
	Dictionary ret;
	ret["ok"] = true;
	ret["source_id"] = sid;
	ret["created_tiles"] = created_tiles;
	return ret;
}

Dictionary JustAMCPTileMapTools::tileset_add_scene_source(const Dictionary &p_params) {
	String save_path;
	Dictionary err;
	Ref<TileSet> ts = _resolve_tileset(p_params, save_path, err);
	if (ts.is_null()) {
		return err;
	}
	Ref<TileSetScenesCollectionSource> sc;
	sc.instantiate();
	const int requested_id = int(p_params.get("source_id", TileSet::INVALID_SOURCE));
	const int sid = ts->add_source(sc, requested_id);
	Array scenes = p_params.get("scenes", Array());
	Array added_ids;
	for (int i = 0; i < scenes.size(); i++) {
		const String spath = String(scenes[i]);
		Ref<PackedScene> packed = ResourceLoader::load(spath, "PackedScene");
		if (packed.is_valid()) {
			added_ids.push_back(sc->create_scene_tile(packed));
		}
	}
	_save_tileset_if_external(ts, save_path);
	Dictionary ret;
	ret["ok"] = true;
	ret["source_id"] = sid;
	ret["scene_tile_ids"] = added_ids;
	return ret;
}

Dictionary JustAMCPTileMapTools::tileset_remove_source(const Dictionary &p_params) {
	String save_path;
	Dictionary err;
	Ref<TileSet> ts = _resolve_tileset(p_params, save_path, err);
	if (ts.is_null()) {
		return err;
	}
	const int sid = int(p_params.get("source_id", -1));
	if (!ts->has_source(sid)) {
		return justamcp_make_error(JUSTAMCP_ERR_VALIDATION, vformat("TileSet source_id %d not found.", sid));
	}
	ts->remove_source(sid);
	_save_tileset_if_external(ts, save_path);
	Dictionary ret;
	ret["ok"] = true;
	ret["removed_source_id"] = sid;
	return ret;
}

Dictionary JustAMCPTileMapTools::tileset_create_tile(const Dictionary &p_params) {
	String save_path;
	Dictionary err;
	Ref<TileSet> ts = _resolve_tileset(p_params, save_path, err);
	if (ts.is_null()) {
		return err;
	}
	const int sid = int(p_params.get("source_id", 0));
	Ref<TileSetAtlasSource> atlas = ts->get_source(sid);
	if (atlas.is_null()) {
		return justamcp_make_error(JUSTAMCP_ERR_VALIDATION, vformat("Source %d is not a TileSetAtlasSource.", sid));
	}
	const Vector2i coords(int(p_params.get("atlas_x", 0)), int(p_params.get("atlas_y", 0)));
	const Vector2i size(MAX(1, int(p_params.get("size_x", 1))), MAX(1, int(p_params.get("size_y", 1))));
	if (!atlas->has_tile(coords)) {
		atlas->create_tile(coords, size);
	}
	_save_tileset_if_external(ts, save_path);
	Dictionary ret;
	ret["ok"] = true;
	ret["source_id"] = sid;
	ret["atlas_coords"] = coords;
	return ret;
}

Dictionary JustAMCPTileMapTools::tileset_remove_tile(const Dictionary &p_params) {
	String save_path;
	Dictionary err;
	Ref<TileSet> ts = _resolve_tileset(p_params, save_path, err);
	if (ts.is_null()) {
		return err;
	}
	const int sid = int(p_params.get("source_id", 0));
	Ref<TileSetAtlasSource> atlas = ts->get_source(sid);
	if (atlas.is_null()) {
		return justamcp_make_error(JUSTAMCP_ERR_VALIDATION, vformat("Source %d is not a TileSetAtlasSource.", sid));
	}
	const Vector2i coords(int(p_params.get("atlas_x", 0)), int(p_params.get("atlas_y", 0)));
	if (!atlas->has_tile(coords)) {
		return justamcp_make_error(JUSTAMCP_ERR_VALIDATION, "Tile does not exist at requested atlas coords.");
	}
	atlas->remove_tile(coords);
	_save_tileset_if_external(ts, save_path);
	Dictionary ret;
	ret["ok"] = true;
	ret["removed"] = coords;
	return ret;
}

Dictionary JustAMCPTileMapTools::tileset_set_tile_data(const Dictionary &p_params) {
	String save_path;
	Dictionary err;
	Ref<TileSet> ts = _resolve_tileset(p_params, save_path, err);
	if (ts.is_null()) {
		return err;
	}
	const int sid = int(p_params.get("source_id", 0));
	Ref<TileSetAtlasSource> atlas = ts->get_source(sid);
	if (atlas.is_null()) {
		return justamcp_make_error(JUSTAMCP_ERR_VALIDATION, vformat("Source %d is not a TileSetAtlasSource.", sid));
	}
	const Vector2i coords(int(p_params.get("atlas_x", 0)), int(p_params.get("atlas_y", 0)));
	const int alt = int(p_params.get("alternative", 0));
	TileData *td = atlas->get_tile_data(coords, alt);
	if (!td) {
		return justamcp_make_error(JUSTAMCP_ERR_VALIDATION, "TileData not found for specified atlas_coords/alternative.");
	}
	if (p_params.has("z_index")) {
		td->set_z_index(int(p_params["z_index"]));
	}
	if (p_params.has("probability")) {
		td->set_probability(float(p_params["probability"]));
	}
	if (p_params.has("terrain_set")) {
		td->set_terrain_set(int(p_params["terrain_set"]));
	}
	if (p_params.has("terrain")) {
		td->set_terrain(int(p_params["terrain"]));
	}
	if (p_params.has("collision_box") && bool(p_params["collision_box"])) {
		const int phys_layer = int(p_params.get("physics_layer", 0));
		while (ts->get_physics_layers_count() <= phys_layer) {
			ts->add_physics_layer();
		}
		const Vector2 half = Vector2(ts->get_tile_size()) * 0.5f;
		PackedVector2Array poly;
		poly.push_back(Vector2(-half.x, -half.y));
		poly.push_back(Vector2(half.x, -half.y));
		poly.push_back(Vector2(half.x, half.y));
		poly.push_back(Vector2(-half.x, half.y));
		td->set_collision_polygons_count(phys_layer, 1);
		td->set_collision_polygon_points(phys_layer, 0, poly);
	}
	if (p_params.has("custom_data_layer") && p_params.has("custom_data_value")) {
		const String layer_name = String(p_params["custom_data_layer"]);
		td->set_custom_data(layer_name, p_params["custom_data_value"]);
	}
	_save_tileset_if_external(ts, save_path);
	Dictionary ret;
	ret["ok"] = true;
	ret["source_id"] = sid;
	ret["atlas_coords"] = coords;
	return ret;
}

Dictionary JustAMCPTileMapTools::tileset_add_terrain_set(const Dictionary &p_params) {
	String save_path;
	Dictionary err;
	Ref<TileSet> ts = _resolve_tileset(p_params, save_path, err);
	if (ts.is_null()) {
		return err;
	}
	const int idx = ts->get_terrain_sets_count();
	ts->add_terrain_set();
	const String mode = String(p_params.get("mode", "corners_and_sides")).to_lower();
	if (mode == "corners") {
		ts->set_terrain_set_mode(idx, TileSet::TERRAIN_MODE_MATCH_CORNERS);
	} else if (mode == "sides") {
		ts->set_terrain_set_mode(idx, TileSet::TERRAIN_MODE_MATCH_SIDES);
	} else {
		ts->set_terrain_set_mode(idx, TileSet::TERRAIN_MODE_MATCH_CORNERS_AND_SIDES);
	}
	_save_tileset_if_external(ts, save_path);
	Dictionary ret;
	ret["ok"] = true;
	ret["terrain_set"] = idx;
	return ret;
}

Dictionary JustAMCPTileMapTools::tileset_add_terrain(const Dictionary &p_params) {
	String save_path;
	Dictionary err;
	Ref<TileSet> ts = _resolve_tileset(p_params, save_path, err);
	if (ts.is_null()) {
		return err;
	}
	const int tset = int(p_params.get("terrain_set", 0));
	if (tset < 0 || tset >= ts->get_terrain_sets_count()) {
		return justamcp_make_error(JUSTAMCP_ERR_VALIDATION, "Invalid terrain_set index.");
	}
	const int tidx = ts->get_terrains_count(tset);
	ts->add_terrain(tset);
	if (p_params.has("name")) {
		ts->set_terrain_name(tset, tidx, String(p_params["name"]));
	}
	if (p_params.has("color")) {
		ts->set_terrain_color(tset, tidx, Color::from_string(String(p_params["color"]), Color(0.5, 0.7, 0.3)));
	}
	_save_tileset_if_external(ts, save_path);
	Dictionary ret;
	ret["ok"] = true;
	ret["terrain_set"] = tset;
	ret["terrain"] = tidx;
	ret["name"] = ts->get_terrain_name(tset, tidx);
	return ret;
}

Dictionary JustAMCPTileMapTools::tileset_add_pattern(const Dictionary &p_params) {
	String save_path;
	Dictionary err;
	Ref<TileSet> ts = _resolve_tileset(p_params, save_path, err);
	if (ts.is_null()) {
		return err;
	}
	Array cells = p_params.get("cells", Array());
	if (cells.is_empty()) {
		return justamcp_make_error(JUSTAMCP_ERR_VALIDATION, "cells array is required.");
	}
	Ref<TileMapPattern> pattern;
	pattern.instantiate();
	for (int i = 0; i < cells.size(); i++) {
		if (cells[i].get_type() != Variant::DICTIONARY) {
			continue;
		}
		const Dictionary c = cells[i];
		pattern->set_cell(
				Vector2i(int(c.get("x", 0)), int(c.get("y", 0))),
				int(c.get("source_id", 0)),
				Vector2i(int(c.get("atlas_x", 0)), int(c.get("atlas_y", 0))),
				int(c.get("alternative", 0)));
	}
	const int idx = ts->add_pattern(pattern);
	_save_tileset_if_external(ts, save_path);
	Dictionary ret;
	ret["ok"] = true;
	ret["pattern_index"] = idx;
	ret["size"] = pattern->get_size();
	return ret;
}

Dictionary JustAMCPTileMapTools::tileset_list_patterns(const Dictionary &p_params) {
	String save_path;
	Dictionary err;
	Ref<TileSet> ts = _resolve_tileset(p_params, save_path, err);
	if (ts.is_null()) {
		return err;
	}
	Array patterns;
	for (int i = 0; i < ts->get_patterns_count(); i++) {
		Ref<TileMapPattern> pat = ts->get_pattern(i);
		Dictionary p;
		p["index"] = i;
		if (pat.is_valid()) {
			p["size"] = pat->get_size();
			p["cell_count"] = pat->get_used_cells().size();
		}
		patterns.push_back(p);
	}
	Dictionary ret;
	ret["ok"] = true;
	ret["patterns"] = patterns;
	ret["count"] = patterns.size();
	return ret;
}

Dictionary JustAMCPTileMapTools::tilemap_set_cells_terrain(const Dictionary &p_params) {
	ResolvedTiles resolved = _resolve(p_params);
	if (!resolved.ok()) {
		return resolved.error;
	}
	Array raw_cells = p_params.get("cells", Array());
	if (raw_cells.is_empty()) {
		if (resolved.owned_root) {
			memdelete(resolved.owned_root);
		}
		return justamcp_make_error(JUSTAMCP_ERR_VALIDATION, "cells array is required.");
	}
	TypedArray<Vector2i> cells;
	for (int i = 0; i < raw_cells.size(); i++) {
		if (raw_cells[i].get_type() == Variant::DICTIONARY) {
			Dictionary c = raw_cells[i];
			cells.push_back(Vector2i(int(c.get("x", 0)), int(c.get("y", 0))));
		} else if (raw_cells[i].get_type() == Variant::VECTOR2I) {
			cells.push_back(Vector2i(raw_cells[i]));
		}
	}
	const int terrain_set = int(p_params.get("terrain_set", 0));
	const int terrain = int(p_params.get("terrain", 0));
	const bool ignore_empty = bool(p_params.get("ignore_empty_terrains", true));
	const bool path_mode = bool(p_params.get("path_mode", false));

	if (resolved.target.layer) {
		if (path_mode) {
			resolved.target.layer->set_cells_terrain_path(cells, terrain_set, terrain, ignore_empty);
		} else {
			resolved.target.layer->set_cells_terrain_connect(cells, terrain_set, terrain, ignore_empty);
		}
	} else if (resolved.target.map) {
		if (path_mode) {
			resolved.target.map->set_cells_terrain_path(resolved.target.layer_index, cells, terrain_set, terrain, ignore_empty);
		} else {
			resolved.target.map->set_cells_terrain_connect(resolved.target.layer_index, cells, terrain_set, terrain, ignore_empty);
		}
	}
	_commit_if_file(resolved);
	Dictionary ret;
	ret["ok"] = true;
	ret["cells_painted"] = cells.size();
	ret["terrain_set"] = terrain_set;
	ret["terrain"] = terrain;
	return ret;
}

Dictionary JustAMCPTileMapTools::tilemap_set_pattern(const Dictionary &p_params) {
	ResolvedTiles resolved = _resolve(p_params);
	if (!resolved.ok()) {
		return resolved.error;
	}
	Ref<TileSet> ts = justamcp_tile_get_tileset(resolved.target);
	const int pattern_index = int(p_params.get("pattern_index", 0));
	if (ts.is_null() || pattern_index < 0 || pattern_index >= ts->get_patterns_count()) {
		if (resolved.owned_root) {
			memdelete(resolved.owned_root);
		}
		return justamcp_make_error(JUSTAMCP_ERR_VALIDATION, "Invalid pattern_index or missing TileSet.");
	}
	Ref<TileMapPattern> pat = ts->get_pattern(pattern_index);
	const Vector2i pos(int(p_params.get("x", 0)), int(p_params.get("y", 0)));
	if (resolved.target.layer) {
		resolved.target.layer->set_pattern(pos, pat);
	} else if (resolved.target.map) {
		resolved.target.map->set_pattern(resolved.target.layer_index, pos, pat);
	}
	_commit_if_file(resolved);
	Dictionary ret;
	ret["ok"] = true;
	ret["pattern_index"] = pattern_index;
	ret["position"] = pos;
	return ret;
}

Dictionary JustAMCPTileMapTools::tilemap_draw_line(const Dictionary &p_params) {
	const int x0 = int(p_params.get("x1", p_params.get("start_x", 0)));
	const int y0 = int(p_params.get("y1", p_params.get("start_y", 0)));
	const int x1 = int(p_params.get("x2", p_params.get("end_x", 0)));
	const int y1 = int(p_params.get("y2", p_params.get("end_y", 0)));

	Vector<Vector2i> cells;
	int dx = Math::abs(x1 - x0);
	int sx = x0 < x1 ? 1 : -1;
	int dy = -Math::abs(y1 - y0);
	int sy = y0 < y1 ? 1 : -1;
	int err = dx + dy;
	int cx = x0;
	int cy = y0;
	while (true) {
		cells.push_back(Vector2i(cx, cy));
		if (cells.size() >= 10000 || (cx == x1 && cy == y1)) {
			break;
		}
		int e2 = 2 * err;
		if (e2 >= dy) {
			err += dy;
			cx += sx;
		}
		if (e2 <= dx) {
			err += dx;
			cy += sy;
		}
	}
	return _paint_cells(p_params, cells, "TileMap Draw Line");
}

Dictionary JustAMCPTileMapTools::tilemap_draw_rect_outline(const Dictionary &p_params) {
	const int x = int(p_params.get("x", 0));
	const int y = int(p_params.get("y", 0));
	const int w = MAX(1, int(p_params.get("width", 1)));
	const int h = MAX(1, int(p_params.get("height", 1)));
	Vector<Vector2i> cells;
	for (int cx = x; cx < x + w; cx++) {
		cells.push_back(Vector2i(cx, y));
		if (h > 1) {
			cells.push_back(Vector2i(cx, y + h - 1));
		}
	}
	for (int cy = y + 1; cy < y + h - 1; cy++) {
		cells.push_back(Vector2i(x, cy));
		if (w > 1) {
			cells.push_back(Vector2i(x + w - 1, cy));
		}
	}
	return _paint_cells(p_params, cells, "TileMap Draw Rect Outline");
}

Dictionary JustAMCPTileMapTools::tilemap_flood_fill(const Dictionary &p_params) {
	ResolvedTiles resolved = _resolve(p_params);
	if (!resolved.ok()) {
		return resolved.error;
	}
	const Vector2i start(int(p_params.get("x", 0)), int(p_params.get("y", 0)));
	const int max_cells = CLAMP(int(p_params.get("max_cells", 1024)), 1, 10000);
	const int target_source = justamcp_tile_get_source_id(resolved.target, start);
	const Vector2i target_atlas = justamcp_tile_get_atlas(resolved.target, start);

	const int fill_source = int(p_params.get("source_id", 0));
	const Vector2i fill_atlas(int(p_params.get("atlas_x", 0)), int(p_params.get("atlas_y", 0)));
	const int fill_alt = int(p_params.get("alternative", 0));
	if (target_source == fill_source && target_atlas == fill_atlas) {
		if (resolved.owned_root) {
			memdelete(resolved.owned_root);
		}
		Dictionary ret;
		ret["ok"] = true;
		ret["cells_filled"] = 0;
		return ret;
	}

	HashSet<Vector2i> visited;
	Vector<Vector2i> queue;
	queue.push_back(start);
	visited.insert(start);
	int head = 0;
	int filled = 0;
	static const Vector2i dirs[4] = { Vector2i(1, 0), Vector2i(-1, 0), Vector2i(0, 1), Vector2i(0, -1) };
	while (head < queue.size() && filled < max_cells) {
		const Vector2i cur = queue[head++];
		justamcp_tile_set_cell(resolved.target, cur, fill_source, fill_atlas, fill_alt);
		filled++;
		for (int d = 0; d < 4; d++) {
			const Vector2i nb = cur + dirs[d];
			if (visited.has(nb)) {
				continue;
			}
			if (justamcp_tile_get_source_id(resolved.target, nb) == target_source && justamcp_tile_get_atlas(resolved.target, nb) == target_atlas) {
				visited.insert(nb);
				queue.push_back(nb);
			}
		}
	}
	_commit_if_file(resolved);
	Dictionary ret;
	ret["ok"] = true;
	ret["cells_filled"] = filled;
	return ret;
}

Dictionary JustAMCPTileMapTools::tilemap_convert_legacy(const Dictionary &p_params) {
	Node *root = JustAMCPEditorSceneAccess::get_edited_root();
	if (!root) {
		return justamcp_make_error(JUSTAMCP_ERR_NOT_READY, "No scene is currently open.");
	}
	const String node_path = String(p_params.get("node_path", ""));
	Node *node = justamcp_find_node_in_root(root, node_path);
	TileMap *tm = Object::cast_to<TileMap>(node);
	if (!tm) {
		return justamcp_make_error(JUSTAMCP_ERR_VALIDATION, "Node is not a legacy TileMap: " + node_path);
	}
	Node *parent = tm->get_parent() ? tm->get_parent() : root;
	Ref<TileSet> ts = tm->get_tileset();
	const int layer_count = tm->get_layers_count();
	Array created_layers;
	for (int i = 0; i < layer_count; i++) {
		TileMapLayer *layer = memnew(TileMapLayer);
		String lname = tm->get_layer_name(i);
		if (lname.is_empty()) {
			lname = vformat("%s_Layer%d", String(tm->get_name()), i);
		}
		layer->set_name(lname);
		layer->set_tile_set(ts);
		layer->set_enabled(tm->is_layer_enabled(i));
		layer->set_modulate(tm->get_layer_modulate(i));
		layer->set_y_sort_enabled(tm->is_layer_y_sort_enabled(i));
		layer->set_y_sort_origin(tm->get_layer_y_sort_origin(i));
		layer->set_z_index(tm->get_layer_z_index(i));
		layer->set_position(tm->get_position());
		TypedArray<Vector2i> used = tm->get_used_cells(i);
		for (int c = 0; c < used.size(); c++) {
			const Vector2i cell = used[c];
			layer->set_cell(cell, tm->get_cell_source_id(i, cell), tm->get_cell_atlas_coords(i, cell), tm->get_cell_alternative_tile(i, cell));
		}
		parent->add_child(layer);
		layer->set_owner(root);
		created_layers.push_back(String(root->get_path_to(layer)));
	}
	if (bool(p_params.get("remove_legacy", false)) && tm != root) {
		parent->remove_child(tm);
		memdelete(tm);
	}
	Dictionary ret;
	ret["ok"] = true;
	ret["created_layers"] = created_layers;
	ret["layer_count"] = created_layers.size();
	return ret;
}

#endif
