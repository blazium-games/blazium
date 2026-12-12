/**************************************************************************/
/*  justamcp_ergonomics_tools.cpp                                         */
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

#include "justamcp_ergonomics_tools.h"

#include "../justamcp_editor_filesystem.h"
#include "../justamcp_editor_scene_access.h"
#include "justamcp_agent_helpers.h"
#include "justamcp_error_taxonomy.h"
#include "justamcp_scene_file_io.h"

#include "core/config/project_settings.h"
#include "core/crypto/crypto_core.h"
#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "core/io/resource_loader.h"
#include "core/io/resource_saver.h"
#include "core/object/script_language.h"
#include "core/templates/hash_map.h"
#include "editor/editor_data.h"
#include "editor/editor_interface.h"
#include "editor/editor_node.h"
#include "scene/2d/physics/collision_shape_2d.h"
#include "scene/2d/physics/static_body_2d.h"
#include "scene/2d/sprite_2d.h"
#include "scene/3d/mesh_instance_3d.h"
#include "scene/3d/physics/collision_shape_3d.h"
#include "scene/3d/physics/static_body_3d.h"
#include "scene/animation/animation_player.h"
#include "scene/gui/control.h"
#include "scene/main/node.h"
#include "scene/resources/2d/rectangle_shape_2d.h"
#include "scene/resources/3d/box_shape_3d.h"
#include "scene/resources/3d/concave_polygon_shape_3d.h"
#include "scene/resources/3d/convex_polygon_shape_3d.h"
#include "scene/resources/animation.h"
#include "scene/resources/animation_library.h"
#include "scene/resources/packed_scene.h"

void JustAMCPErgonomicsTools::_bind_methods() {}

Dictionary JustAMCPErgonomicsTools::execute_tool(const String &p_tool_name, const Dictionary &p_args) {
	if (p_tool_name == "node_find") {
		return node_find(p_args);
	}
	if (p_tool_name == "node_fit_shape") {
		return node_fit_shape(p_args);
	}
	if (p_tool_name == "node_generate_collision") {
		return node_generate_collision(p_args);
	}
	if (p_tool_name == "project_shader_global_list") {
		return project_shader_global_list(p_args);
	}
	if (p_tool_name == "project_shader_global_get") {
		return project_shader_global_get(p_args);
	}
	if (p_tool_name == "project_shader_global_set") {
		return project_shader_global_set(p_args);
	}
	if (p_tool_name == "project_shader_global_remove") {
		return project_shader_global_remove(p_args);
	}
	if (p_tool_name == "project_shader_global_clear") {
		return project_shader_global_clear(p_args);
	}
	if (p_tool_name == "resource_inspect") {
		return resource_inspect(p_args);
	}
	if (p_tool_name == "script_outline") {
		return script_outline(p_args);
	}
	if (p_tool_name == "scene_reload") {
		return scene_reload(p_args);
	}
	if (p_tool_name == "scene_extract") {
		return scene_extract(p_args);
	}
	if (p_tool_name == "ui_build") {
		return ui_build(p_args);
	}
	if (p_tool_name == "animation_preset") {
		return animation_preset(p_args);
	}
	if (p_tool_name == "animation_tween") {
		return animation_tween(p_args);
	}
	if (p_tool_name == "file_send") {
		return file_send(p_args);
	}
	if (p_tool_name == "file_get") {
		return file_get(p_args);
	}
	return Dictionary();
}

static void _node_find_recursive(Node *p_root, Node *p_node, const String &p_class, const String &p_name_pat, const String &p_group, const String &p_script_pat, const String &p_prop_name, bool p_has_prop_val, const Variant &p_prop_val, int p_limit, Array &r_matches) {
	if (!p_node || r_matches.size() >= p_limit) {
		return;
	}
	bool match = true;
	if (!p_class.is_empty() && !p_node->is_class(p_class) && String(p_node->get_class()) != p_class) {
		match = false;
	}
	if (match && !p_name_pat.is_empty() && !String(p_node->get_name()).matchn(p_name_pat) && !String(p_node->get_name()).containsn(p_name_pat)) {
		match = false;
	}
	if (match && !p_group.is_empty() && !p_node->is_in_group(StringName(p_group))) {
		match = false;
	}
	if (match && !p_script_pat.is_empty()) {
		Ref<Script> scr = p_node->get_script();
		if (scr.is_null() || !scr->get_path().containsn(p_script_pat)) {
			match = false;
		}
	}
	if (match && !p_prop_name.is_empty()) {
		bool valid = false;
		Variant v = p_node->get(StringName(p_prop_name), &valid);
		if (!valid || (p_has_prop_val && v != p_prop_val)) {
			match = false;
		}
	}
	if (match) {
		Dictionary row;
		row["name"] = String(p_node->get_name());
		row["type"] = p_node->get_class();
		row["path"] = p_node == p_root ? String(".") : String(p_root->get_path_to(p_node));
		Ref<Script> scr = p_node->get_script();
		if (scr.is_valid()) {
			row["script"] = scr->get_path();
		}
		r_matches.push_back(row);
	}
	for (int i = 0; i < p_node->get_child_count(); i++) {
		_node_find_recursive(p_root, p_node->get_child(i), p_class, p_name_pat, p_group, p_script_pat, p_prop_name, p_has_prop_val, p_prop_val, p_limit, r_matches);
	}
}

