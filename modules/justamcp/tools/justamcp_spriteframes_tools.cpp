/**************************************************************************/
/*  justamcp_spriteframes_tools.cpp                                       */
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

#include "justamcp_spriteframes_tools.h"

#include "../justamcp_editor_filesystem.h"
#include "../justamcp_editor_scene_access.h"
#include "justamcp_agent_helpers.h"
#include "justamcp_error_taxonomy.h"
#include "justamcp_scene_file_io.h"

#include "core/io/dir_access.h"
#include "core/io/resource_loader.h"
#include "core/io/resource_saver.h"
#include "scene/2d/animated_sprite_2d.h"
#include "scene/3d/sprite_3d.h"
#include "scene/resources/atlas_texture.h"

void JustAMCPSpriteFramesTools::_bind_methods() {}

static Ref<Texture2D> _load_texture_2d(const String &p_path, Dictionary &r_error) {
	if (p_path.is_empty()) {
		r_error = justamcp_make_error(JUSTAMCP_ERR_VALIDATION, "texture_path is required.");
		return Ref<Texture2D>();
	}
	Ref<Resource> res = ResourceLoader::load(p_path, "Texture2D");
	Ref<Texture2D> tex = res;
	if (tex.is_null()) {
		r_error = justamcp_make_error(JUSTAMCP_ERR_VALIDATION, "Could not load Texture2D: " + p_path);
	}
	return tex;
}

Node *JustAMCPSpriteFramesTools::_resolve_sprite_node(const Dictionary &p_args, Dictionary &r_error) {
	const String node_path = String(p_args.get("node_path", ""));
	if (node_path.is_empty()) {
		r_error = justamcp_make_error(JUSTAMCP_ERR_VALIDATION, "node_path is required.");
		return nullptr;
	}
	Node *root = JustAMCPEditorSceneAccess::get_edited_root();
	if (!root) {
		r_error = justamcp_make_error(JUSTAMCP_ERR_NOT_READY, "No scene is currently open.");
		return nullptr;
	}
	Node *node = justamcp_find_node_in_root(root, node_path);
	if (!node) {
		r_error = justamcp_make_error(JUSTAMCP_ERR_VALIDATION, "Node not found: " + node_path);
		return nullptr;
	}
	if (!Object::cast_to<AnimatedSprite2D>(node) && !Object::cast_to<AnimatedSprite3D>(node)) {
		r_error = justamcp_make_error(JUSTAMCP_ERR_VALIDATION, "Node is not AnimatedSprite2D or AnimatedSprite3D: " + node_path);
		return nullptr;
	}
	return node;
}

JustAMCPSpriteFramesTools::ResolvedFrames JustAMCPSpriteFramesTools::_resolve_frames(const Dictionary &p_args) {
	ResolvedFrames out;
	const String res_path = String(p_args.get("path", p_args.get("resource_path", "")));
	const String node_path = String(p_args.get("node_path", ""));

	if (!node_path.is_empty()) {
		Dictionary node_err;
		Node *node = _resolve_sprite_node(p_args, node_err);
		if (!node) {
			out.error = node_err;
			return out;
		}
		out.node = node;
		if (AnimatedSprite2D *s2d = Object::cast_to<AnimatedSprite2D>(node)) {
			out.frames = s2d->get_sprite_frames();
		} else if (AnimatedSprite3D *s3d = Object::cast_to<AnimatedSprite3D>(node)) {
			out.frames = s3d->get_sprite_frames();
		}
		if (out.frames.is_null()) {
			out.error = justamcp_make_error(JUSTAMCP_ERR_VALIDATION, "AnimatedSprite node has no SpriteFrames assigned.");
			return out;
		}
		out.resource_path = out.frames->get_path();
		return out;
	}

	if (res_path.is_empty()) {
		out.error = justamcp_make_error(JUSTAMCP_ERR_VALIDATION, "Either path (resource_path) or node_path is required.");
		return out;
	}
	Ref<Resource> loaded = ResourceLoader::load(res_path, "SpriteFrames");
	out.frames = loaded;
	if (out.frames.is_null()) {
		out.error = justamcp_make_error(JUSTAMCP_ERR_VALIDATION, "Could not load SpriteFrames resource: " + res_path);
		return out;
	}
	out.resource_path = res_path;
	return out;
}

Error JustAMCPSpriteFramesTools::_save_if_resource(const ResolvedFrames &p_resolved) {
	if (p_resolved.frames.is_null()) {
		return ERR_INVALID_DATA;
	}
	if (!p_resolved.resource_path.is_empty() && !p_resolved.resource_path.contains("::")) {
		Error err = ResourceSaver::save(p_resolved.frames, p_resolved.resource_path);
		if (err == OK) {
			JustAMCPEditorFilesystem::refresh_path(p_resolved.resource_path);
		}
		return err;
	}
	return OK;
}

