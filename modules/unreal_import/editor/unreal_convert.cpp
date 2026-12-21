/**************************************************************************/
/*  unreal_convert.cpp                                                    */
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
/* Unreal and Unreal Engine are trademarks or registered trademarks       */
/* of Epic Games, Inc. Blazium is not affiliated with, sponsored by,      */
/* or endorsed by Epic Games, Inc.                                        */
/**************************************************************************/

#include "unreal_convert.h"

#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "core/io/json.h"
#include "core/io/zip_io.h"
#include "core/templates/hash_set.h"

#if __has_include("modules/regex/regex.h")
#include "modules/regex/regex.h"
#else
#include "core/string/regex.h"
#endif

namespace {

struct MediaItem {
	String rel;
	bool audio = false;
};

struct MeshItem {
	String rel;
};

struct NamedRes {
	String name;
	String res;
};

struct Project {
	String root;
	String title;
	String engine;
	String description;
	Vector<String> module_names;
	Vector<String> module_types;
	Vector<String> plugins;
	Vector<String> maps;
	String default_map;
	Vector<MediaItem> media;
	Vector<MeshItem> meshes;
	Vector<String> warnings;
};

String _escape(String p_text) {
	return p_text.replace("\\", "\\\\").replace("\"", "\\\"");
}

String _node_name(String p_name) {
	String cleaned = p_name.replace("\"", "").strip_edges();
	return cleaned.is_empty() ? String("Node") : cleaned;
}

String _fmt(double p_n) {
	return String::num(p_n);
}

String _icon(const String &p_letter, const String &p_color) {
	return String("<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"128\" height=\"128\" viewBox=\"0 0 128 128\">\n") +
			"  <rect width=\"128\" height=\"128\" rx=\"24\" fill=\"#1a1a2e\"/>\n" +
			"  <circle cx=\"64\" cy=\"64\" r=\"36\" fill=\"" + p_color + "\"/>\n" +
			"  <text x=\"64\" y=\"74\" text-anchor=\"middle\" font-size=\"28\" fill=\"white\" font-family=\"sans-serif\">" + p_letter + "</text>\n" +
			"</svg>\n";
}

Error _write_text(const String &p_path, const String &p_text) {
	Error err = DirAccess::make_dir_recursive_absolute(p_path.get_base_dir());
	if (err != OK && !DirAccess::dir_exists_absolute(p_path.get_base_dir())) {
		return err;
	}
	Ref<FileAccess> file = FileAccess::open(p_path, FileAccess::WRITE);
	if (file.is_null()) {
		return ERR_CANT_CREATE;
	}
	file->store_string(p_text);
	return OK;
}

void _copy_file(const String &p_src, const String &p_dest) {
	DirAccess::make_dir_recursive_absolute(p_dest.get_base_dir());
	if (FileAccess::exists(p_dest)) {
		DirAccess::remove_absolute(p_dest);
	}
	DirAccess::copy_absolute(p_src, p_dest);
}

bool _zip_name_ok(const String &p_name) {
	String name = p_name.replace("\\", "/");
	if (name.begins_with("/") || name.contains(":")) {
		return false;
	}
	Vector<String> parts = name.split("/", false);
	for (const String &part : parts) {
		if (part == "..") {
			return false;
		}
	}
	return true;
}

Error _extract_zip(const String &p_zip, const String &p_dest, String &r_error) {
	Ref<FileAccess> io_fa;
	zlib_filefunc_def io = zipio_create_io(&io_fa);
	unzFile pkg = unzOpen2(p_zip.utf8().get_data(), &io);
	if (!pkg) {
		r_error = TTR("Could not open the Unreal project zip.");
		return ERR_FILE_CANT_OPEN;
	}
	int ret = unzGoToFirstFile(pkg);
	while (ret == UNZ_OK) {
		unz_file_info info;
		char fname[16384];
		ret = unzGetCurrentFileInfo(pkg, &info, fname, 16384, nullptr, 0, nullptr, 0);
		if (ret != UNZ_OK) {
			break;
		}
		String name = String::utf8(fname).replace("\\", "/");
		if (!name.begins_with("__MACOSX") && !name.is_empty()) {
			if (!_zip_name_ok(name)) {
				unzClose(pkg);
				r_error = TTR("The Unreal zip contains an unsafe path.");
				return ERR_FILE_CORRUPT;
			}
			String target = p_dest.path_join(name);
			if (name.ends_with("/")) {
				DirAccess::make_dir_recursive_absolute(target);
			} else if (info.uncompressed_size > 512 * 1024 * 1024) {
				unzClose(pkg);
				r_error = TTR("A file in the Unreal zip is too large.");
				return ERR_FILE_CORRUPT;
			} else {
				PackedByteArray data;
				data.resize(info.uncompressed_size);
				unzOpenCurrentFile(pkg);
				int got = info.uncompressed_size == 0 ? 0 : unzReadCurrentFile(pkg, data.ptrw(), data.size());
				unzCloseCurrentFile(pkg);
				if (got < 0) {
					unzClose(pkg);
					r_error = TTR("Could not read a file from the Unreal zip.");
					return ERR_FILE_CORRUPT;
				}
				DirAccess::make_dir_recursive_absolute(target.get_base_dir());
				Ref<FileAccess> out = FileAccess::open(target, FileAccess::WRITE);
				if (out.is_valid() && got > 0) {
					out->store_buffer(data.ptr(), got);
				}
			}
		}
		ret = unzGoToNextFile(pkg);
	}
	unzClose(pkg);
	return OK;
}

String _uproject_file(const String &p_dir) {
	Ref<DirAccess> dir = DirAccess::open(p_dir);
	if (dir.is_null()) {
		return String();
	}
	dir->list_dir_begin();
	for (String name = dir->get_next(); !name.is_empty(); name = dir->get_next()) {
		if (!dir->current_is_dir() && name.get_extension().to_lower() == "uproject") {
			dir->list_dir_end();
			return p_dir.path_join(name);
		}
	}
	dir->list_dir_end();
	return String();
}

bool _is_root(const String &p_dir) {
	return !_uproject_file(p_dir).is_empty();
}

String _unique_child(const String &p_dir) {
	Ref<DirAccess> dir = DirAccess::open(p_dir);
	if (dir.is_null()) {
		return String();
	}
	String found;
	dir->list_dir_begin();
	for (String name = dir->get_next(); !name.is_empty(); name = dir->get_next()) {
		if (name.begins_with(".") || !dir->current_is_dir()) {
			continue;
		}
		String child = p_dir.path_join(name);
		if (_is_root(child)) {
			if (!found.is_empty()) {
				dir->list_dir_end();
				return String();
			}
			found = child;
		}
	}
	dir->list_dir_end();
	return found;
}

String _find_root(const String &p_path, const String &p_ceiling = String()) {
	String start = p_path;
	if (FileAccess::exists(p_path) && !DirAccess::dir_exists_absolute(p_path)) {
		start = p_path.get_base_dir();
	}
	String current = start;
	String ceiling = p_ceiling.simplify_path();
	for (int i = 0; i < 8; i++) {
		if (_is_root(current)) {
			return current;
		}
		if (!ceiling.is_empty() && current.simplify_path() == ceiling) {
			break;
		}
		String parent = current.get_base_dir();
		if (parent == current) {
			break;
		}
		current = parent;
	}
	if (DirAccess::dir_exists_absolute(start)) {
		return _unique_child(start);
	}
	return String();
}

void _walk(const String &p_dir, const String &p_root, Project &r_project, HashSet<String> &r_seen_maps) {
	Ref<DirAccess> dir = DirAccess::open(p_dir);
	if (dir.is_null()) {
		return;
	}
	Vector<String> children;
	dir->list_dir_begin();
	for (String name = dir->get_next(); !name.is_empty(); name = dir->get_next()) {
		if (name.begins_with(".") || name == "DerivedDataCache" || name == "Intermediate") {
			continue;
		}
		String full = p_dir.path_join(name);
		if (dir->current_is_dir()) {
			children.push_back(full);
			continue;
		}
		String rel = full.substr(p_root.length());
		if (rel.begins_with("/")) {
			rel = rel.substr(1);
		}
		String ext = name.get_extension().to_lower();
		if (ext == "umap") {
			String map = name.get_basename();
			if (!map.is_empty() && !r_seen_maps.has(map)) {
				r_seen_maps.insert(map);
				r_project.maps.push_back(map);
			}
		} else if (ext == "png" || ext == "jpg" || ext == "jpeg" || ext == "webp" || ext == "gif" || ext == "ogg" || ext == "opus" || ext == "wav" || ext == "mp3") {
			MediaItem item;
			item.rel = rel;
			item.audio = ext == "ogg" || ext == "opus" || ext == "wav" || ext == "mp3";
			r_project.media.push_back(item);
		} else if ((ext == "glb" || ext == "gltf" || ext == "fbx" || ext == "obj") && r_project.meshes.size() < 24) {
			MeshItem mesh;
			mesh.rel = rel;
			r_project.meshes.push_back(mesh);
		}
	}
	dir->list_dir_end();
	for (const String &child : children) {
		_walk(child, p_root, r_project, r_seen_maps);
	}
}

String _ini_value(const String &p_text, const String &p_key) {
	Ref<RegEx> re = RegEx::create_from_string("^\\s*" + p_key + "\\s*=\\s*(.+)$");
	if (!re.is_valid() || !re->is_valid()) {
		return String();
	}
	PackedStringArray lines = p_text.split("\n", true);
	for (int i = 0; i < lines.size(); i++) {
		Ref<RegExMatch> found = re->search(lines[i]);
		if (found.is_null() || found->get_start(0) != 0) {
			continue;
		}
		String value = found->get_string(1).strip_edges();
		if (value.begins_with("\"") && value.ends_with("\"") && value.length() >= 2) {
			value = value.substr(1, value.length() - 2);
		}
		return value;
	}
	return String();
}

String _map_name(const String &p_value) {
	if (p_value.is_empty()) {
		return String();
	}
	String leaf = p_value.get_file();
	int dot = leaf.find(".");
	return dot >= 0 ? leaf.substr(0, dot) : leaf;
}

void _add_map(Project &r_project, HashSet<String> &r_seen, const String &p_name) {
	if (p_name.is_empty() || r_seen.has(p_name)) {
		return;
	}
	r_seen.insert(p_name);
	r_project.maps.push_back(p_name);
}

void _parse(Project &r_project) {
	String uproject = _uproject_file(r_project.root);
	if (uproject.is_empty()) {
		r_project.title = r_project.root.get_file();
		r_project.warnings.push_back("No .uproject file found.");
		return;
	}
	Ref<FileAccess> file = FileAccess::open(uproject, FileAccess::READ);
	String text = file.is_valid() ? file->get_as_utf8_string() : String();
	if (!text.is_empty() && text[0] == 0xfeff) {
		text = text.substr(1);
	}
	Variant parsed = JSON::parse_string(text);
	Dictionary data;
	if (parsed.get_type() == Variant::DICTIONARY) {
		data = parsed;
	} else {
		r_project.warnings.push_back("Could not parse .uproject JSON.");
	}
	String friendly = data.get("FriendlyName", "");
	String description = data.get("Description", "");
	r_project.title = !friendly.is_empty() ? friendly : (!description.is_empty() ? description : uproject.get_file().get_basename());
	r_project.engine = data.get("EngineAssociation", "");
	r_project.description = description;
	Array modules = data.get("Modules", Array());
	for (int i = 0; i < modules.size(); i++) {
		Dictionary mod = modules[i];
		String name = mod.get("Name", "");
		if (name.is_empty()) {
			continue;
		}
		r_project.module_names.push_back(name);
		r_project.module_types.push_back(mod.get("Type", ""));
	}
	Array plugins = data.get("Plugins", Array());
	for (int i = 0; i < plugins.size(); i++) {
		Dictionary plugin = plugins[i];
		if (plugin.is_empty()) {
			continue;
		}
		if (plugin.has("Enabled") && !(bool)plugin["Enabled"]) {
			continue;
		}
		String name = plugin.get("Name", "");
		if (!name.is_empty()) {
			r_project.plugins.push_back(name);
		}
	}
	String ini;
	String ini_path = r_project.root.path_join("Config/DefaultEngine.ini");
	if (FileAccess::exists(ini_path)) {
		Ref<FileAccess> ini_file = FileAccess::open(ini_path, FileAccess::READ);
		if (ini_file.is_valid()) {
			ini = ini_file->get_as_utf8_string();
		}
	}
	r_project.default_map = _map_name(_ini_value(ini, "GameDefaultMap"));
	String startup = _map_name(_ini_value(ini, "EditorStartupMap"));
	HashSet<String> seen;
	_add_map(r_project, seen, r_project.default_map);
	_add_map(r_project, seen, startup);
	bool saw_content = DirAccess::dir_exists_absolute(r_project.root.path_join("Content"));
	if (saw_content) {
		_walk(r_project.root.path_join("Content"), r_project.root, r_project, seen);
	}
	if (DirAccess::dir_exists_absolute(r_project.root.path_join("Media"))) {
		_walk(r_project.root.path_join("Media"), r_project.root, r_project, seen);
	}
	if (!saw_content) {
		r_project.warnings.push_back("No Content/ directory. Map and asset lists may be empty.");
	}
	if (r_project.maps.is_empty()) {
		r_project.warnings.push_back("No .umap files or GameDefaultMap were found.");
	}
	r_project.warnings.push_back("Unreal .uasset and .umap binaries are not converted. Maps are listed so the Blazium project can be opened.");
}

int _mesh_rank(const String &p_rel) {
	String ext = p_rel.get_extension().to_lower();
	if (ext == "glb" || ext == "gltf") {
		return 0;
	}
	if (ext == "obj") {
		return 1;
	}
	return 2;
}

struct MeshOrder {
	_FORCE_INLINE_ bool operator()(const MeshItem &a, const MeshItem &b) const {
		int ra = _mesh_rank(a.rel);
		int rb = _mesh_rank(b.rel);
		if (ra == rb) {
			return a.rel < b.rel;
		}
		return ra < rb;
	}
};

Vector<MeshItem> _prefer_meshes(Vector<MeshItem> p_items) {
	p_items.sort_custom<MeshOrder>();
	Vector<MeshItem> chosen;
	HashSet<String> stems;
	for (int i = 0; i < p_items.size() && chosen.size() < 4; i++) {
		String stem = p_items[i].rel.get_file().get_basename().to_lower();
		if (stems.has(stem)) {
			continue;
		}
		stems.insert(stem);
		chosen.push_back(p_items[i]);
	}
	return chosen;
}

String _strip_content(String p_rel) {
	if (p_rel.begins_with("Content/")) {
		return p_rel.substr(8);
	}
	if (p_rel.begins_with("Media/")) {
		return p_rel.substr(6);
	}
	return p_rel;
}

String _emit_main(const Project &p_project, const Vector<NamedRes> &p_images, const Vector<NamedRes> &p_meshes) {
	Vector<String> lines;
	lines.push_back("[gd_scene load_steps=" + itos(p_images.size() + p_meshes.size() + 2) + " format=3]");
	lines.push_back("");
	lines.push_back("[ext_resource type=\"Script\" path=\"res://scripts/Explore.gd\" id=\"explore_script\"]");
	for (int i = 0; i < p_images.size(); i++) {
		lines.push_back("[ext_resource type=\"Texture2D\" path=\"" + p_images[i].res + "\" id=\"" + itos(i + 1) + "_tex\"]");
	}
	for (int i = 0; i < p_meshes.size(); i++) {
		lines.push_back("[ext_resource type=\"PackedScene\" path=\"" + p_meshes[i].res + "\" id=\"mesh_" + itos(i) + "\"]");
	}
	lines.push_back("");
	lines.push_back("[node name=\"Main\" type=\"Node2D\"]");
	lines.push_back("");
	lines.push_back("[node name=\"Camera2D\" type=\"Camera2D\" parent=\".\"]");
	lines.push_back("position = Vector2(640, 360)");
	lines.push_back("");
	String engine = p_project.engine.is_empty() ? String("Unreal") : String("Unreal ") + p_project.engine;
	lines.push_back("[node name=\"Title\" type=\"Label\" parent=\".\"]");
	lines.push_back("offset_left = 40.0");
	lines.push_back("offset_top = 24.0");
	lines.push_back("offset_right = 900.0");
	lines.push_back("offset_bottom = 80.0");
	lines.push_back("text = \"" + _escape(p_project.title) + " (" + engine + ")\"");
	lines.push_back("");
	for (int i = 0; i < p_project.maps.size(); i++) {
		String map = p_project.maps[i];
		String label = map == p_project.default_map ? map + " (default map)" : map;
		lines.push_back("[node name=\"" + _escape(_node_name(map)) + "\" type=\"Label\" parent=\".\"]");
		lines.push_back("offset_left = 40.0");
		lines.push_back("offset_top = " + itos(120 + i * 36) + ".0");
		lines.push_back("offset_right = 900.0");
		lines.push_back("offset_bottom = " + itos(150 + i * 36) + ".0");
		lines.push_back("text = \"" + _escape(label) + "\"");
		lines.push_back("");
	}
	for (int i = 0; i < p_images.size(); i++) {
		lines.push_back("[node name=\"" + _escape(_node_name(p_images[i].name)) + "\" type=\"Sprite2D\" parent=\".\"]");
		lines.push_back("position = Vector2(" + _fmt(160 + (i % 6) * 140) + ", " + _fmt(520 + (i / 6) * 80) + ")");
		lines.push_back("texture = ExtResource(\"" + itos(i + 1) + "_tex\")");
		lines.push_back("");
	}
	if (!p_meshes.is_empty()) {
		lines.push_back("[node name=\"Stage\" type=\"SubViewportContainer\" parent=\".\"]");
		lines.push_back("offset_left = 760.0");
		lines.push_back("offset_top = 80.0");
		lines.push_back("offset_right = 1240.0");
		lines.push_back("offset_bottom = 560.0");
		lines.push_back("");
		lines.push_back("[node name=\"Viewport\" type=\"SubViewport\" parent=\"Stage\"]");
		lines.push_back("size = Vector2i(480, 480)");
		lines.push_back("render_target_update_mode = 4");
		lines.push_back("");
		lines.push_back("[node name=\"Camera3D\" type=\"Camera3D\" parent=\"Stage/Viewport\"]");
		lines.push_back("transform = Transform3D(1, 0, 0, 0, 0.866025, 0.5, 0, -0.5, 0.866025, 0, 1.8, 3.4)");
		lines.push_back("current = true");
		lines.push_back("");
		lines.push_back("[node name=\"Light\" type=\"DirectionalLight3D\" parent=\"Stage/Viewport\"]");
		lines.push_back("transform = Transform3D(1, 0, 0, 0, 0.707107, 0.707107, 0, -0.707107, 0.707107, 0, 3, 2)");
		lines.push_back("");
		for (int i = 0; i < p_meshes.size(); i++) {
			double x = (i - (p_meshes.size() - 1) / 2.0) * 1.8;
			lines.push_back("[node name=\"" + _escape(_node_name(p_meshes[i].name)) + "\" parent=\"Stage/Viewport\" instance=ExtResource(\"mesh_" + itos(i) + "\")]");
			lines.push_back("transform = Transform3D(1, 0, 0, 0, 1, 0, 0, 0, 1, " + _fmt(x) + ", 0, 0)");
			lines.push_back("");
		}
	}
	lines.push_back("[node name=\"Token\" type=\"Polygon2D\" parent=\".\"]");
	lines.push_back("position = Vector2(180, 360)");
	lines.push_back("color = Color(0.92, 0.35, 0.05, 1)");
	lines.push_back("polygon = PackedVector2Array(-18, -18, 18, -18, 18, 18, -18, 18)");
	lines.push_back("script = ExtResource(\"explore_script\")");
	lines.push_back("");
	String out;
	for (int i = 0; i < lines.size(); i++) {
		if (i > 0) {
			out += "\n";
		}
		out += lines[i];
	}
	return out;
}

Error _write_project(const Project &p_project, const String &p_dest, String &r_error) {
	Error err = DirAccess::make_dir_recursive_absolute(p_dest);
	if (err != OK && !DirAccess::dir_exists_absolute(p_dest)) {
		r_error = TTR("Could not create the Blazium project folder.");
		return err;
	}
	Vector<NamedRes> images;
	for (int i = 0; i < p_project.media.size(); i++) {
		String src = p_project.root.path_join(p_project.media[i].rel);
		if (!FileAccess::exists(src)) {
			continue;
		}
		String folder = p_project.media[i].audio ? String("assets/audio") : String("assets/textures");
		String dest_rel = folder.path_join(_strip_content(p_project.media[i].rel));
		_copy_file(src, p_dest.path_join(dest_rel));
		if (!p_project.media[i].audio && images.size() < 6) {
			NamedRes image;
			image.name = p_project.media[i].rel.get_file().get_basename();
			image.res = String("res://") + dest_rel;
			images.push_back(image);
		}
	}
	Vector<MeshItem> chosen = _prefer_meshes(p_project.meshes);
	Vector<NamedRes> meshes;
	for (int i = 0; i < chosen.size(); i++) {
		String src = p_project.root.path_join(chosen[i].rel);
		if (!FileAccess::exists(src)) {
			continue;
		}
		String dest_rel = String("assets/meshes/").path_join(_strip_content(chosen[i].rel));
		_copy_file(src, p_dest.path_join(dest_rel));
		NamedRes mesh;
		mesh.name = chosen[i].rel.get_file().get_basename();
		mesh.res = String("res://") + dest_rel;
		meshes.push_back(mesh);
	}
	err = _write_text(p_dest.path_join("scripts/Explore.gd"),
			"extends Polygon2D\n"
			"## Arrow keys move this marker. Level geometry in .umap files is not converted.\n"
			"\n"
			"func _process(delta: float) -> void:\n"
			"\tvar motion := Input.get_vector(\"ui_left\", \"ui_right\", \"ui_up\", \"ui_down\")\n"
			"\tposition += motion * 280.0 * delta\n");
	if (err != OK) {
		r_error = TTR("Could not write the Unreal explore script.");
		return err;
	}
	err = _write_text(p_dest.path_join("scenes/Main.tscn"), _emit_main(p_project, images, meshes));
	if (err != OK) {
		r_error = TTR("Could not write the Unreal main scene.");
		return err;
	}
	String engine_bit = p_project.engine.is_empty() ? String("Unreal Engine") : String("Unreal Engine ") + p_project.engine;
	String project = String("; Engine configuration file — Blazium / Godot 4 compatible\n") +
			"; Generated by EverythingToBlazium from " + engine_bit + " project \"" + p_project.title + "\"\n\n" +
			"config_version=5\n\n[application]\n\n" +
			"config/name=\"" + _escape(p_project.title) + "\"\n" +
			"config/description=\"Converted from Unreal Engine by EverythingToBlazium\"\n" +
			"run/main_scene=\"res://scenes/Main.tscn\"\n" +
			"config/features=PackedStringArray(\"4.3\", \"Forward Plus\")\n" +
			"config/icon=\"res://icon.svg\"\n\n[display]\n\n" +
			"window/size/viewport_width=1280\nwindow/size/viewport_height=720\n\n[rendering]\n\n" +
			"renderer/rendering_method=\"forward_plus\"\n";
	err = _write_text(p_dest.path_join("project.godot"), project);
	if (err != OK) {
		r_error = TTR("Could not write project.godot.");
		return err;
	}
	_write_text(p_dest.path_join("icon.svg"), _icon("U", "#ea580c"));
	Array modules;
	for (int i = 0; i < p_project.module_names.size(); i++) {
		Dictionary mod;
		mod["name"] = p_project.module_names[i];
		mod["type"] = i < p_project.module_types.size() ? p_project.module_types[i] : String();
		modules.push_back(mod);
	}
	Array plugins;
	for (int i = 0; i < p_project.plugins.size(); i++) {
		plugins.push_back(p_project.plugins[i]);
	}
	Array maps;
	for (int i = 0; i < p_project.maps.size(); i++) {
		maps.push_back(p_project.maps[i]);
	}
	Array media;
	for (int i = 0; i < p_project.media.size(); i++) {
		media.push_back(p_project.media[i].rel);
	}
	Array mesh_rels;
	for (int i = 0; i < p_project.meshes.size(); i++) {
		mesh_rels.push_back(p_project.meshes[i].rel);
	}
	Array warnings;
	for (int i = 0; i < p_project.warnings.size(); i++) {
		warnings.push_back(p_project.warnings[i]);
	}
	Dictionary manifest;
	manifest["title"] = p_project.title;
	manifest["engine"] = p_project.engine;
	manifest["description"] = p_project.description;
	manifest["modules"] = modules;
	manifest["plugins"] = plugins;
	manifest["maps"] = maps;
	manifest["defaultMap"] = p_project.default_map;
	manifest["media"] = media;
	manifest["meshes"] = mesh_rels;
	manifest["warnings"] = warnings;
	manifest["source"] = "unreal";
	_write_text(p_dest.path_join("data/unreal_manifest.json"), JSON::stringify(manifest, "  ", false) + "\n");
	String module_list;
	for (int i = 0; i < p_project.module_names.size(); i++) {
		if (i) {
			module_list += ", ";
		}
		module_list += p_project.module_names[i];
	}
	if (module_list.is_empty()) {
		module_list = "(none)";
	}
	String plugin_list;
	for (int i = 0; i < p_project.plugins.size(); i++) {
		if (i) {
			plugin_list += ", ";
		}
		plugin_list += p_project.plugins[i];
	}
	if (plugin_list.is_empty()) {
		plugin_list = "(none)";
	}
	String map_list;
	for (int i = 0; i < p_project.maps.size(); i++) {
		if (i) {
			map_list += ", ";
		}
		map_list += p_project.maps[i];
	}
	if (map_list.is_empty()) {
		map_list = "(none)";
	}
	String warning_block;
	if (!p_project.warnings.is_empty()) {
		warning_block = "## Warnings\n";
		for (int i = 0; i < p_project.warnings.size(); i++) {
			warning_block += "- " + p_project.warnings[i] + "\n";
		}
	}
	String notes = String("# ") + p_project.title + " — Unreal → Blazium\n\n" +
			"Generated by **EverythingToBlazium**.\n\n" +
			"## Source\n- " + engine_bit + "\n" +
			"- Modules: " + module_list + "\n" +
			"- Plugins: " + plugin_list + "\n" +
			"- Maps: " + map_list + "\n" +
			"- Loose media copied: " + itos(p_project.media.size()) + "\n" +
			"- Loose meshes instanced: " + itos(p_project.meshes.size()) + "\n\n" +
			"## How to open\n" +
			"1. Open this folder in **Blazium** (or Godot 4.x).\n" +
			"2. Run `scenes/Main.tscn`.\n\n" +
			"## What was mapped\n" +
			"- `.uproject` name, engine association, modules, and plugins\n" +
			"- `GameDefaultMap` / `EditorStartupMap` and `Content/**/*.umap` names\n" +
			"- Loose images and audio under `Content/` (png, jpg, ogg, wav, mp3)\n" +
			"- Loose `.glb`, `.gltf`, `.fbx`, and `.obj` meshes, instanced in a 3D viewport (glTF preferred over a same-named FBX)\n\n" +
			"## Limitations\n" +
			"- `.uasset` and `.umap` level geometry, Blueprints, and materials are not converted.\n" +
			"- The orange marker is still the thing you move. Copied meshes are visible in the viewport beside it.\n\n" +
			warning_block;
	return _write_text(p_dest.path_join("CONVERT.md"), notes);
}

} // namespace