Dictionary JustAMCPErgonomicsTools::node_find(const Dictionary &p_args) {
	Node *root = JustAMCPEditorSceneAccess::get_edited_root();
	if (!root) {
		return justamcp_make_error(JUSTAMCP_ERR_NOT_READY, "No scene is currently open.");
	}
	const String start_path = String(p_args.get("root_path", "."));
	Node *start = justamcp_find_node_in_root(root, start_path);
	if (!start) {
		return justamcp_make_error(JUSTAMCP_ERR_VALIDATION, "root_path not found: " + start_path);
	}
	const int limit = CLAMP(int(p_args.get("limit", 100)), 1, 1000);
	Array matches;
	_node_find_recursive(
			root, start,
			String(p_args.get("class", p_args.get("type", ""))),
			String(p_args.get("name", "")),
			String(p_args.get("group", "")),
			String(p_args.get("script", "")),
			String(p_args.get("property", "")),
			p_args.has("property_value"),
			p_args.get("property_value", Variant()),
			limit, matches);
	Dictionary ret;
	ret["ok"] = true;
	ret["matches"] = matches;
	ret["count"] = matches.size();
	return ret;
}

Dictionary JustAMCPErgonomicsTools::node_fit_shape(const Dictionary &p_args) {
	Node *root = JustAMCPEditorSceneAccess::get_edited_root();
	if (!root) {
		return justamcp_make_error(JUSTAMCP_ERR_NOT_READY, "No scene is currently open.");
	}
	const String shape_path = String(p_args.get("shape_path", p_args.get("node_path", "")));
	const String source_path = String(p_args.get("source_path", ""));
	Node *shape_node = justamcp_find_node_in_root(root, shape_path);
	if (!shape_node) {
		return justamcp_make_error(JUSTAMCP_ERR_VALIDATION, "CollisionShape node not found: " + shape_path);
	}
	Node *source = source_path.is_empty() ? shape_node->get_parent() : justamcp_find_node_in_root(root, source_path);
	if (!source) {
		return justamcp_make_error(JUSTAMCP_ERR_VALIDATION, "Source node not found.");
	}
	const float margin = float(p_args.get("margin", 0.0));

	if (CollisionShape2D *cs2d = Object::cast_to<CollisionShape2D>(shape_node)) {
		Sprite2D *sprite = Object::cast_to<Sprite2D>(source);
		if (!sprite) {
			for (int i = 0; i < source->get_child_count(); i++) {
				if ((sprite = Object::cast_to<Sprite2D>(source->get_child(i))) != nullptr) {
					break;
				}
			}
		}
		if (!sprite) {
			return justamcp_make_error(JUSTAMCP_ERR_VALIDATION, "No Sprite2D found on source node to fit CollisionShape2D.");
		}
		Rect2 rect = sprite->get_rect();
		Vector2 sz = rect.size.abs() + Vector2(margin * 2.0f, margin * 2.0f);
		if (sz.x <= 0.0f || sz.y <= 0.0f) {
			sz = Vector2(32, 32);
		}
		Ref<RectangleShape2D> rect_shape;
		rect_shape.instantiate();
		rect_shape->set_size(sz);
		cs2d->set_shape(rect_shape);
		cs2d->set_position(rect.position + rect.size * 0.5f);
		Dictionary ret;
		ret["ok"] = true;
		ret["shape"] = "RectangleShape2D";
		ret["size"] = sz;
		return ret;
	}

	if (CollisionShape3D *cs3d = Object::cast_to<CollisionShape3D>(shape_node)) {
		MeshInstance3D *mi = Object::cast_to<MeshInstance3D>(source);
		if (!mi) {
			for (int i = 0; i < source->get_child_count(); i++) {
				if ((mi = Object::cast_to<MeshInstance3D>(source->get_child(i))) != nullptr) {
					break;
				}
			}
		}
		if (!mi || mi->get_mesh().is_null()) {
			return justamcp_make_error(JUSTAMCP_ERR_VALIDATION, "No MeshInstance3D with mesh found on source node.");
		}
		AABB aabb = mi->get_mesh()->get_aabb();
		Vector3 sz = aabb.size + Vector3(margin * 2.0f, margin * 2.0f, margin * 2.0f);
		Ref<BoxShape3D> box;
		box.instantiate();
		box->set_size(sz);
		cs3d->set_shape(box);
		cs3d->set_position(aabb.get_center());
		Dictionary ret;
		ret["ok"] = true;
		ret["shape"] = "BoxShape3D";
		ret["size"] = sz;
		return ret;
	}

	return justamcp_make_error(JUSTAMCP_ERR_VALIDATION, "Target node is not CollisionShape2D or CollisionShape3D.");
}