Dictionary JustAMCPSpriteFramesTools::_serialize_frames(const Ref<SpriteFrames> &p_frames) {
	Dictionary info;
	Array anims;
	PackedStringArray names = p_frames->get_animation_names();
	for (int i = 0; i < names.size(); i++) {
		const StringName anim(names[i]);
		Dictionary a;
		a["name"] = names[i];
		a["fps"] = p_frames->get_animation_speed(anim);
		a["loop"] = p_frames->get_animation_loop_mode(anim) == SpriteFrames::LOOP_LINEAR;
		a["frame_count"] = p_frames->get_frame_count(anim);
		anims.push_back(a);
	}
	info["animations"] = anims;
	info["animation_count"] = anims.size();
	info["resource_path"] = p_frames->get_path();
	return info;
}

Dictionary JustAMCPSpriteFramesTools::execute_tool(const String &p_tool_name, const Dictionary &p_args) {
	if (p_tool_name == "spriteframes_create") {
		const String path = String(p_args.get("path", ""));
		if (path.is_empty() || (!path.ends_with(".tres") && !path.ends_with(".res"))) {
			return justamcp_make_error(JUSTAMCP_ERR_VALIDATION, "path must end with .tres or .res.");
		}
		Ref<SpriteFrames> sf;
		sf.instantiate();
		if (!bool(p_args.get("keep_default", true)) && sf->has_animation(SNAME("default"))) {
			sf->remove_animation(SNAME("default"));
		}
		const String dir = path.get_base_dir();
		Ref<DirAccess> da = DirAccess::create(DirAccess::ACCESS_RESOURCES);
		if (da.is_valid() && !da->dir_exists(dir)) {
			da->make_dir_recursive(dir);
		}
		Error err = ResourceSaver::save(sf, path);
		if (err != OK) {
			return justamcp_make_error(JUSTAMCP_ERR_VALIDATION, vformat("Failed to save SpriteFrames to %s (err %d).", path, int(err)));
		}
		JustAMCPEditorFilesystem::refresh_path(path);
		Dictionary ret = _serialize_frames(sf);
		ret["ok"] = true;
		ret["path"] = path;
		return ret;
	}

	if (p_tool_name == "spriteframes_info" || p_tool_name == "spriteframes_list_animations") {
		ResolvedFrames rf = _resolve_frames(p_args);
		if (!rf.ok()) {
			return rf.error;
		}
		Dictionary ret = _serialize_frames(rf.frames);
		ret["ok"] = true;
		return ret;
	}

	if (p_tool_name == "spriteframes_add_animation") {
		ResolvedFrames rf = _resolve_frames(p_args);
		if (!rf.ok()) {
			return rf.error;
		}
		const String anim = String(p_args.get("animation", p_args.get("name", "")));
		if (anim.is_empty()) {
			return justamcp_make_error(JUSTAMCP_ERR_VALIDATION, "animation name is required.");
		}
		const StringName sn(anim);
		if (!rf.frames->has_animation(sn)) {
			rf.frames->add_animation(sn);
		}
		if (p_args.has("fps")) {
			rf.frames->set_animation_speed(sn, double(p_args["fps"]));
		}
		if (p_args.has("loop")) {
			rf.frames->set_animation_loop_mode(sn, bool(p_args["loop"]) ? SpriteFrames::LOOP_LINEAR : SpriteFrames::LOOP_NONE);
		}
		_save_if_resource(rf);
		Dictionary ret;
		ret["ok"] = true;
		ret["animation"] = anim;
		ret["fps"] = rf.frames->get_animation_speed(sn);
		ret["loop"] = rf.frames->get_animation_loop_mode(sn) == SpriteFrames::LOOP_LINEAR;
		return ret;
	}

	if (p_tool_name == "spriteframes_remove_animation") {
		ResolvedFrames rf = _resolve_frames(p_args);
		if (!rf.ok()) {
			return rf.error;
		}
		const String anim = String(p_args.get("animation", p_args.get("name", "")));
		const StringName sn(anim);
		if (!rf.frames->has_animation(sn)) {
			return justamcp_make_error(JUSTAMCP_ERR_VALIDATION, "Animation not found: " + anim);
		}
		rf.frames->remove_animation(sn);
		_save_if_resource(rf);
		Dictionary ret;
		ret["ok"] = true;
		ret["removed"] = anim;
		return ret;
	}

	if (p_tool_name == "spriteframes_rename_animation") {
		ResolvedFrames rf = _resolve_frames(p_args);
		if (!rf.ok()) {
			return rf.error;
		}
		const String from_name = String(p_args.get("animation", p_args.get("from", "")));
		const String to_name = String(p_args.get("new_name", p_args.get("to", "")));
		if (from_name.is_empty() || to_name.is_empty()) {
			return justamcp_make_error(JUSTAMCP_ERR_VALIDATION, "animation and new_name are required.");
		}
		if (!rf.frames->has_animation(StringName(from_name))) {
			return justamcp_make_error(JUSTAMCP_ERR_VALIDATION, "Animation not found: " + from_name);
		}
		rf.frames->rename_animation(StringName(from_name), StringName(to_name));
		_save_if_resource(rf);
		Dictionary ret;
		ret["ok"] = true;
		ret["from"] = from_name;
		ret["to"] = to_name;
		return ret;
	}

	if (p_tool_name == "spriteframes_clear_animation") {
		ResolvedFrames rf = _resolve_frames(p_args);
		if (!rf.ok()) {
			return rf.error;
		}
		const String anim = String(p_args.get("animation", "default"));
		if (!rf.frames->has_animation(StringName(anim))) {
			return justamcp_make_error(JUSTAMCP_ERR_VALIDATION, "Animation not found: " + anim);
		}
		rf.frames->clear(StringName(anim));
		_save_if_resource(rf);
		Dictionary ret;
		ret["ok"] = true;
		ret["animation"] = anim;
		return ret;
	}

	if (p_tool_name == "spriteframes_set_animation_speed") {
		ResolvedFrames rf = _resolve_frames(p_args);
		if (!rf.ok()) {
			return rf.error;
		}
		const String anim = String(p_args.get("animation", "default"));
		const double fps = double(p_args.get("fps", 5.0));
		if (!rf.frames->has_animation(StringName(anim))) {
			return justamcp_make_error(JUSTAMCP_ERR_VALIDATION, "Animation not found: " + anim);
		}
		rf.frames->set_animation_speed(StringName(anim), MAX(0.0, fps));
		_save_if_resource(rf);
		Dictionary ret;
		ret["ok"] = true;
		ret["animation"] = anim;
		ret["fps"] = rf.frames->get_animation_speed(StringName(anim));
		return ret;
	}

	if (p_tool_name == "spriteframes_set_animation_loop") {
		ResolvedFrames rf = _resolve_frames(p_args);
		if (!rf.ok()) {
			return rf.error;
		}
		const String anim = String(p_args.get("animation", "default"));
		const bool loop = bool(p_args.get("loop", true));
		if (!rf.frames->has_animation(StringName(anim))) {
			return justamcp_make_error(JUSTAMCP_ERR_VALIDATION, "Animation not found: " + anim);
		}
		rf.frames->set_animation_loop_mode(StringName(anim), loop ? SpriteFrames::LOOP_LINEAR : SpriteFrames::LOOP_NONE);
		_save_if_resource(rf);
		Dictionary ret;
		ret["ok"] = true;
		ret["animation"] = anim;
		ret["loop"] = loop;
		return ret;
	}

	if (p_tool_name == "spriteframes_list_frames") {
		ResolvedFrames rf = _resolve_frames(p_args);
		if (!rf.ok()) {
			return rf.error;
		}
		const String anim = String(p_args.get("animation", "default"));
		const StringName sn(anim);
		if (!rf.frames->has_animation(sn)) {
			return justamcp_make_error(JUSTAMCP_ERR_VALIDATION, "Animation not found: " + anim);
		}
		Array frames;
		const int count = rf.frames->get_frame_count(sn);
		for (int i = 0; i < count; i++) {
			Dictionary f;
			f["index"] = i;
			f["duration"] = rf.frames->get_frame_duration(sn, i);
			Ref<Texture2D> tex = rf.frames->get_frame_texture(sn, i);
			if (tex.is_valid()) {
				f["texture_class"] = tex->get_class();
				f["texture_path"] = tex->get_path();
				if (Ref<AtlasTexture> atlas = tex; atlas.is_valid()) {
					Dictionary reg;
					Rect2 r = atlas->get_region();
					reg["x"] = r.position.x;
					reg["y"] = r.position.y;
					reg["width"] = r.size.x;
					reg["height"] = r.size.y;
					f["region"] = reg;
					if (atlas->get_atlas().is_valid()) {
						f["atlas_path"] = atlas->get_atlas()->get_path();
					}
				}
			}
			frames.push_back(f);
		}
		Dictionary ret;
		ret["ok"] = true;
		ret["animation"] = anim;
		ret["frames"] = frames;
		ret["count"] = frames.size();
		return ret;
	}

	if (p_tool_name == "spriteframes_add_frame") {
		ResolvedFrames rf = _resolve_frames(p_args);
		if (!rf.ok()) {
			return rf.error;
		}
		const String anim = String(p_args.get("animation", "default"));
		const StringName sn(anim);
		if (!rf.frames->has_animation(sn)) {
			rf.frames->add_animation(sn);
		}
		Dictionary tex_err;
		Ref<Texture2D> tex = _load_texture_2d(String(p_args.get("texture_path", "")), tex_err);
		if (tex.is_null()) {
			return tex_err;
		}
		if (p_args.has("region") && p_args["region"].get_type() == Variant::DICTIONARY) {
			Dictionary r = p_args["region"];
			Ref<AtlasTexture> atlas;
			atlas.instantiate();
			atlas->set_atlas(tex);
			atlas->set_region(Rect2(float(r.get("x", 0)), float(r.get("y", 0)), float(r.get("width", tex->get_width())), float(r.get("height", tex->get_height()))));
			tex = atlas;
		}
		const float duration = float(p_args.get("duration", 1.0));
		const int at_position = int(p_args.get("index", -1));
		rf.frames->add_frame(sn, tex, duration, at_position);
		_save_if_resource(rf);
		Dictionary ret;
		ret["ok"] = true;
		ret["animation"] = anim;
		ret["frame_count"] = rf.frames->get_frame_count(sn);
		return ret;
	}

	if (p_tool_name == "spriteframes_remove_frame") {
		ResolvedFrames rf = _resolve_frames(p_args);
		if (!rf.ok()) {
			return rf.error;
		}
		const String anim = String(p_args.get("animation", "default"));
		const int idx = int(p_args.get("index", -1));
		const StringName sn(anim);
		if (!rf.frames->has_animation(sn) || idx < 0 || idx >= rf.frames->get_frame_count(sn)) {
			return justamcp_make_error(JUSTAMCP_ERR_VALIDATION, "Invalid animation or frame index.");
		}
		rf.frames->remove_frame(sn, idx);
		_save_if_resource(rf);
		Dictionary ret;
		ret["ok"] = true;
		ret["animation"] = anim;
		ret["frame_count"] = rf.frames->get_frame_count(sn);
		return ret;
	}

	if (p_tool_name == "spriteframes_set_frame") {
		ResolvedFrames rf = _resolve_frames(p_args);
		if (!rf.ok()) {
			return rf.error;
		}
		const String anim = String(p_args.get("animation", "default"));
		const int idx = int(p_args.get("index", -1));
		const StringName sn(anim);
		if (!rf.frames->has_animation(sn) || idx < 0 || idx >= rf.frames->get_frame_count(sn)) {
			return justamcp_make_error(JUSTAMCP_ERR_VALIDATION, "Invalid animation or frame index.");
		}
		Dictionary tex_err;
		Ref<Texture2D> tex = _load_texture_2d(String(p_args.get("texture_path", "")), tex_err);
		if (tex.is_null()) {
			return tex_err;
		}
		const float duration = float(p_args.get("duration", rf.frames->get_frame_duration(sn, idx)));
		rf.frames->set_frame(sn, idx, tex, duration);
		_save_if_resource(rf);
		Dictionary ret;
		ret["ok"] = true;
		ret["animation"] = anim;
		ret["index"] = idx;
		return ret;
	}

	if (p_tool_name == "spriteframes_set_frame_duration") {
		ResolvedFrames rf = _resolve_frames(p_args);
		if (!rf.ok()) {
			return rf.error;
		}
		const String anim = String(p_args.get("animation", "default"));
		const int idx = int(p_args.get("index", -1));
		const float duration = MAX(0.01f, float(p_args.get("duration", 1.0)));
		const StringName sn(anim);
		if (!rf.frames->has_animation(sn) || idx < 0 || idx >= rf.frames->get_frame_count(sn)) {
			return justamcp_make_error(JUSTAMCP_ERR_VALIDATION, "Invalid animation or frame index.");
		}
		Ref<Texture2D> tex = rf.frames->get_frame_texture(sn, idx);
		rf.frames->set_frame(sn, idx, tex, duration);
		_save_if_resource(rf);
		Dictionary ret;
		ret["ok"] = true;
		ret["animation"] = anim;
		ret["index"] = idx;
		ret["duration"] = duration;
		return ret;
	}

	if (p_tool_name == "spriteframes_move_frame") {
		ResolvedFrames rf = _resolve_frames(p_args);
		if (!rf.ok()) {
			return rf.error;
		}
		const String anim = String(p_args.get("animation", "default"));
		const int from_idx = int(p_args.get("from_index", -1));
		const int to_idx = int(p_args.get("to_index", -1));
		const StringName sn(anim);
		const int count = rf.frames->has_animation(sn) ? rf.frames->get_frame_count(sn) : 0;
		if (from_idx < 0 || from_idx >= count || to_idx < 0 || to_idx >= count) {
			return justamcp_make_error(JUSTAMCP_ERR_VALIDATION, "Invalid from_index or to_index.");
		}
		Ref<Texture2D> tex = rf.frames->get_frame_texture(sn, from_idx);
		const float dur = rf.frames->get_frame_duration(sn, from_idx);
		rf.frames->remove_frame(sn, from_idx);
		rf.frames->add_frame(sn, tex, dur, to_idx);
		_save_if_resource(rf);
		Dictionary ret;
		ret["ok"] = true;
		ret["from_index"] = from_idx;
		ret["to_index"] = to_idx;
		return ret;
	}

	if (p_tool_name == "spriteframes_duplicate_frame") {
		ResolvedFrames rf = _resolve_frames(p_args);
		if (!rf.ok()) {
			return rf.error;
		}
		const String anim = String(p_args.get("animation", "default"));
		const int idx = int(p_args.get("index", -1));
		const StringName sn(anim);
		if (!rf.frames->has_animation(sn) || idx < 0 || idx >= rf.frames->get_frame_count(sn)) {
			return justamcp_make_error(JUSTAMCP_ERR_VALIDATION, "Invalid animation or frame index.");
		}
		Ref<Texture2D> tex = rf.frames->get_frame_texture(sn, idx);
		const float dur = rf.frames->get_frame_duration(sn, idx);
		rf.frames->add_frame(sn, tex, dur, idx + 1);
		_save_if_resource(rf);
		Dictionary ret;
		ret["ok"] = true;
		ret["frame_count"] = rf.frames->get_frame_count(sn);
		return ret;
	}

	if (p_tool_name == "spriteframes_slice_spritesheet") {
		ResolvedFrames rf = _resolve_frames(p_args);
		if (!rf.ok()) {
			return rf.error;
		}
		const String anim = String(p_args.get("animation", "default"));
		const StringName sn(anim);
		if (!rf.frames->has_animation(sn)) {
			rf.frames->add_animation(sn);
		}
		Dictionary tex_err;
		Ref<Texture2D> sheet = _load_texture_2d(String(p_args.get("texture_path", "")), tex_err);
		if (sheet.is_null()) {
			return tex_err;
		}
		const int cols = MAX(1, int(p_args.get("columns", 1)));
		const int rows = MAX(1, int(p_args.get("rows", 1)));
		const int total_cells = cols * rows;
		const int start_frame = CLAMP(int(p_args.get("start_frame", 0)), 0, total_cells - 1);
		const int frame_count = CLAMP(int(p_args.get("frame_count", total_cells - start_frame)), 1, total_cells - start_frame);
		const int margin_x = MAX(0, int(p_args.get("margin_x", 0)));
		const int margin_y = MAX(0, int(p_args.get("margin_y", 0)));
		const int sep_x = MAX(0, int(p_args.get("separation_x", 0)));
		const int sep_y = MAX(0, int(p_args.get("separation_y", 0)));
		const float duration = MAX(0.01f, float(p_args.get("duration", 1.0)));

		const float cell_w = float(sheet->get_width() - 2 * margin_x - (cols - 1) * sep_x) / float(cols);
		const float cell_h = float(sheet->get_height() - 2 * margin_y - (rows - 1) * sep_y) / float(rows);
		if (cell_w <= 0.0f || cell_h <= 0.0f) {
			return justamcp_make_error(JUSTAMCP_ERR_VALIDATION, "Computed sprite cell size is non-positive.");
		}
		if (bool(p_args.get("clear_existing", false))) {
			rf.frames->clear(sn);
		}
		for (int i = 0; i < frame_count; i++) {
			const int cell = start_frame + i;
			const int cx = cell % cols;
			const int cy = cell / cols;
			Ref<AtlasTexture> atlas;
			atlas.instantiate();
			atlas->set_atlas(sheet);
			atlas->set_region(Rect2(margin_x + cx * (cell_w + sep_x), margin_y + cy * (cell_h + sep_y), cell_w, cell_h));
			rf.frames->add_frame(sn, atlas, duration);
		}
		if (p_args.has("fps")) {
			rf.frames->set_animation_speed(sn, double(p_args["fps"]));
		}
		if (p_args.has("loop")) {
			rf.frames->set_animation_loop_mode(sn, bool(p_args["loop"]) ? SpriteFrames::LOOP_LINEAR : SpriteFrames::LOOP_NONE);
		}
		_save_if_resource(rf);
		Dictionary ret;
		ret["ok"] = true;
		ret["animation"] = anim;
		ret["added_frames"] = frame_count;
		ret["frame_count"] = rf.frames->get_frame_count(sn);
		return ret;
	}

	if (p_tool_name == "spriteframes_import_folder") {
		ResolvedFrames rf = _resolve_frames(p_args);
		if (!rf.ok()) {
			return rf.error;
		}
		const String anim = String(p_args.get("animation", "default"));
		const String dir_path = String(p_args.get("folder_path", p_args.get("dir_path", "")));
		if (dir_path.is_empty()) {
			return justamcp_make_error(JUSTAMCP_ERR_VALIDATION, "folder_path is required.");
		}
		Ref<DirAccess> da = DirAccess::open(dir_path);
		if (da.is_null()) {
			return justamcp_make_error(JUSTAMCP_ERR_VALIDATION, "Cannot open folder: " + dir_path);
		}
		Vector<String> files;
		da->list_dir_begin();
		String f = da->get_next();
		while (!f.is_empty()) {
			if (!da->current_is_dir()) {
				const String ext = f.get_extension().to_lower();
				if (ext == "png" || ext == "webp" || ext == "jpg" || ext == "jpeg" || ext == "svg") {
					files.push_back(dir_path.path_join(f));
				}
			}
			f = da->get_next();
		}
		da->list_dir_end();
		files.sort();

		const StringName sn(anim);
		if (!rf.frames->has_animation(sn)) {
			rf.frames->add_animation(sn);
		}
		int added = 0;
		const float duration = MAX(0.01f, float(p_args.get("duration", 1.0)));
		for (int i = 0; i < files.size(); i++) {
			Ref<Texture2D> tex = ResourceLoader::load(files[i], "Texture2D");
			if (tex.is_valid()) {
				rf.frames->add_frame(sn, tex, duration);
				added++;
			}
		}
		_save_if_resource(rf);
		Dictionary ret;
		ret["ok"] = true;
		ret["animation"] = anim;
		ret["added_frames"] = added;
		ret["frame_count"] = rf.frames->get_frame_count(sn);
		return ret;
	}

	if (p_tool_name == "spriteframes_copy_animation") {
		ResolvedFrames rf = _resolve_frames(p_args);
		if (!rf.ok()) {
			return rf.error;
		}
		const String src = String(p_args.get("source", p_args.get("animation", "")));
		const String dst = String(p_args.get("target", p_args.get("new_name", "")));
		const bool reverse = bool(p_args.get("reverse", false));
		if (src.is_empty() || dst.is_empty() || !rf.frames->has_animation(StringName(src))) {
			return justamcp_make_error(JUSTAMCP_ERR_VALIDATION, "Valid source and target animation names are required.");
		}
		const StringName sn_src(src);
		const StringName sn_dst(dst);
		if (!rf.frames->has_animation(sn_dst)) {
			rf.frames->add_animation(sn_dst);
		} else {
			rf.frames->clear(sn_dst);
		}
		rf.frames->set_animation_speed(sn_dst, rf.frames->get_animation_speed(sn_src));
		rf.frames->set_animation_loop_mode(sn_dst, rf.frames->get_animation_loop_mode(sn_src));
		const int count = rf.frames->get_frame_count(sn_src);
		for (int i = 0; i < count; i++) {
			const int idx = reverse ? (count - 1 - i) : i;
			rf.frames->add_frame(sn_dst, rf.frames->get_frame_texture(sn_src, idx), rf.frames->get_frame_duration(sn_src, idx));
		}
		_save_if_resource(rf);
		Dictionary ret;
		ret["ok"] = true;
		ret["source"] = src;
		ret["target"] = dst;
		ret["frame_count"] = rf.frames->get_frame_count(sn_dst);
		return ret;
	}

	if (p_tool_name == "spriteframes_reverse_animation") {
		ResolvedFrames rf = _resolve_frames(p_args);
		if (!rf.ok()) {
			return rf.error;
		}
		const String anim = String(p_args.get("animation", "default"));
		const StringName sn(anim);
		if (!rf.frames->has_animation(sn)) {
			return justamcp_make_error(JUSTAMCP_ERR_VALIDATION, "Animation not found: " + anim);
		}
		const int count = rf.frames->get_frame_count(sn);
		Vector<Ref<Texture2D>> textures;
		Vector<float> durations;
		for (int i = count - 1; i >= 0; i--) {
			textures.push_back(rf.frames->get_frame_texture(sn, i));
			durations.push_back(rf.frames->get_frame_duration(sn, i));
		}
		rf.frames->clear(sn);
		for (int i = 0; i < textures.size(); i++) {
			rf.frames->add_frame(sn, textures[i], durations[i]);
		}
		_save_if_resource(rf);
		Dictionary ret;
		ret["ok"] = true;
		ret["animation"] = anim;
		ret["frame_count"] = count;
		return ret;
	}

	if (p_tool_name == "animated_sprite_create") {
		Node *root = JustAMCPEditorSceneAccess::get_edited_root();
		if (!root) {
			return justamcp_make_error(JUSTAMCP_ERR_NOT_READY, "No scene is currently open.");
		}
		const String parent_path = String(p_args.get("parent_path", "."));
		Node *parent = justamcp_find_node_in_root(root, parent_path);
		if (!parent) {
			return justamcp_make_error(JUSTAMCP_ERR_VALIDATION, "Parent node not found: " + parent_path);
		}
		const bool is_3d = bool(p_args.get("is_3d", false));
		const String name = String(p_args.get("name", is_3d ? "AnimatedSprite3D" : "AnimatedSprite2D"));
		Ref<SpriteFrames> sf;
		const String sf_path = String(p_args.get("spriteframes_path", ""));
		if (!sf_path.is_empty()) {
			sf = ResourceLoader::load(sf_path, "SpriteFrames");
		}
		if (sf.is_null()) {
			sf.instantiate();
		}
		Node *created = nullptr;
		if (is_3d) {
			AnimatedSprite3D *s3d = memnew(AnimatedSprite3D);
			s3d->set_name(name);
			s3d->set_sprite_frames(sf);
			created = s3d;
		} else {
			AnimatedSprite2D *s2d = memnew(AnimatedSprite2D);
			s2d->set_name(name);
			s2d->set_sprite_frames(sf);
			created = s2d;
		}
		parent->add_child(created);
		created->set_owner(root);
		Dictionary ret;
		ret["ok"] = true;
		ret["node_path"] = String(root->get_path_to(created));
		ret["type"] = created->get_class();
		return ret;
	}

	if (p_tool_name == "animated_sprite_set_frames") {
		Dictionary node_err;
		Node *node = _resolve_sprite_node(p_args, node_err);
		if (!node) {
			return node_err;
		}
		const String sf_path = String(p_args.get("spriteframes_path", p_args.get("path", "")));
		Ref<SpriteFrames> sf = ResourceLoader::load(sf_path, "SpriteFrames");
		if (sf.is_null()) {
			return justamcp_make_error(JUSTAMCP_ERR_VALIDATION, "Could not load SpriteFrames: " + sf_path);
		}
		if (AnimatedSprite2D *s2d = Object::cast_to<AnimatedSprite2D>(node)) {
			s2d->set_sprite_frames(sf);
		} else if (AnimatedSprite3D *s3d = Object::cast_to<AnimatedSprite3D>(node)) {
			s3d->set_sprite_frames(sf);
		}
		Dictionary ret;
		ret["ok"] = true;
		ret["node_path"] = String(p_args.get("node_path", ""));
		ret["spriteframes_path"] = sf_path;
		return ret;
	}

	if (p_tool_name == "animated_sprite_info") {
		Dictionary node_err;
		Node *node = _resolve_sprite_node(p_args, node_err);
		if (!node) {
			return node_err;
		}
		Dictionary ret;
		ret["ok"] = true;
		ret["node_path"] = String(p_args.get("node_path", ""));
		ret["type"] = node->get_class();
		if (AnimatedSprite2D *s2d = Object::cast_to<AnimatedSprite2D>(node)) {
			ret["animation"] = String(s2d->get_animation());
			ret["frame"] = s2d->get_frame();
			ret["playing"] = s2d->is_playing();
			ret["speed_scale"] = s2d->get_speed_scale();
			ret["centered"] = s2d->is_centered();
			ret["flip_h"] = s2d->is_flipped_h();
			ret["flip_v"] = s2d->is_flipped_v();
			ret["autoplay"] = s2d->get_autoplay();
			if (s2d->get_sprite_frames().is_valid()) {
				ret["sprite_frames"] = _serialize_frames(s2d->get_sprite_frames());
			}
		} else if (AnimatedSprite3D *s3d = Object::cast_to<AnimatedSprite3D>(node)) {
			ret["animation"] = String(s3d->get_animation());
			ret["frame"] = s3d->get_frame();
			ret["playing"] = s3d->is_playing();
			ret["speed_scale"] = s3d->get_speed_scale();
			ret["centered"] = s3d->is_centered();
			ret["flip_h"] = s3d->is_flipped_h();
			ret["flip_v"] = s3d->is_flipped_v();
			ret["autoplay"] = s3d->get_autoplay();
			if (s3d->get_sprite_frames().is_valid()) {
				ret["sprite_frames"] = _serialize_frames(s3d->get_sprite_frames());
			}
		}
		return ret;
	}

	if (p_tool_name == "animated_sprite_set_animation") {
		Dictionary node_err;
		Node *node = _resolve_sprite_node(p_args, node_err);
		if (!node) {
			return node_err;
		}
		const String anim = String(p_args.get("animation", ""));
		if (AnimatedSprite2D *s2d = Object::cast_to<AnimatedSprite2D>(node)) {
			if (!anim.is_empty()) {
				s2d->set_animation(StringName(anim));
			}
			if (p_args.has("frame")) {
				s2d->set_frame(int(p_args["frame"]));
			}
			if (p_args.has("autoplay")) {
				s2d->set_autoplay(String(p_args["autoplay"]));
			}
		} else if (AnimatedSprite3D *s3d = Object::cast_to<AnimatedSprite3D>(node)) {
			if (!anim.is_empty()) {
				s3d->set_animation(StringName(anim));
			}
			if (p_args.has("frame")) {
				s3d->set_frame(int(p_args["frame"]));
			}
			if (p_args.has("autoplay")) {
				s3d->set_autoplay(String(p_args["autoplay"]));
			}
		}
		Dictionary ret;
		ret["ok"] = true;
		ret["animation"] = anim;
		return ret;
	}

	if (p_tool_name == "animated_sprite_play") {
		Dictionary node_err;
		Node *node = _resolve_sprite_node(p_args, node_err);
		if (!node) {
			return node_err;
		}
		const String anim = String(p_args.get("animation", ""));
		const float custom_speed = float(p_args.get("custom_speed", 1.0));
		const bool from_end = bool(p_args.get("from_end", false));
		if (AnimatedSprite2D *s2d = Object::cast_to<AnimatedSprite2D>(node)) {
			s2d->play(StringName(anim), custom_speed, from_end);
		} else if (AnimatedSprite3D *s3d = Object::cast_to<AnimatedSprite3D>(node)) {
			s3d->play(StringName(anim), custom_speed, from_end);
		}
		Dictionary ret;
		ret["ok"] = true;
		ret["playing"] = true;
		return ret;
	}

	if (p_tool_name == "animated_sprite_stop") {
		Dictionary node_err;
		Node *node = _resolve_sprite_node(p_args, node_err);
		if (!node) {
			return node_err;
		}
		const bool pause_only = bool(p_args.get("pause", false));
		if (AnimatedSprite2D *s2d = Object::cast_to<AnimatedSprite2D>(node)) {
			if (pause_only) {
				s2d->pause();
			} else {
				s2d->stop();
			}
		} else if (AnimatedSprite3D *s3d = Object::cast_to<AnimatedSprite3D>(node)) {
			if (pause_only) {
				s3d->pause();
			} else {
				s3d->stop();
			}
		}
		Dictionary ret;
		ret["ok"] = true;
		ret["playing"] = false;
		return ret;
	}

	if (p_tool_name == "animated_sprite_set_options") {
		Dictionary node_err;
		Node *node = _resolve_sprite_node(p_args, node_err);
		if (!node) {
			return node_err;
		}
		if (AnimatedSprite2D *s2d = Object::cast_to<AnimatedSprite2D>(node)) {
			if (p_args.has("speed_scale")) {
				s2d->set_speed_scale(float(p_args["speed_scale"]));
			}
			if (p_args.has("centered")) {
				s2d->set_centered(bool(p_args["centered"]));
			}
			if (p_args.has("flip_h")) {
				s2d->set_flip_h(bool(p_args["flip_h"]));
			}
			if (p_args.has("flip_v")) {
				s2d->set_flip_v(bool(p_args["flip_v"]));
			}
			if (p_args.has("offset_x") || p_args.has("offset_y")) {
				s2d->set_offset(Vector2(float(p_args.get("offset_x", s2d->get_offset().x)), float(p_args.get("offset_y", s2d->get_offset().y))));
			}
		} else if (AnimatedSprite3D *s3d = Object::cast_to<AnimatedSprite3D>(node)) {
			if (p_args.has("speed_scale")) {
				s3d->set_speed_scale(float(p_args["speed_scale"]));
			}
			if (p_args.has("centered")) {
				s3d->set_centered(bool(p_args["centered"]));
			}
			if (p_args.has("flip_h")) {
				s3d->set_flip_h(bool(p_args["flip_h"]));
			}
			if (p_args.has("flip_v")) {
				s3d->set_flip_v(bool(p_args["flip_v"]));
			}
			if (p_args.has("offset_x") || p_args.has("offset_y")) {
				s3d->set_offset(Vector2(float(p_args.get("offset_x", s3d->get_offset().x)), float(p_args.get("offset_y", s3d->get_offset().y))));
			}
		}
		Dictionary ret;
		ret["ok"] = true;
		ret["updated"] = true;
		return ret;
	}

	return Dictionary();
}

#endif