Error convert_unreal_project(const String &p_source, const String &p_destination, String &r_error) {
	String source = p_source.strip_edges();
	if (source.is_empty() || (!FileAccess::exists(source) && !DirAccess::dir_exists_absolute(source))) {
		r_error = TTR("Unreal project was not found.");
		return ERR_FILE_NOT_FOUND;
	}
	Error temp_err = OK;
	Ref<DirAccess> temp;
	String root;
	if (!DirAccess::dir_exists_absolute(source) && source.get_extension().to_lower() == "zip") {
		temp = DirAccess::create_temp("e2b-unreal", false, &temp_err);
		if (temp.is_null() || temp_err != OK) {
			r_error = TTR("Could not create a temporary folder for the Unreal zip.");
			return temp_err == OK ? FAILED : temp_err;
		}
		String extracted = temp->get_current_dir();
		Error err = _extract_zip(source, extracted, r_error);
		if (err != OK) {
			return err;
		}
		root = _find_root(extracted, extracted);
		if (root.is_empty()) {
			r_error = TTR("ZIP has no Unreal project.");
			return ERR_FILE_UNRECOGNIZED;
		}
	} else {
		root = _find_root(source);
		if (root.is_empty()) {
			r_error = TTR("Not an Unreal project (no .uproject).");
			return ERR_FILE_UNRECOGNIZED;
		}
	}
	Project project;
	project.root = root;
	_parse(project);
	Error err = _write_project(project, p_destination, r_error);
	if (err != OK) {
		return err;
	}
	if (!FileAccess::exists(p_destination.path_join("project.godot"))) {
		r_error = TTR("Unreal import finished without writing project.godot.");
		return FAILED;
	}
	return OK;
}