Dictionary JustAMCPErgonomicsTools::node_generate_collision(const Dictionary &p_args) {
	Node *root = JustAMCPEditorSceneAccess::get_edited_root();
	if (!root) {
		return justamcp_make_error(JUSTAMCP_ERR_NOT_READY, "No scene is currently open.");
	}
	const String node_path = String(p_args.get("node_path", ""));
	Node *node = justamcp_find_node_in_root(root, node_path);
	if (!node) {
		return justamcp_make_error(JUSTAMCP_ERR_VALIDATION, "Node not found: " + node_path);
	}
	const String mode = String(p_args.get("mode", "box")).to_lower();

	if (MeshInstance3D *mi = Object::cast_to<MeshInstance3D>(node)) {
		if (mi->get_mesh().is_null()) {
			return justamcp_make_error(JUSTAMCP_ERR_VALIDATION, "MeshInstance3D has no mesh.");
		}
		StaticBody3D *body = memnew(StaticBody3D);
		body->set_name(String(mi->get_name()) + "_StaticBody3D");
		mi->add_child(body);
		body->set_owner(root);

		CollisionShape3D *cs = memnew(CollisionShape3D);
		cs->set_name("CollisionShape3D");
		Ref<Shape3D> shape;
		if (mode == "trimesh") {
			shape = mi->get_mesh()->create_trimesh_shape();
		} else if (mode == "convex") {
			shape = mi->get_mesh()->create_convex_shape();
		} else {
			Ref<BoxShape3D> box;
			box.instantiate();
			AABB aabb = mi->get_mesh()->get_aabb();
			box->set_size(aabb.size);
			cs->set_position(aabb.get_center());
			shape = box;
		}
		cs->set_shape(shape);
		body->add_child(cs);
		cs->set_owner(root);

		Dictionary ret;
		ret["ok"] = true;
		ret["body_path"] = String(root->get_path_to(body));
		ret["shape_path"] = String(root->get_path_to(cs));
		ret["mode"] = mode;
		return ret;
	}

	if (Sprite2D *sp = Object::cast_to<Sprite2D>(node)) {
		StaticBody2D *body = memnew(StaticBody2D);
		body->set_name(String(sp->get_name()) + "_StaticBody2D");
		sp->add_child(body);
		body->set_owner(root);

		CollisionShape2D *cs = memnew(CollisionShape2D);
		cs->set_name("CollisionShape2D");
		Ref<RectangleShape2D> rect_shape;
		rect_shape.instantiate();
		Rect2 r = sp->get_rect();
		Vector2 sz = r.size.abs();
		if (sz.x <= 0.0f || sz.y <= 0.0f) {
			sz = Vector2(32, 32);
		}
		rect_shape->set_size(sz);
		cs->set_shape(rect_shape);
		cs->set_position(r.position + r.size * 0.5f);
		body->add_child(cs);
		cs->set_owner(root);

		Dictionary ret;
		ret["ok"] = true;
		ret["body_path"] = String(root->get_path_to(body));
		ret["shape_path"] = String(root->get_path_to(cs));
		ret["mode"] = "rectangle";
		return ret;
	}

	return justamcp_make_error(JUSTAMCP_ERR_VALIDATION, "node_generate_collision requires a MeshInstance3D or Sprite2D.");
}

Dictionary JustAMCPErgonomicsTools::project_shader_global_list(const Dictionary &p_args) {
	(void)p_args;
	Array globals;
	if (ProjectSettings::get_singleton()) {
		List<PropertyInfo> props;
		ProjectSettings::get_singleton()->get_property_list(&props);
		for (const PropertyInfo &pi : props) {
			if (pi.name.begins_with("shader_globals/")) {
				const String name = pi.name.substr(15);
				Dictionary entry;
				entry["name"] = name;
				Variant val = ProjectSettings::get_singleton()->get_setting(pi.name);
				if (val.get_type() == Variant::DICTIONARY) {
					Dictionary d = val;
					entry["type"] = d.get("type", "");
					entry["value"] = d.get("value", Variant());
				} else {
					entry["value"] = val;
				}
				globals.push_back(entry);
			}
		}
	}
	Dictionary ret;
	ret["ok"] = true;
	ret["globals"] = globals;
	ret["count"] = globals.size();
	return ret;
}

Dictionary JustAMCPErgonomicsTools::project_shader_global_get(const Dictionary &p_args) {
	const String name = String(p_args.get("name", ""));
	if (name.is_empty()) {
		return justamcp_make_error(JUSTAMCP_ERR_VALIDATION, "name is required.");
	}
	const String key = "shader_globals/" + name;
	if (!ProjectSettings::get_singleton() || !ProjectSettings::get_singleton()->has_setting(key)) {
		return justamcp_make_error(JUSTAMCP_ERR_VALIDATION, "Shader global not found: " + name);
	}
	Dictionary ret;
	ret["ok"] = true;
	ret["name"] = name;
	ret["definition"] = ProjectSettings::get_singleton()->get_setting(key);
	return ret;
}

Dictionary JustAMCPErgonomicsTools::project_shader_global_set(const Dictionary &p_args) {
	const String name = String(p_args.get("name", ""));
	const String type = String(p_args.get("type", "float"));
	if (name.is_empty()) {
		return justamcp_make_error(JUSTAMCP_ERR_VALIDATION, "name is required.");
	}
	if (!ProjectSettings::get_singleton()) {
		return justamcp_make_error(JUSTAMCP_ERR_NOT_READY, "ProjectSettings is unavailable.");
	}
	Dictionary def;
	def["type"] = type;
	def["value"] = p_args.get("value", 0.0);
	ProjectSettings::get_singleton()->set_setting("shader_globals/" + name, def);
	if (bool(p_args.get("save", false))) {
		ProjectSettings::get_singleton()->save();
	}
	Dictionary ret;
	ret["ok"] = true;
	ret["name"] = name;
	ret["definition"] = def;
	return ret;
}

Dictionary JustAMCPErgonomicsTools::project_shader_global_remove(const Dictionary &p_args) {
	const String name = String(p_args.get("name", ""));
	if (name.is_empty()) {
		return justamcp_make_error(JUSTAMCP_ERR_VALIDATION, "name is required.");
	}
	if (!ProjectSettings::get_singleton()) {
		return justamcp_make_error(JUSTAMCP_ERR_NOT_READY, "ProjectSettings is unavailable.");
	}
	const String key = "shader_globals/" + name;
	if (!ProjectSettings::get_singleton()->has_setting(key)) {
		return justamcp_make_error(JUSTAMCP_ERR_VALIDATION, "Shader global not found: " + name);
	}
	ProjectSettings::get_singleton()->clear(key);
	if (bool(p_args.get("save", false))) {
		ProjectSettings::get_singleton()->save();
	}
	Dictionary ret;
	ret["ok"] = true;
	ret["removed"] = name;
	return ret;
}

Dictionary JustAMCPErgonomicsTools::project_shader_global_clear(const Dictionary &p_args) {
	if (!ProjectSettings::get_singleton()) {
		return justamcp_make_error(JUSTAMCP_ERR_NOT_READY, "ProjectSettings is unavailable.");
	}
	List<PropertyInfo> props;
	ProjectSettings::get_singleton()->get_property_list(&props);
	Vector<String> to_clear;
	for (const PropertyInfo &pi : props) {
		if (pi.name.begins_with("shader_globals/")) {
			to_clear.push_back(pi.name);
		}
	}
	for (int i = 0; i < to_clear.size(); i++) {
		ProjectSettings::get_singleton()->clear(to_clear[i]);
	}
	if (bool(p_args.get("save", false))) {
		ProjectSettings::get_singleton()->save();
	}
	Dictionary ret;
	ret["ok"] = true;
	ret["cleared_count"] = to_clear.size();
	return ret;
}

static Variant _inspect_variant_dedup(const Variant &p_val, int p_depth, int p_max_depth, HashMap<ObjectID, String> &r_seen, Dictionary &r_objects) {
	if (p_depth > p_max_depth) {
		return "<max_depth>";
	}
	if (p_val.get_type() == Variant::OBJECT) {
		Object *obj = p_val.get_validated_object();
		if (!obj) {
			return Variant();
		}
		const ObjectID oid = obj->get_instance_id();
		if (r_seen.has(oid)) {
			Dictionary ref;
			ref["@ref"] = r_seen[oid];
			return ref;
		}
		const String ref_id = "obj_" + uitos(uint64_t(oid));
		r_seen[oid] = ref_id;

		Dictionary node;
		node["id"] = ref_id;
		node["class"] = obj->get_class();
		if (Resource *res = Object::cast_to<Resource>(obj)) {
			if (!res->get_path().is_empty()) {
				node["path"] = res->get_path();
			}
			if (!res->get_name().is_empty()) {
				node["name"] = res->get_name();
			}
		}
		Dictionary props_dict;
		List<PropertyInfo> plist;
		obj->get_property_list(&plist);
		for (const PropertyInfo &pi : plist) {
			if (!(pi.usage & PROPERTY_USAGE_STORAGE) || pi.name.begins_with("metadata/")) {
				continue;
			}
			props_dict[pi.name] = _inspect_variant_dedup(obj->get(pi.name), p_depth + 1, p_max_depth, r_seen, r_objects);
		}
		node["properties"] = props_dict;
		r_objects[ref_id] = node;
		Dictionary ref;
		ref["@ref"] = ref_id;
		return ref;
	}
	if (p_val.get_type() == Variant::ARRAY) {
		Array src = p_val;
		Array dst;
		const int cap = MIN(src.size(), 64);
		for (int i = 0; i < cap; i++) {
			dst.push_back(_inspect_variant_dedup(src[i], p_depth + 1, p_max_depth, r_seen, r_objects));
		}
		return dst;
	}
	if (p_val.get_type() == Variant::DICTIONARY) {
		Dictionary src = p_val;
		Dictionary dst;
		Array keys = src.keys();
		const int cap = MIN(keys.size(), 64);
		for (int i = 0; i < cap; i++) {
			dst[keys[i]] = _inspect_variant_dedup(src[keys[i]], p_depth + 1, p_max_depth, r_seen, r_objects);
		}
		return dst;
	}
	return p_val;
}

Dictionary JustAMCPErgonomicsTools::resource_inspect(const Dictionary &p_args) {
	const String path = String(p_args.get("path", ""));
	if (path.is_empty()) {
		return justamcp_make_error(JUSTAMCP_ERR_VALIDATION, "path is required.");
	}
	Ref<Resource> res = ResourceLoader::load(path);
	if (res.is_null()) {
		return justamcp_make_error(JUSTAMCP_ERR_VALIDATION, "Could not load resource: " + path);
	}
	const int max_depth = CLAMP(int(p_args.get("max_depth", 4)), 1, 8);
	HashMap<ObjectID, String> seen;
	Dictionary objects;
	Variant root_ref = _inspect_variant_dedup(res, 0, max_depth, seen, objects);
	Dictionary ret;
	ret["ok"] = true;
	ret["path"] = path;
	ret["root"] = root_ref;
	ret["objects"] = objects;
	ret["object_count"] = objects.size();
	return ret;
}

Dictionary JustAMCPErgonomicsTools::script_outline(const Dictionary &p_args) {
	const String path = String(p_args.get("path", ""));
	String source = String(p_args.get("code", ""));
	if (source.is_empty()) {
		if (path.is_empty() || !FileAccess::exists(path)) {
			return justamcp_make_error(JUSTAMCP_ERR_VALIDATION, "Valid script path or code is required.");
		}
		Ref<FileAccess> f = FileAccess::open(path, FileAccess::READ);
		if (f.is_null()) {
			return justamcp_make_error(JUSTAMCP_ERR_VALIDATION, "Cannot open script: " + path);
		}
		source = f->get_as_text();
	}

	String class_name;
	String extends_name;
	Array signals_arr;
	Array enums_arr;
	Array consts_arr;
	Array exports_arr;
	Array functions_arr;
	Array inner_classes;

	Vector<String> lines = source.split("\n");
	bool next_is_export = false;
	for (int i = 0; i < lines.size(); i++) {
		const String raw = lines[i];
		const String trimmed = raw.strip_edges();
		const int line_no = i + 1;
		if (trimmed.is_empty() || trimmed.begins_with("#")) {
			continue;
		}
		if (trimmed.begins_with("class_name ")) {
			class_name = trimmed.substr(11).get_slice(" ", 0).strip_edges();
		} else if (trimmed.begins_with("extends ")) {
			extends_name = trimmed.substr(8).strip_edges();
		} else if (trimmed.begins_with("@export")) {
			if (trimmed.contains(" var ")) {
				Dictionary e;
				e["line"] = line_no;
				e["declaration"] = trimmed;
				exports_arr.push_back(e);
			} else {
				next_is_export = true;
			}
		} else if (next_is_export && trimmed.begins_with("var ")) {
			Dictionary e;
			e["line"] = line_no;
			e["declaration"] = trimmed;
			exports_arr.push_back(e);
			next_is_export = false;
		} else {
			next_is_export = false;
			if (trimmed.begins_with("signal ")) {
				Dictionary s;
				s["line"] = line_no;
				s["signature"] = trimmed.substr(7).strip_edges();
				signals_arr.push_back(s);
			} else if (trimmed.begins_with("enum ")) {
				Dictionary en;
				en["line"] = line_no;
				en["declaration"] = trimmed;
				enums_arr.push_back(en);
			} else if (trimmed.begins_with("const ")) {
				Dictionary c;
				c["line"] = line_no;
				c["declaration"] = trimmed;
				consts_arr.push_back(c);
			} else if (trimmed.begins_with("class ")) {
				Dictionary cl;
				cl["line"] = line_no;
				cl["declaration"] = trimmed;
				inner_classes.push_back(cl);
			} else if (trimmed.begins_with("func ") || trimmed.begins_with("static func ")) {
				Dictionary fn;
				fn["line"] = line_no;
				fn["static"] = trimmed.begins_with("static ");
				fn["signature"] = trimmed;
				functions_arr.push_back(fn);
			}
		}
	}

	Dictionary ret;
	ret["ok"] = true;
	if (!path.is_empty()) {
		ret["path"] = path;
	}
	ret["class_name"] = class_name;
	ret["extends"] = extends_name;
	ret["signals"] = signals_arr;
	ret["enums"] = enums_arr;
	ret["constants"] = consts_arr;
	ret["exports"] = exports_arr;
	ret["functions"] = functions_arr;
	ret["inner_classes"] = inner_classes;
	ret["line_count"] = lines.size();
	return ret;
}

Dictionary JustAMCPErgonomicsTools::scene_reload(const Dictionary &p_args) {
	const String script_path = String(p_args.get("script", ""));
	const bool force = bool(p_args.get("force", false));
	const String scene_arg = String(p_args.get("path", p_args.get("scenePath", "")));

	if (!scene_arg.is_empty()) {
		if (!scene_arg.begins_with("res://")) {
			return justamcp_make_error(JUSTAMCP_ERR_VALIDATION, "Scene path must be a res:// path: " + scene_arg);
		}
		if (!ResourceLoader::exists(scene_arg)) {
			return justamcp_make_error(JUSTAMCP_ERR_VALIDATION, "Scene not found: " + scene_arg);
		}
		if (!EditorNode::get_singleton() || !EditorInterface::get_singleton()) {
			return justamcp_make_error(JUSTAMCP_ERR_NOT_READY, "EditorNode is unavailable.");
		}
		EditorInterface::get_singleton()->reload_scene_from_path(scene_arg);
		Dictionary ret;
		ret["ok"] = true;
		ret["reloaded"] = true;
		ret["skipped_unsaved"] = false;
		ret["scene_path"] = scene_arg;
		return ret;
	}

	if (!script_path.is_empty()) {
		if (!ResourceLoader::exists(script_path)) {
			return justamcp_make_error(JUSTAMCP_ERR_VALIDATION, "Script not found: " + script_path);
		}
		Ref<Script> scr = ResourceLoader::load(script_path);
		if (scr.is_null()) {
			return justamcp_make_error(JUSTAMCP_ERR_VALIDATION, "Resource is not a Script: " + script_path);
		}
		Error err = scr->reload(true);
		Dictionary ret;
		ret["ok"] = (err == OK);
		ret["script"] = script_path;
		ret["reloaded"] = (err == OK);
		return ret;
	}

	if (!EditorNode::get_singleton() || !EditorInterface::get_singleton()) {
		return justamcp_make_error(JUSTAMCP_ERR_NOT_READY, "EditorNode is unavailable.");
	}
	EditorData &data = EditorNode::get_editor_data();
	const int cur_idx = data.get_edited_scene();
	if (cur_idx < 0) {
		return justamcp_make_error(JUSTAMCP_ERR_NOT_READY, "No edited scene is currently open.");
	}
	if (!force && data.is_scene_changed(cur_idx)) {
		Dictionary ret;
		ret["ok"] = true;
		ret["reloaded"] = false;
		ret["skipped_unsaved"] = true;
		ret["scene_path"] = data.get_scene_path(cur_idx);
		ret["message"] = "Skipped reloading scene with unsaved changes. Pass force=true to discard unsaved edits.";
		return ret;
	}
	const String path = data.get_scene_path(cur_idx);
	EditorInterface::get_singleton()->reload_scene_from_path(path);
	Dictionary ret;
	ret["ok"] = true;
	ret["reloaded"] = true;
	ret["skipped_unsaved"] = false;
	ret["scene_path"] = path;
	return ret;
}

static void _set_owner_recursive(Node *p_node, Node *p_owner) {
	if (!p_node) {
		return;
	}
	if (p_node != p_owner) {
		p_node->set_owner(p_owner);
	}
	for (int i = 0; i < p_node->get_child_count(); i++) {
		_set_owner_recursive(p_node->get_child(i), p_owner);
	}
}

Dictionary JustAMCPErgonomicsTools::scene_extract(const Dictionary &p_args) {
	Node *root = JustAMCPEditorSceneAccess::get_edited_root();
	if (!root) {
		return justamcp_make_error(JUSTAMCP_ERR_NOT_READY, "No scene is currently open.");
	}
	const String node_path = String(p_args.get("node_path", ""));
	const String target_path = String(p_args.get("target_path", p_args.get("path", "")));
	if (node_path.is_empty() || target_path.is_empty() || (!target_path.ends_with(".tscn") && !target_path.ends_with(".scn"))) {
		return justamcp_make_error(JUSTAMCP_ERR_VALIDATION, "node_path and target_path (.tscn/.scn) are required.");
	}
	Node *node = justamcp_find_node_in_root(root, node_path);
	if (!node) {
		return justamcp_make_error(JUSTAMCP_ERR_VALIDATION, "Node not found: " + node_path);
	}
	Node *dup = node->duplicate();
	if (!dup) {
		return justamcp_make_error(JUSTAMCP_ERR_VALIDATION, "Failed to duplicate subtree.");
	}
	_set_owner_recursive(dup, dup);

	Ref<PackedScene> packed;
	packed.instantiate();
	Error pack_err = packed->pack(dup);
	memdelete(dup);
	if (pack_err != OK) {
		return justamcp_make_error(JUSTAMCP_ERR_VALIDATION, vformat("Failed to pack extracted scene (err %d).", int(pack_err)));
	}
	const String dir = target_path.get_base_dir();
	Ref<DirAccess> da = DirAccess::create(DirAccess::ACCESS_RESOURCES);
	if (da.is_valid() && !da->dir_exists(dir)) {
		da->make_dir_recursive(dir);
	}
	Error save_err = ResourceSaver::save(packed, target_path);
	if (save_err != OK) {
		return justamcp_make_error(JUSTAMCP_ERR_VALIDATION, vformat("Failed to save extracted scene to %s (err %d).", target_path, int(save_err)));
	}
	JustAMCPEditorFilesystem::refresh_path(target_path);

	Dictionary ret;
	ret["ok"] = true;
	ret["extracted_from"] = node_path;
	ret["target_path"] = target_path;
	return ret;
}

static Node *_build_ui_tree(const Dictionary &p_spec, Node *p_parent, Node *p_owner, int &r_created, String &r_error) {
	const String cls = String(p_spec.get("type", p_spec.get("class", "Control")));
	if (!ClassDB::class_exists(cls) || !ClassDB::is_parent_class(cls, "Control")) {
		r_error = "Invalid Control class: " + cls;
		return nullptr;
	}
	Object *obj = ClassDB::instantiate(cls);
	Control *ctrl = Object::cast_to<Control>(obj);
	if (!ctrl) {
		r_error = "Failed to instantiate Control: " + cls;
		return nullptr;
	}
	if (p_spec.has("name")) {
		ctrl->set_name(String(p_spec["name"]));
	}
	if (p_spec.has("text")) {
		ctrl->set("text", p_spec["text"]);
	}
	if (p_spec.has("anchors_preset")) {
		const String preset = String(p_spec["anchors_preset"]).to_lower();
		if (preset == "full_rect") {
			ctrl->set_anchors_preset(Control::PRESET_FULL_RECT);
		} else if (preset == "center") {
			ctrl->set_anchors_preset(Control::PRESET_CENTER);
		} else if (preset == "top_wide") {
			ctrl->set_anchors_preset(Control::PRESET_TOP_WIDE);
		} else if (preset == "bottom_wide") {
			ctrl->set_anchors_preset(Control::PRESET_BOTTOM_WIDE);
		}
	}
	if (p_spec.has("properties") && p_spec["properties"].get_type() == Variant::DICTIONARY) {
		Dictionary props = p_spec["properties"];
		Array keys = props.keys();
		for (int i = 0; i < keys.size(); i++) {
			ctrl->set(StringName(keys[i]), props[keys[i]]);
		}
	}
	p_parent->add_child(ctrl);
	ctrl->set_owner(p_owner);
	r_created++;

	Array children = p_spec.get("children", Array());
	for (int i = 0; i < children.size(); i++) {
		if (children[i].get_type() == Variant::DICTIONARY) {
			if (!_build_ui_tree(children[i], ctrl, p_owner, r_created, r_error)) {
				return nullptr;
			}
		}
	}
	return ctrl;
}

Dictionary JustAMCPErgonomicsTools::ui_build(const Dictionary &p_args) {
	Node *root = JustAMCPEditorSceneAccess::get_edited_root();
	if (!root) {
		return justamcp_make_error(JUSTAMCP_ERR_NOT_READY, "No scene is currently open.");
	}
	const String parent_path = String(p_args.get("parent_path", "."));
	Node *parent = justamcp_find_node_in_root(root, parent_path);
	if (!parent) {
		return justamcp_make_error(JUSTAMCP_ERR_VALIDATION, "Parent node not found: " + parent_path);
	}
	if (!p_args.has("tree") || p_args["tree"].get_type() != Variant::DICTIONARY) {
		return justamcp_make_error(JUSTAMCP_ERR_VALIDATION, "tree Dictionary specification is required.");
	}
	int created = 0;
	String err;
	Node *top = _build_ui_tree(p_args["tree"], parent, root, created, err);
	if (!top) {
		return justamcp_make_error(JUSTAMCP_ERR_VALIDATION, err);
	}
	Dictionary ret;
	ret["ok"] = true;
	ret["root_path"] = String(root->get_path_to(top));
	ret["created_nodes"] = created;
	return ret;
}

static Ref<Animation> _get_or_create_anim(AnimationPlayer *p_player, const String &p_anim_name) {
	Ref<AnimationLibrary> lib = p_player->get_animation_library(StringName());
	if (lib.is_null()) {
		lib.instantiate();
		p_player->add_animation_library(StringName(), lib);
	}
	Ref<Animation> anim;
	if (lib->has_animation(StringName(p_anim_name))) {
		anim = lib->get_animation(StringName(p_anim_name));
	} else {
		anim.instantiate();
		lib->add_animation(StringName(p_anim_name), anim);
	}
	return anim;
}

Dictionary JustAMCPErgonomicsTools::animation_preset(const Dictionary &p_args) {
	Node *root = JustAMCPEditorSceneAccess::get_edited_root();
	if (!root) {
		return justamcp_make_error(JUSTAMCP_ERR_NOT_READY, "No scene is currently open.");
	}
	AnimationPlayer *player = Object::cast_to<AnimationPlayer>(justamcp_find_node_in_root(root, String(p_args.get("player_path", p_args.get("node_path", "")))));
	if (!player) {
		return justamcp_make_error(JUSTAMCP_ERR_VALIDATION, "AnimationPlayer node not found.");
	}
	const String preset = String(p_args.get("preset", "fade_in")).to_lower();
	const String target_path = String(p_args.get("target_path", "."));
	const String anim_name = String(p_args.get("animation", preset));
	const float duration = MAX(0.05f, float(p_args.get("duration", 0.5)));

	Ref<Animation> anim = _get_or_create_anim(player, anim_name);
	anim->set_length(duration);

	if (preset == "fade_in" || preset == "fade_out") {
		const int t = anim->add_track(Animation::TYPE_VALUE);
		anim->track_set_path(t, NodePath(target_path + ":modulate:a"));
		anim->track_insert_key(t, 0.0, preset == "fade_in" ? 0.0f : 1.0f);
		anim->track_insert_key(t, duration, preset == "fade_in" ? 1.0f : 0.0f);
	} else if (preset == "pulse" || preset == "bounce") {
		const int t = anim->add_track(Animation::TYPE_VALUE);
		anim->track_set_path(t, NodePath(target_path + ":scale"));
		const float amp = float(p_args.get("amplitude", 1.2));
		anim->track_insert_key(t, 0.0, Vector2(1.0f, 1.0f));
		anim->track_insert_key(t, duration * 0.5f, Vector2(amp, amp));
		anim->track_insert_key(t, duration, Vector2(1.0f, 1.0f));
	} else if (preset == "shake") {
		const int t = anim->add_track(Animation::TYPE_VALUE);
		anim->track_set_path(t, NodePath(target_path + ":position:x"));
		const float amp = float(p_args.get("amplitude", 8.0));
		anim->track_insert_key(t, 0.0, 0.0f);
		anim->track_insert_key(t, duration * 0.25f, -amp);
		anim->track_insert_key(t, duration * 0.5f, amp);
		anim->track_insert_key(t, duration * 0.75f, -amp * 0.5f);
		anim->track_insert_key(t, duration, 0.0f);
	} else {
		return justamcp_make_error(JUSTAMCP_ERR_VALIDATION, "Unsupported preset (supported: fade_in, fade_out, pulse, bounce, shake).");
	}

	Dictionary ret;
	ret["ok"] = true;
	ret["animation"] = anim_name;
	ret["preset"] = preset;
	ret["duration"] = duration;
	ret["track_count"] = anim->get_track_count();
	return ret;
}

Dictionary JustAMCPErgonomicsTools::animation_tween(const Dictionary &p_args) {
	Node *root = JustAMCPEditorSceneAccess::get_edited_root();
	if (!root) {
		return justamcp_make_error(JUSTAMCP_ERR_NOT_READY, "No scene is currently open.");
	}
	AnimationPlayer *player = Object::cast_to<AnimationPlayer>(justamcp_find_node_in_root(root, String(p_args.get("player_path", p_args.get("node_path", "")))));
	if (!player) {
		return justamcp_make_error(JUSTAMCP_ERR_VALIDATION, "AnimationPlayer node not found.");
	}
	const String anim_name = String(p_args.get("animation", "tween"));
	const String target_path = String(p_args.get("target_path", "."));
	const String property = String(p_args.get("property", ""));
	if (property.is_empty()) {
		return justamcp_make_error(JUSTAMCP_ERR_VALIDATION, "property is required.");
	}
	const float start_time = MAX(0.0f, float(p_args.get("start_time", 0.0)));
	const float duration = MAX(0.01f, float(p_args.get("duration", 0.5)));
	const float ease = float(p_args.get("ease", 1.0));

	Ref<Animation> anim = _get_or_create_anim(player, anim_name);
	if (anim->get_length() < start_time + duration) {
		anim->set_length(start_time + duration);
	}
	const int t = anim->add_track(Animation::TYPE_VALUE);
	anim->track_set_path(t, NodePath(target_path + ":" + property));
	anim->track_insert_key(t, start_time, p_args.get("from", Variant()), ease);
	anim->track_insert_key(t, start_time + duration, p_args.get("to", Variant()), 1.0f);

	Dictionary ret;
	ret["ok"] = true;
	ret["animation"] = anim_name;
	ret["track_index"] = t;
	ret["length"] = anim->get_length();
	return ret;
}

Dictionary JustAMCPErgonomicsTools::file_send(const Dictionary &p_args) {
	String path = String(p_args.get("path", ""));
	const String b64 = String(p_args.get("base64", p_args.get("data_base64", "")));
	if (path.is_empty() || b64.is_empty()) {
		return justamcp_make_error(JUSTAMCP_ERR_VALIDATION, "path and base64 are required.");
	}
	String canonical;
	String sandbox_err;
	if (!justamcp_canonical_sandbox_path(path, canonical, sandbox_err)) {
		return justamcp_make_error(JUSTAMCP_ERR_DENIED, sandbox_err);
	}
	// Quick pre-decode size estimate to reject oversized payloads early.
	if (int64_t(b64.length()) > ((MAX_INLINE_FILE_BYTES / 3) * 4 + 16)) {
		return justamcp_make_error(JUSTAMCP_ERR_VALIDATION, "Payload exceeds 32 MiB inline transfer limit.");
	}
	CharString cs = b64.utf8();
	Vector<uint8_t> decoded;
	decoded.resize(cs.length());
	size_t out_len = 0;
	Error dec_err = CryptoCore::b64_decode(decoded.ptrw(), decoded.size(), &out_len, reinterpret_cast<const unsigned char *>(cs.get_data()), cs.length());
	if (dec_err != OK) {
		return justamcp_make_error(JUSTAMCP_ERR_VALIDATION, "Invalid base64 payload.");
	}
	if (int64_t(out_len) > MAX_INLINE_FILE_BYTES) {
		return justamcp_make_error(JUSTAMCP_ERR_VALIDATION, "Decoded file exceeds 32 MiB limit.");
	}
	decoded.resize(int(out_len));

	const String dir = canonical.get_base_dir();
	Ref<DirAccess> da = DirAccess::create(DirAccess::ACCESS_RESOURCES);
	if (da.is_valid() && !da->dir_exists(dir)) {
		da->make_dir_recursive(dir);
	}
	Ref<FileAccess> f = FileAccess::open(canonical, FileAccess::WRITE);
	if (f.is_null()) {
		return justamcp_make_error(JUSTAMCP_ERR_VALIDATION, "Cannot open file for write: " + canonical);
	}
	f->store_buffer(decoded.ptr(), decoded.size());
	f->close();
	JustAMCPEditorFilesystem::refresh_path(canonical);

	Dictionary ret;
	ret["ok"] = true;
	ret["path"] = canonical;
	ret["bytes_written"] = int64_t(decoded.size());
	return ret;
}

Dictionary JustAMCPErgonomicsTools::file_get(const Dictionary &p_args) {
	String path = String(p_args.get("path", ""));
	if (path.is_empty()) {
		return justamcp_make_error(JUSTAMCP_ERR_VALIDATION, "path is required.");
	}
	String canonical;
	String sandbox_err;
	if (!justamcp_canonical_sandbox_path(path, canonical, sandbox_err)) {
		return justamcp_make_error(JUSTAMCP_ERR_DENIED, sandbox_err);
	}
	if (!FileAccess::exists(canonical)) {
		return justamcp_make_error(JUSTAMCP_ERR_VALIDATION, "File not found: " + canonical);
	}
	Ref<FileAccess> f = FileAccess::open(canonical, FileAccess::READ);
	if (f.is_null()) {
		return justamcp_make_error(JUSTAMCP_ERR_VALIDATION, "Cannot open file: " + canonical);
	}
	const int64_t len = int64_t(f->get_length());
	if (len > MAX_INLINE_FILE_BYTES) {
		return justamcp_make_error(JUSTAMCP_ERR_VALIDATION, "File exceeds 32 MiB inline transfer limit.");
	}
	PackedByteArray buf = f->get_buffer(len);
	f->close();

	String encoded;
	if (buf.size() > 0) {
		Vector<uint8_t> out;
		out.resize(((buf.size() + 2) / 3) * 4 + 4);
		size_t out_len = 0;
		Error enc_err = CryptoCore::b64_encode(out.ptrw(), out.size(), &out_len, buf.ptr(), buf.size());
		if (enc_err != OK) {
			return justamcp_make_error(JUSTAMCP_ERR_VALIDATION, "Base64 encoding failed.");
		}
		encoded.parse_utf8(reinterpret_cast<const char *>(out.ptr()), int(out_len));
	}

	Dictionary ret;
	ret["ok"] = true;
	ret["path"] = canonical;
	ret["bytes"] = len;
	ret["base64"] = encoded;
	return ret;
}

#endif
