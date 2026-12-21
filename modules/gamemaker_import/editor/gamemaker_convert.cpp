/**************************************************************************/
/*  gamemaker_convert.cpp                                                 */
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
/* GameMaker is the intellectual property of YoYo Games Ltd.              */
/* Blazium is not affiliated with, sponsored by, or endorsed by           */
/* YoYo Games Ltd.                                                        */
/**************************************************************************/

#include "gamemaker_convert.h"

#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "core/io/json.h"
#include "core/io/zip_io.h"
#include "core/math/math_funcs.h"
#include "core/templates/hash_map.h"
#include "core/templates/hash_set.h"

#if __has_include("modules/regex/regex.h")
#include "modules/regex/regex.h"
#else
#include "core/string/regex.h"
#endif

#include <cstdio>

namespace {

#include "gamemaker_templates.inc"

struct GmCell {
	int x = 0;
	int y = 0;
	int index = 0;
	int mirror = 0;
	int flip = 0;
};

struct GmTileLayer {
	String name;
	String tileset;
	double grid_x = 0;
	double grid_y = 0;
	double x = 0;
	double y = 0;
	Vector<GmCell> cells;
};

struct GmInst {
	String name;
	double x = 0;
	double y = 0;
	double scale_x = 1;
	double scale_y = 1;
	double rotation = 0;
	String sprite;
};

struct GmRoom {
	String name;
	double width = 1024;
	double height = 768;
	Vector<GmInst> instances;
	Vector<GmTileLayer> tile_layers;
};

struct GmSprite {
	String name;
	double width = 0;
	double height = 0;
	double origin_x = 0;
	double origin_y = 0;
	String image_path;
};

struct GmSound {
	String name;
	String path;
};

struct GmTileset {
	String name;
	double tile_w = 16;
	double tile_h = 16;
	double columns = 0;
	String sprite;
};

struct SpriteRes {
	String res;
	double width = 0;
	double height = 0;
	double origin_x = 0;
	double origin_y = 0;
};

struct GmProject {
	String root;
	String title;
	String format;
	String version;
	Vector<GmRoom> rooms;
	Vector<GmSprite> sprites;
	Vector<GmSound> sounds;
	HashMap<String, GmTileset> tilesets;
	Vector<String> warnings;
};

const char *GMX_RESOURCES[] = {
	".sprite.gmx",
	".object.gmx",
	".room.gmx",
	".sound.gmx",
	".background.gmx",
	".path.gmx",
	".font.gmx",
	".timeline.gmx",
	".shader.gmx",
	".extension.gmx",
	".particle.gmx",
};

bool _is_project_file(const String &p_name) {
	String lower = p_name.to_lower();
	if (lower.ends_with(".yyp")) {
		return true;
	}
	if (!lower.ends_with(".gmx")) {
		return false;
	}
	for (const char *suffix : GMX_RESOURCES) {
		if (lower.ends_with(suffix)) {
			return false;
		}
	}
	return true;
}

bool _is_image_name(const String &p_name) {
	String ext = p_name.get_extension().to_lower();
	return ext == "png" || ext == "jpg" || ext == "jpeg" || ext == "webp" || ext == "gif";
}

bool _is_audio_name(const String &p_name) {
	String ext = p_name.get_extension().to_lower();
	return ext == "ogg" || ext == "opus" || ext == "wav" || ext == "mp3";
}

String _fmt(double p_n) {
	if (!Math::is_finite(p_n)) {
		return "0";
	}
	double rounded = Math::round(p_n * 1000000.0) / 1000000.0;
	char buf[64];
	snprintf(buf, sizeof(buf), "%.6f", rounded);
	String text = String::utf8(buf);
	if (text.contains(".")) {
		while (text.ends_with("0")) {
			text = text.substr(0, text.length() - 1);
		}
		if (text.ends_with(".")) {
			text = text.substr(0, text.length() - 1);
		}
	}
	if (text == "-0") {
		text = "0";
	}
	return text.is_empty() ? String("0") : text;
}

Variant _jnum(double p_n) {
	if (!Math::is_finite(p_n)) {
		return 0;
	}
	if (p_n == Math::round(p_n) && p_n >= (double)INT64_MIN && p_n <= (double)INT64_MAX) {
		return (int64_t)p_n;
	}
	return p_n;
}

String _escape(const String &p_text) {
	return p_text.replace("\\", "\\\\").replace("\"", "\\\"");
}

String _sanitize_file(const String &p_name) {
	String out;
	bool pending = false;
	for (int i = 0; i < p_name.length(); i++) {
		char32_t c = p_name[i];
		bool ok = (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_' || c == '.' || c == '-';
		if (ok) {
			out += String::chr(c);
			pending = false;
		} else if (!pending) {
			out += "_";
			pending = true;
		}
	}
	return out.is_empty() ? String("Room") : out;
}

String _sanitize_node(const String &p_name) {
	String cleaned = p_name.replace("\"", "").strip_edges();
	return cleaned.is_empty() ? String("Node") : cleaned;
}

String _icon() {
	return String("<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"128\" height=\"128\" viewBox=\"0 0 128 128\">\n") +
			"  <rect width=\"128\" height=\"128\" rx=\"24\" fill=\"#1a1a2e\"/>\n" +
			"  <circle cx=\"64\" cy=\"64\" r=\"36\" fill=\"#16a34a\"/>\n" +
			"  <text x=\"64\" y=\"74\" text-anchor=\"middle\" font-size=\"28\" fill=\"white\" font-family=\"sans-serif\">G</text>\n" +
			"</svg>\n";
}

double _num(const Variant &p_value, double p_fallback = 0) {
	if (p_value.get_type() == Variant::INT) {
		return (int64_t)p_value;
	}
	if (p_value.get_type() == Variant::FLOAT) {
		double n = p_value;
		return Math::is_finite(n) ? n : p_fallback;
	}
	if (p_value.get_type() == Variant::BOOL) {
		return p_value ? 1.0 : 0.0;
	}
	if (p_value.get_type() == Variant::STRING) {
		String text = String(p_value).strip_edges();
		if (text.is_empty()) {
			return 0.0;
		}
		if (text.is_valid_float() || text.is_valid_int()) {
			double n = text.to_float();
			return Math::is_finite(n) ? n : p_fallback;
		}
	}
	return p_fallback;
}

String _as_string(const Variant &p_value) {
	if (p_value.get_type() == Variant::STRING) {
		return p_value;
	}
	if (p_value.get_type() == Variant::INT || p_value.get_type() == Variant::FLOAT || p_value.get_type() == Variant::BOOL) {
		return String(p_value);
	}
	return String();
}

Array _as_array(const Variant &p_value) {
	if (p_value.get_type() == Variant::ARRAY) {
		return p_value;
	}
	return Array();
}

Variant _coalesce(const Dictionary &p_dict, const String &p_a, const String &p_b) {
	if (p_dict.has(p_a) && p_dict[p_a].get_type() != Variant::NIL) {
		return p_dict[p_a];
	}
	if (!p_b.is_empty() && p_dict.has(p_b) && p_dict[p_b].get_type() != Variant::NIL) {
		return p_dict[p_b];
	}
	return Variant();
}

double _coalesce_num(const Dictionary &p_dict, const String &p_a, const String &p_b, double p_fallback) {
	Variant value = _coalesce(p_dict, p_a, p_b);
	if (value.get_type() == Variant::NIL) {
		return p_fallback;
	}
	return _num(value, p_fallback);
}

String _dict_name(const Dictionary &p_dict, const String &p_fallback) {
	String name = _as_string(_coalesce(p_dict, "name", "%Name"));
	return name.is_empty() ? p_fallback : name;
}

String _ref_name(const Variant &p_ref) {
	if (p_ref.get_type() == Variant::STRING) {
		return p_ref;
	}
	if (p_ref.get_type() == Variant::DICTIONARY) {
		Dictionary dict = p_ref;
		if (dict.has("name") && dict["name"].get_type() != Variant::NIL) {
			return _as_string(dict["name"]);
		}
	}
	return String();
}

String _resource_path(const Variant &p_resource) {
	if (p_resource.get_type() != Variant::DICTIONARY) {
		return String();
	}
	Dictionary resource = p_resource;
	String rel;
	if (resource.get("id", Variant()).get_type() == Variant::DICTIONARY) {
		Dictionary id = resource["id"];
		if (id.get("path", Variant()).get_type() == Variant::STRING) {
			rel = id["path"];
		}
	}
	if (rel.is_empty() && resource.get("resourcePath", Variant()).get_type() == Variant::STRING) {
		rel = resource["resourcePath"];
	}
	return rel.replace("\\", "/");
}

String _read_text(const String &p_path) {
	if (!FileAccess::exists(p_path)) {
		return String();
	}
	return FileAccess::get_file_as_string(p_path);
}

String _strip_trailing_commas(const String &p_text) {
	String out;
	bool in_string = false;
	bool escaped = false;
	for (int i = 0; i < p_text.length(); i++) {
		char32_t c = p_text[i];
		if (in_string) {
			out += c;
			if (escaped) {
				escaped = false;
			} else if (c == '\\') {
				escaped = true;
			} else if (c == '"') {
				in_string = false;
			}
			continue;
		}
		if (c == '"') {
			in_string = true;
			out += c;
			continue;
		}
		if (c == ',') {
			int j = i + 1;
			while (j < p_text.length()) {
				char32_t n = p_text[j];
				if (n != ' ' && n != '\t' && n != '\n' && n != '\r') {
					break;
				}
				j++;
			}
			if (j < p_text.length() && (p_text[j] == '}' || p_text[j] == ']')) {
				continue;
			}
		}
		out += c;
	}
	return out;
}

Variant _read_json(const String &p_path) {
	String text = _read_text(p_path);
	if (text.is_empty()) {
		return Variant();
	}
	if (text[0] == 0xfeff) {
		text = text.substr(1);
	}
	Variant parsed = JSON::parse_string(text);
	if (parsed.get_type() != Variant::NIL) {
		return parsed;
	}
	return JSON::parse_string(_strip_trailing_commas(text));
}

String _relative(const String &p_root, const String &p_abs) {
	String root = p_root.simplify_path();
	String abs = p_abs.simplify_path();
	if (!root.ends_with("/")) {
		root += "/";
	}
	if (abs.begins_with(root)) {
		return abs.substr(root.length());
	}
	return abs;
}

String _join(const String &p_root, const String &p_rel) {
	if (p_rel.is_absolute_path()) {
		return p_rel;
	}
	return p_root.path_join(p_rel);
}

Error _write_text(const String &p_path, const String &p_text) {
	String folder = p_path.get_base_dir();
	Error err = DirAccess::make_dir_recursive_absolute(folder);
	if (err != OK && !DirAccess::dir_exists_absolute(folder)) {
		return err;
	}
	Ref<FileAccess> file = FileAccess::open(p_path, FileAccess::WRITE);
	if (file.is_null()) {
		return ERR_CANT_CREATE;
	}
	file->store_string(p_text);
	return OK;
}

Error _copy_file(const String &p_src, const String &p_dest) {
	String folder = p_dest.get_base_dir();
	Error err = DirAccess::make_dir_recursive_absolute(folder);
	if (err != OK && !DirAccess::dir_exists_absolute(folder)) {
		return err;
	}
	if (FileAccess::exists(p_dest)) {
		DirAccess::remove_absolute(p_dest);
	}
	return DirAccess::copy_absolute(p_src, p_dest);
}

void _list_files(const String &p_dir, bool p_recursive, bool (*p_pred)(const String &), Vector<String> &r_out) {
	Ref<DirAccess> dir = DirAccess::open(p_dir);
	if (dir.is_null()) {
		return;
	}
	Vector<String> children;
	dir->list_dir_begin();
	for (String name = dir->get_next(); !name.is_empty(); name = dir->get_next()) {
		if (name.begins_with(".")) {
			continue;
		}
		String full = p_dir.path_join(name);
		if (dir->current_is_dir()) {
			if (p_recursive) {
				children.push_back(full);
			}
		} else if (p_pred == nullptr || p_pred(name)) {
			r_out.push_back(full);
		}
	}
	dir->list_dir_end();
	for (int i = 0; i < children.size(); i++) {
		_list_files(children[i], true, p_pred, r_out);
	}
}

Vector<String> _xml_tags(const String &p_xml, const String &p_tag) {
	Vector<String> out;
	Ref<RegEx> re = RegEx::create_from_string("<" + p_tag + "(?:\\s[^>]*)?>([^<]+)</" + p_tag + ">");
	if (!re.is_valid()) {
		return out;
	}
	TypedArray<RegExMatch> matches = re->search_all(p_xml);
	for (int i = 0; i < matches.size(); i++) {
		Ref<RegExMatch> match = matches[i];
		if (match.is_valid()) {
			out.push_back(match->get_string(1).strip_edges());
		}
	}
	return out;
}

String _first_tag(const String &p_xml, const String &p_tag) {
	Vector<String> found = _xml_tags(p_xml, p_tag);
	return found.is_empty() ? String() : found[0];
}

String _attr(const String &p_chunk, const String &p_name) {
	Ref<RegEx> re = RegEx::create_from_string("\\b" + p_name + "=\"([^\"]*)\"");
	if (!re.is_valid()) {
		return String();
	}
	Ref<RegExMatch> match = re->search(p_chunk);
	return match.is_valid() ? match->get_string(1) : String();
}

String _find_sprite_image(const String &p_sprite_dir, const String &p_root, const Vector<String> &p_frames) {
	Vector<String> images;
	_list_files(p_sprite_dir, true, _is_image_name, images);
	if (images.is_empty()) {
		return String();
	}
	for (int i = 0; i < p_frames.size(); i++) {
		for (int j = 0; j < images.size(); j++) {
			if (images[j].get_file().get_basename() == p_frames[i]) {
				return _relative(p_root, images[j]);
			}
		}
	}
	images.sort();
	return _relative(p_root, images[0]);
}

bool _parse_sprite_yy(const String &p_file, const String &p_root, GmSprite &r_sprite) {
	Variant parsed = _read_json(p_file);
	if (parsed.get_type() != Variant::DICTIONARY) {
		return false;
	}
	Dictionary data = parsed;
	r_sprite.name = _dict_name(data, p_file.get_file().get_basename());
	r_sprite.width = _num(data.get("width", Variant()), 0);
	r_sprite.height = _num(data.get("height", Variant()), 0);
	r_sprite.origin_x = _num(data.get("xorigin", Variant()), 0);
	r_sprite.origin_y = _num(data.get("yorigin", Variant()), 0);
	Vector<String> frames;
	Array raw_frames = _as_array(data.get("frames", Variant()));
	for (int i = 0; i < raw_frames.size(); i++) {
		if (raw_frames[i].get_type() != Variant::DICTIONARY) {
			continue;
		}
		Dictionary frame = raw_frames[i];
		if (frame.has("name") && frame["name"].get_type() != Variant::NIL) {
			frames.push_back(_as_string(frame["name"]));
		}
	}
	r_sprite.image_path = _find_sprite_image(p_file.get_base_dir(), p_root, frames);
	return true;
}

bool _decode_tile_layer(const Dictionary &p_layer, GmTileLayer &r_layer) {
	if (p_layer.get("tiles", Variant()).get_type() != Variant::DICTIONARY) {
		return false;
	}
	Dictionary tiles = p_layer["tiles"];
	Array raw = _as_array(_coalesce(tiles, "TileCompressedData", "TileSerialiseData"));
	if (raw.is_empty()) {
		return false;
	}
	int width = (int)_num(tiles.get("SerialiseWidth", Variant()), 0);
	int height = (int)_num(tiles.get("SerialiseHeight", Variant()), 0);
	Vector<int64_t> flat;
	for (int i = 0; i < raw.size();) {
		bool numeric = raw[i].get_type() == Variant::INT || raw[i].get_type() == Variant::FLOAT;
		double count = numeric ? _num(raw[i], 0) : Math::NaN;
		i++;
		if (!Math::is_finite(count) || count == 0.0) {
			continue;
		}
		if (count < 0.0) {
			double value = i < raw.size() ? _num(raw[i], 0) : 0;
			i++;
			int copies = (int)(-count);
			for (int n = 0; n < copies; n++) {
				flat.push_back((int64_t)value);
			}
		} else {
			int copies = (int)count;
			for (int n = 0; n < copies && i < raw.size(); n++) {
				flat.push_back((int64_t)_num(raw[i], 0));
				i++;
			}
		}
	}
	int span = width > 0 ? width : 1;
	int limit = width > 0 && height > 0 ? width * height : flat.size();
	for (int i = 0; i < flat.size() && i < limit; i++) {
		int32_t bits = (int32_t)flat[i];
		int index = bits & 0x7ffff;
		if (!index) {
			continue;
		}
		GmCell cell;
		cell.x = i % span;
		cell.y = i / span;
		cell.index = index;
		cell.mirror = (bits & 0x10000000) != 0 ? 1 : 0;
		cell.flip = (bits & 0x20000000) != 0 ? 1 : 0;
		r_layer.cells.push_back(cell);
	}
	if (r_layer.cells.is_empty()) {
		return false;
	}
	r_layer.name = _as_string(p_layer.get("name", Variant()));
	if (r_layer.name.is_empty()) {
		r_layer.name = "Tiles";
	}
	r_layer.tileset = _ref_name(p_layer.get("tilesetId", Variant()));
	r_layer.grid_x = _num(p_layer.get("gridX", Variant()), 0);
	r_layer.grid_y = _num(p_layer.get("gridY", Variant()), 0);
	r_layer.x = _num(p_layer.get("x", Variant()), 0);
	r_layer.y = _num(p_layer.get("y", Variant()), 0);
	return true;
}

void _visit_layer(const Variant &p_layer, const HashMap<String, String> &p_object_sprite, GmRoom &r_room, Vector<String> &r_warnings) {
	if (p_layer.get_type() != Variant::DICTIONARY) {
		return;
	}
	Dictionary layer = p_layer;
	Array instances = _as_array(layer.get("instances", Variant()));
	for (int i = 0; i < instances.size(); i++) {
		if (instances[i].get_type() != Variant::DICTIONARY) {
			continue;
		}
		Dictionary inst = instances[i];
		String object_name = _ref_name(inst.get("objectId", Variant()));
		GmInst out;
		out.name = object_name.is_empty() ? _as_string(inst.get("name", Variant())) : object_name;
		if (out.name.is_empty()) {
			out.name = "instance";
		}
		out.x = _num(inst.get("x", Variant()), 0);
		out.y = _num(inst.get("y", Variant()), 0);
		out.scale_x = _num(inst.get("scaleX", Variant()), 1);
		out.scale_y = _num(inst.get("scaleY", Variant()), 1);
		out.rotation = _num(inst.get("rotation", Variant()), 0);
		if (!object_name.is_empty()) {
			const String *sprite = p_object_sprite.getptr(object_name);
			if (sprite) {
				out.sprite = *sprite;
			}
		}
		r_room.instances.push_back(out);
	}
	Array assets = _as_array(layer.get("assets", Variant()));
	for (int i = 0; i < assets.size(); i++) {
		if (assets[i].get_type() != Variant::DICTIONARY) {
			continue;
		}
		Dictionary asset = assets[i];
		String sprite = _ref_name(asset.get("spriteId", Variant()));
		GmInst out;
		out.name = sprite.is_empty() ? _as_string(asset.get("name", Variant())) : sprite;
		if (out.name.is_empty()) {
			out.name = "asset";
		}
		out.x = _num(asset.get("x", Variant()), 0);
		out.y = _num(asset.get("y", Variant()), 0);
		out.scale_x = _coalesce_num(asset, "scaleX", "xscale", 1);
		out.scale_y = _coalesce_num(asset, "scaleY", "yscale", 1);
		out.rotation = _num(asset.get("rotation", Variant()), 0);
		out.sprite = sprite;
		r_room.instances.push_back(out);
	}
	GmTileLayer decoded;
	if (_decode_tile_layer(layer, decoded)) {
		r_room.tile_layers.push_back(decoded);
	} else if (_as_string(layer.get("resourceType", Variant())) == "GMRTileLayer") {
		String layer_name = _as_string(layer.get("name", Variant()));
		r_warnings.push_back(r_room.name + ": tile layer \"" + layer_name + "\" was not converted.");
	}
	Array children = _as_array(layer.get("layers", Variant()));
	for (int i = 0; i < children.size(); i++) {
		_visit_layer(children[i], p_object_sprite, r_room, r_warnings);
	}
}

bool _parse_room_yy(const String &p_file, const HashMap<String, String> &p_object_sprite, GmRoom &r_room, Vector<String> &r_warnings) {
	Variant parsed = _read_json(p_file);
	if (parsed.get_type() != Variant::DICTIONARY) {
		r_warnings.push_back("Could not read room " + p_file.get_file());
		return false;
	}
	Dictionary data = parsed;
	Dictionary settings;
	if (data.get("roomSettings", Variant()).get_type() == Variant::DICTIONARY) {
		settings = data["roomSettings"];
	}
	r_room.name = _dict_name(data, p_file.get_file().get_basename());
	r_room.width = _coalesce_num(settings, "Width", "width", 1024);
	r_room.height = _coalesce_num(settings, "Height", "height", 768);
	Array layers = _as_array(data.get("layers", Variant()));
	for (int i = 0; i < layers.size(); i++) {
		_visit_layer(layers[i], p_object_sprite, r_room, r_warnings);
	}
	return true;
}

bool _parse_tileset_yy(const String &p_file, GmTileset &r_tileset) {
	Variant parsed = _read_json(p_file);
	if (parsed.get_type() != Variant::DICTIONARY) {
		return false;
	}
	Dictionary data = parsed;
	r_tileset.name = _dict_name(data, p_file.get_file().get_basename());
	r_tileset.tile_w = _num(data.get("tileWidth", Variant()), 16);
	r_tileset.tile_h = _num(data.get("tileHeight", Variant()), 16);
	r_tileset.columns = _coalesce_num(data, "out_columns", "tileColumns", 0);
	r_tileset.sprite = _ref_name(data.get("spriteId", Variant()));
	return true;
}

bool _find_sound(const String &p_file, const String &p_root, GmSound &r_sound) {
	Variant parsed = _read_json(p_file);
	String fallback = p_file.get_file().get_basename();
	if (parsed.get_type() == Variant::DICTIONARY) {
		r_sound.name = _dict_name(parsed, fallback);
	} else {
		r_sound.name = fallback;
	}
	String folder = p_file.get_base_dir();
	Ref<DirAccess> dir = DirAccess::open(folder);
	if (dir.is_null()) {
		return false;
	}
	String found;
	dir->list_dir_begin();
	for (String name = dir->get_next(); !name.is_empty(); name = dir->get_next()) {
		if (!dir->current_is_dir() && _is_audio_name(name)) {
			found = folder.path_join(name);
			break;
		}
	}
	dir->list_dir_end();
	if (found.is_empty()) {
		return false;
	}
	r_sound.path = _relative(p_root, found);
	return true;
}

void _parse_yyp(GmProject &r_project, const String &p_yyp) {
	Variant parsed = _read_json(p_yyp);
	String fallback = p_yyp.get_file().get_basename();
	if (parsed.get_type() != Variant::DICTIONARY) {
		r_project.title = fallback;
		r_project.format = "yyp";
		r_project.warnings.push_back("Project file is not JSON.");
		return;
	}
	Dictionary project = parsed;
	r_project.title = _dict_name(project, fallback);
	r_project.format = "yyp";
	r_project.version = _as_string(project.get("resourceVersion", Variant()));
	HashMap<String, String> object_sprite;
	Vector<String> room_paths;
	Array resources = _as_array(project.get("resources", Variant()));
	for (int i = 0; i < resources.size(); i++) {
		String rel = _resource_path(resources[i]);
		if (rel.is_empty()) {
			continue;
		}
		String abs = _join(r_project.root, rel);
		String lower = rel.to_lower();
		bool sprites = lower.contains("/sprites/") || lower.begins_with("sprites/");
		bool objects = lower.contains("/objects/") || lower.begins_with("objects/");
		bool sounds = lower.contains("/sounds/") || lower.begins_with("sounds/");
		bool tilesets = lower.contains("/tilesets/") || lower.begins_with("tilesets/");
		bool rooms = lower.contains("/rooms/") || lower.begins_with("rooms/");
		if (sprites) {
			GmSprite sprite;
			if (_parse_sprite_yy(abs, r_project.root, sprite)) {
				r_project.sprites.push_back(sprite);
			}
		} else if (objects) {
			Variant obj_parsed = _read_json(abs);
			if (obj_parsed.get_type() == Variant::DICTIONARY) {
				Dictionary obj = obj_parsed;
				String name = _dict_name(obj, abs.get_file().get_basename());
				String sprite_name = _ref_name(obj.get("spriteId", Variant()));
				if (!sprite_name.is_empty()) {
					object_sprite.insert(name, sprite_name);
				}
			}
		} else if (sounds) {
			GmSound sound;
			if (_find_sound(abs, r_project.root, sound)) {
				r_project.sounds.push_back(sound);
			}
		} else if (tilesets) {
			GmTileset tileset;
			if (_parse_tileset_yy(abs, tileset)) {
				r_project.tilesets.insert(tileset.name, tileset);
			}
		} else if (rooms) {
			room_paths.push_back(rel);
		}
	}
	Vector<String> ordered;
	HashSet<String> seen;
	Array order_nodes = _as_array(project.get("RoomOrderNodes", Variant()));
	for (int i = 0; i < order_nodes.size(); i++) {
		if (order_nodes[i].get_type() != Variant::DICTIONARY) {
			continue;
		}
		Dictionary node = order_nodes[i];
		if (node.get("roomId", Variant()).get_type() != Variant::DICTIONARY) {
			continue;
		}
		Dictionary room_id = node["roomId"];
		if (room_id.get("path", Variant()).get_type() != Variant::STRING) {
			continue;
		}
		String rel = String(room_id["path"]).replace("\\", "/");
		if (rel.is_empty() || seen.has(rel)) {
			continue;
		}
		ordered.push_back(rel);
		seen.insert(rel);
	}
	for (int i = 0; i < room_paths.size(); i++) {
		if (!seen.has(room_paths[i])) {
			ordered.push_back(room_paths[i]);
			seen.insert(room_paths[i]);
		}
	}
	for (int i = 0; i < ordered.size(); i++) {
		GmRoom room;
		if (_parse_room_yy(_join(r_project.root, ordered[i]), object_sprite, room, r_project.warnings)) {
			r_project.rooms.push_back(room);
		}
	}
	if (r_project.rooms.is_empty()) {
		r_project.warnings.push_back("No rooms were found in the .yyp project.");
	}
}

bool _parse_gmx_sprite(const String &p_file, const String &p_root, GmSprite &r_sprite) {
	String text = _read_text(p_file);
	if (text.is_empty()) {
		return false;
	}
	r_sprite.name = p_file.get_file().get_basename().trim_suffix(".sprite");
	if (r_sprite.name.ends_with(".sprite")) {
		r_sprite.name = r_sprite.name.substr(0, r_sprite.name.length() - 7);
	}
	String file_name = p_file.get_file();
	if (file_name.to_lower().ends_with(".sprite.gmx")) {
		r_sprite.name = file_name.substr(0, file_name.length() - String(".sprite.gmx").length());
	}
	r_sprite.width = _num(_first_tag(text, "width"), 0);
	r_sprite.height = _num(_first_tag(text, "height"), 0);
	r_sprite.origin_x = _num(_first_tag(text, "xorigin"), 0);
	r_sprite.origin_y = _num(_first_tag(text, "yorigin"), 0);
	Vector<String> frames = _xml_tags(text, "frame");
	if (!frames.is_empty()) {
		String rel = frames[0].replace("\\", "/");
		String abs = _join(p_root, rel);
		String alt = _join(p_file.get_base_dir(), rel);
		if (FileAccess::exists(abs)) {
			r_sprite.image_path = _relative(p_root, abs);
		} else if (FileAccess::exists(alt)) {
			r_sprite.image_path = _relative(p_root, alt);
		}
	}
	return true;
}

void _parse_gmx(GmProject &r_project, const String &p_gmx) {
	String xml = _read_text(p_gmx);
	String file_name = p_gmx.get_file();
	String title = file_name;
	Ref<RegEx> project_suffix = RegEx::create_from_string("(?i)\\.project\\.gmx$");
	Ref<RegEx> gmx_suffix = RegEx::create_from_string("(?i)\\.gmx$");
	if (project_suffix.is_valid()) {
		title = project_suffix->sub(title, "", false);
	}
	if (gmx_suffix.is_valid()) {
		title = gmx_suffix->sub(title, "", false);
	}
	r_project.title = title;
	r_project.format = "gmx";
	HashMap<String, String> object_sprite;
	Vector<String> sprites = _xml_tags(xml, "sprite");
	for (int i = 0; i < sprites.size(); i++) {
		String rel = sprites[i].replace("\\", "/") + ".sprite.gmx";
		GmSprite sprite;
		if (_parse_gmx_sprite(_join(r_project.root, rel), r_project.root, sprite)) {
			r_project.sprites.push_back(sprite);
		}
	}
	Vector<String> objects = _xml_tags(xml, "object");
	for (int i = 0; i < objects.size(); i++) {
		String rel = objects[i].replace("\\", "/") + ".object.gmx";
		String file = _join(r_project.root, rel);
		String text = _read_text(file);
		if (text.is_empty()) {
			continue;
		}
		String name = file.get_file();
		if (name.to_lower().ends_with(".object.gmx")) {
			name = name.substr(0, name.length() - String(".object.gmx").length());
		}
		String sprite_name = _first_tag(text, "spriteName");
		if (!sprite_name.is_empty() && sprite_name != "<undefined>") {
			object_sprite.insert(name, sprite_name);
		}
	}
	Vector<String> sounds = _xml_tags(xml, "sound");
	for (int i = 0; i < sounds.size(); i++) {
		String rel = sounds[i].replace("\\", "/") + ".sound.gmx";
		String file = _join(r_project.root, rel);
		String text = _read_text(file);
		String data = _first_tag(text, "data");
		if (data.is_empty()) {
			continue;
		}
		String abs = _join(file.get_base_dir(), data.replace("\\", "/"));
		if (!FileAccess::exists(abs)) {
			continue;
		}
		GmSound sound;
		String sound_name = file.get_file();
		if (sound_name.to_lower().ends_with(".sound.gmx")) {
			sound_name = sound_name.substr(0, sound_name.length() - String(".sound.gmx").length());
		}
		sound.name = sound_name;
		sound.path = _relative(r_project.root, abs);
		r_project.sounds.push_back(sound);
	}
	Vector<String> rooms = _xml_tags(xml, "room");
	for (int i = 0; i < rooms.size(); i++) {
		String rel = rooms[i].replace("\\", "/") + ".room.gmx";
		String file = _join(r_project.root, rel);
		String text = _read_text(file);
		if (text.is_empty()) {
			r_project.warnings.push_back("Missing room " + rooms[i]);
			continue;
		}
		GmRoom room;
		String room_name = file.get_file();
		if (room_name.to_lower().ends_with(".room.gmx")) {
			room_name = room_name.substr(0, room_name.length() - String(".room.gmx").length());
		}
		room.name = room_name;
		room.width = _num(_first_tag(text, "width"), 1024);
		room.height = _num(_first_tag(text, "height"), 768);
		Ref<RegEx> re = RegEx::create_from_string("<instance\\b([^>]*)/?>");
		if (re.is_valid()) {
			int offset = 0;
			while (true) {
				Ref<RegExMatch> match = re->search(text, offset);
				if (match.is_null()) {
					break;
				}
				String chunk = match->get_string(1);
				String object_name = _attr(chunk, "objName");
				GmInst inst;
				inst.name = _attr(chunk, "name");
				if (inst.name.is_empty()) {
					inst.name = object_name.is_empty() ? String("instance") : object_name;
				}
				inst.x = _num(_attr(chunk, "x"), 0);
				inst.y = _num(_attr(chunk, "y"), 0);
				inst.scale_x = _num(_attr(chunk, "scaleX"), 1);
				inst.scale_y = _num(_attr(chunk, "scaleY"), 1);
				inst.rotation = _num(_attr(chunk, "rotation"), 0);
				if (!object_name.is_empty()) {
					const String *sprite = object_sprite.getptr(object_name);
					if (sprite) {
						inst.sprite = *sprite;
					}
				}
				room.instances.push_back(inst);
				int next = match->get_end(0);
				if (next <= offset) {
					break;
				}
				offset = next;
			}
		}
		r_project.rooms.push_back(room);
	}
	if (r_project.rooms.is_empty()) {
		r_project.warnings.push_back("No rooms were found in the .gmx project.");
	}
}

String _first_project_file(const String &p_dir, bool p_yyp) {
	Ref<DirAccess> dir = DirAccess::open(p_dir);
	if (dir.is_null()) {
		return String();
	}
	dir->list_dir_begin();
	for (String name = dir->get_next(); !name.is_empty(); name = dir->get_next()) {
		if (dir->current_is_dir()) {
			continue;
		}
		bool yyp = name.to_lower().ends_with(".yyp");
		bool gmx = _is_project_file(name) && name.to_lower().ends_with(".gmx");
		if ((p_yyp && yyp) || (!p_yyp && gmx)) {
			dir->list_dir_end();
			return p_dir.path_join(name);
		}
	}
	dir->list_dir_end();
	return String();
}

void _parse_project(GmProject &r_project) {
	String yyp = _first_project_file(r_project.root, true);
	if (!yyp.is_empty()) {
		_parse_yyp(r_project, yyp);
		return;
	}
	String gmx = _first_project_file(r_project.root, false);
	if (!gmx.is_empty()) {
		_parse_gmx(r_project, gmx);
		return;
	}
	r_project.title = r_project.root.get_file();
	r_project.format = "unknown";
	r_project.warnings.push_back("No .yyp or .gmx project file found.");
}

String _emit_room(const GmRoom &p_room, const HashMap<String, SpriteRes> &p_sprites, bool p_movable, bool p_tiled) {
	Vector<String> ext;
	HashMap<String, String> ids;
	int n = 1;
	if (p_movable) {
		ext.push_back("[ext_resource type=\"Script\" path=\"res://scripts/Move.gd\" id=\"move_script\"]");
	}
	if (p_tiled) {
		ext.push_back("[ext_resource type=\"Script\" path=\"res://scripts/GmTiles.gd\" id=\"gm_tiles\"]");
	}
	for (int i = 0; i < p_room.instances.size(); i++) {
		const GmInst &inst = p_room.instances[i];
		if (inst.sprite.is_empty() || ids.has(inst.sprite) || !p_sprites.has(inst.sprite)) {
			continue;
		}
		String id = itos(n) + "_tex";
		n++;
		ids.insert(inst.sprite, id);
		ext.push_back("[ext_resource type=\"Texture2D\" path=\"" + p_sprites[inst.sprite].res + "\" id=\"" + id + "\"]");
	}
	String out = "[gd_scene load_steps=" + itos(ext.size() + 1) + " format=3]\n\n";
	if (!ext.is_empty()) {
		for (int i = 0; i < ext.size(); i++) {
			if (i) {
				out += "\n";
			}
			out += ext[i];
		}
		out += "\n\n";
	}
	out += "[node name=\"" + _escape(_sanitize_node(p_room.name)) + "\" type=\"Node2D\"]\n";
	if (p_movable) {
		out += "script = ExtResource(\"move_script\")\n";
	}
	out += "\n";
	out += "[node name=\"Camera2D\" type=\"Camera2D\" parent=\".\"]\n";
	out += "position = Vector2(" + _fmt(p_room.width / 2.0) + ", " + _fmt(p_room.height / 2.0) + ")\n\n";
	if (p_tiled) {
		out += "[node name=\"Tiles\" type=\"Node2D\" parent=\".\"]\nscript = ExtResource(\"gm_tiles\")\n\n";
	}
	HashSet<String> used;
	for (int i = 0; i < p_room.instances.size(); i++) {
		const GmInst &inst = p_room.instances[i];
		String node_name = _sanitize_node(inst.name);
		if (used.has(node_name)) {
			int suffix = 2;
			while (used.has(node_name + "_" + itos(suffix))) {
				suffix++;
			}
			node_name = node_name + "_" + itos(suffix);
		}
		used.insert(node_name);
		const SpriteRes *sprite = inst.sprite.is_empty() ? nullptr : p_sprites.getptr(inst.sprite);
		String type = sprite ? "Sprite2D" : "Node2D";
		out += "[node name=\"" + _escape(node_name) + "\" type=\"" + type + "\" parent=\".\"]\n";
		out += "position = Vector2(" + _fmt(inst.x) + ", " + _fmt(inst.y) + ")\n";
		if (inst.scale_x != 1.0 || inst.scale_y != 1.0) {
			out += "scale = Vector2(" + _fmt(inst.scale_x) + ", " + _fmt(inst.scale_y) + ")\n";
		}
		if (inst.rotation) {
			out += "rotation = " + _fmt((-inst.rotation * Math::PI) / 180.0) + "\n";
		}
		if (sprite && ids.has(inst.sprite)) {
			out += "texture = ExtResource(\"" + ids[inst.sprite] + "\")\n";
			if (sprite->width || sprite->height) {
				double ox = sprite->width / 2.0 - sprite->origin_x;
				double oy = sprite->height / 2.0 - sprite->origin_y;
				if (ox || oy) {
					out += "offset = Vector2(" + _fmt(ox) + ", " + _fmt(oy) + ")\n";
				}
			}
		}
		out += "\n";
	}
	return out;
}

int _choose_play_room(const Vector<GmRoom> &p_rooms, const HashMap<String, SpriteRes> &p_sprites) {
	int best = 0;
	int best_score = -1;
	for (int i = 0; i < p_rooms.size(); i++) {
		int score = 0;
		for (int j = 0; j < p_rooms[i].instances.size(); j++) {
			const String &sprite_name = p_rooms[i].instances[j].sprite;
			const SpriteRes *sprite = sprite_name.is_empty() ? nullptr : p_sprites.getptr(sprite_name);
			if (!sprite) {
				continue;
			}
			if ((sprite->width) * (sprite->height) >= 32.0 * 32.0) {
				score++;
			}
		}
		int tiles = 0;
		for (int j = 0; j < p_rooms[i].tile_layers.size(); j++) {
			tiles += p_rooms[i].tile_layers[j].cells.size();
		}
		score += MIN(tiles / 8, 40);
		if (score > best_score) {
			best = i;
			best_score = score;
		}
	}
	return best;
}

bool _room_has_sprite(const GmRoom &p_room, const HashMap<String, SpriteRes> &p_sprites) {
	for (int i = 0; i < p_room.instances.size(); i++) {
		if (!p_room.instances[i].sprite.is_empty() && p_sprites.has(p_room.instances[i].sprite)) {
			return true;
		}
	}
	return false;
}

Error _write_project(GmProject &p_project, const String &p_dest, String &r_error) {
	HashMap<String, SpriteRes> sprite_res;
	for (int i = 0; i < p_project.sprites.size(); i++) {
		const GmSprite &sprite = p_project.sprites[i];
		if (sprite.image_path.is_empty()) {
			continue;
		}
		String src = _join(p_project.root, sprite.image_path);
		if (!FileAccess::exists(src)) {
			continue;
		}
		String ext = src.get_extension().to_lower();
		String dest_rel = String("assets/sprites/") + _sanitize_file(sprite.name) + (ext.is_empty() ? String() : String(".") + ext);
		Error err = _copy_file(src, p_dest.path_join(dest_rel));
		if (err != OK) {
			r_error = TTR("Could not copy a GameMaker sprite.");
			return err;
		}
		SpriteRes res;
		res.res = "res://" + dest_rel;
		res.width = sprite.width;
		res.height = sprite.height;
		res.origin_x = sprite.origin_x;
		res.origin_y = sprite.origin_y;
		sprite_res.insert(sprite.name, res);
	}
	for (int i = 0; i < p_project.sounds.size(); i++) {
		String src = _join(p_project.root, p_project.sounds[i].path);
		if (!FileAccess::exists(src)) {
			continue;
		}
		String ext = src.get_extension().to_lower();
		String dest_rel = String("assets/audio/") + _sanitize_file(p_project.sounds[i].name) + (ext.is_empty() ? String() : String(".") + ext);
		Error err = _copy_file(src, p_dest.path_join(dest_rel));
		if (err != OK) {
			r_error = TTR("Could not copy a GameMaker sound.");
			return err;
		}
	}
	Vector<GmRoom> rooms = p_project.rooms;
	if (rooms.is_empty()) {
		GmRoom main;
		main.name = "Main";
		main.width = 1280;
		main.height = 720;
		rooms.push_back(main);
	}
	Dictionary tile_doc;
	for (int i = 0; i < rooms.size(); i++) {
		Array layers;
		for (int j = 0; j < rooms[i].tile_layers.size(); j++) {
			const GmTileLayer &layer = rooms[i].tile_layers[j];
			const GmTileset *tileset = p_project.tilesets.getptr(layer.tileset);
			if (!tileset) {
				continue;
			}
			const SpriteRes *sprite = sprite_res.getptr(tileset->sprite);
			if (!sprite) {
				continue;
			}
			double tile_w = tileset->tile_w != 0.0 ? tileset->tile_w : 16.0;
			double tile_h = tileset->tile_h != 0.0 ? tileset->tile_h : 16.0;
			double columns = tileset->columns;
			if (columns == 0.0) {
				double divisor = tile_w > 0.0 ? tile_w : 1.0;
				double width = sprite->width != 0.0 ? sprite->width : tile_w;
				columns = Math::floor(width / divisor);
				if (columns < 1.0) {
					columns = 1.0;
				}
			}
			Dictionary entry;
			entry["name"] = layer.name;
			entry["path"] = sprite->res;
			Array tile;
			tile.push_back(_jnum(tile_w));
			tile.push_back(_jnum(tile_h));
			entry["tile"] = tile;
			Array grid;
			grid.push_back(_jnum(layer.grid_x != 0.0 ? layer.grid_x : tile_w));
			grid.push_back(_jnum(layer.grid_y != 0.0 ? layer.grid_y : tile_h));
			entry["grid"] = grid;
			Array origin;
			origin.push_back(_jnum(layer.x));
			origin.push_back(_jnum(layer.y));
			entry["origin"] = origin;
			entry["columns"] = _jnum(columns);
			Array cells;
			for (int c = 0; c < layer.cells.size(); c++) {
				Array cell;
				cell.push_back(layer.cells[c].x);
				cell.push_back(layer.cells[c].y);
				cell.push_back(layer.cells[c].index);
				cell.push_back(layer.cells[c].mirror);
				cell.push_back(layer.cells[c].flip);
				cells.push_back(cell);
			}
			entry["cells"] = cells;
			layers.push_back(entry);
		}
		if (!layers.is_empty()) {
			tile_doc[_sanitize_node(rooms[i].name)] = layers;
		}
	}
	bool has_tiles = !tile_doc.is_empty();
	if (has_tiles) {
		Error err = _write_text(p_dest.path_join("data/gm_tiles.json"), JSON::stringify(tile_doc, "", false) + "\n");
		if (err != OK) {
			r_error = TTR("Could not write GameMaker tile data.");
			return err;
		}
		err = _write_text(p_dest.path_join("scripts/GmTiles.gd"), String::utf8(GM_TILES_SCRIPT));
		if (err != OK) {
			r_error = TTR("Could not write the GameMaker tile script.");
			return err;
		}
	}
	int play_index = _choose_play_room(rooms, sprite_res);
	String main_scene = "res://scenes/" + _sanitize_file(rooms[play_index].name) + ".tscn";
	bool can_move = false;
	for (int i = 0; i < rooms.size(); i++) {
		if (_room_has_sprite(rooms[i], sprite_res)) {
			can_move = true;
			break;
		}
	}
	if (can_move) {
		Error err = _write_text(p_dest.path_join("scripts/Move.gd"), String::utf8(GM_MOVE_SCRIPT));
		if (err != OK) {
			r_error = TTR("Could not write the GameMaker movement script.");
			return err;
		}
	}
	for (int i = 0; i < rooms.size(); i++) {
		bool movable = can_move && _room_has_sprite(rooms[i], sprite_res);
		bool tiled = has_tiles && tile_doc.has(_sanitize_node(rooms[i].name));
		Error err = _write_text(p_dest.path_join("scenes/" + _sanitize_file(rooms[i].name) + ".tscn"), _emit_room(rooms[i], sprite_res, movable, tiled));
		if (err != OK) {
			r_error = TTR("Could not write a GameMaker room.");
			return err;
		}
	}
	double view_w = rooms[play_index].width != 0.0 ? rooms[play_index].width : 1280.0;
	double view_h = rooms[play_index].height != 0.0 ? rooms[play_index].height : 720.0;
	int view_wi = MAX(1, (int)Math::round(view_w));
	int view_hi = MAX(1, (int)Math::round(view_h));
	String version_bit = p_project.version.is_empty() ? String() : String(" ") + p_project.version;
	String project_text = String("; Engine configuration file — Blazium / Godot 4 compatible\n") +
			"; Generated by EverythingToBlazium from GameMaker project \"" + p_project.title + "\"\n" +
			"; " + p_project.format + version_bit + "\n\n" +
			"config_version=5\n\n[application]\n\n" +
			"config/name=\"" + _escape(p_project.title) + "\"\n" +
			"config/description=\"Converted from GameMaker by EverythingToBlazium\"\n" +
			"run/main_scene=\"" + main_scene + "\"\n" +
			"config/features=PackedStringArray(\"4.3\", \"Forward Plus\")\n" +
			"config/icon=\"res://icon.svg\"\n\n[display]\n\n" +
			"window/size/viewport_width=" + itos(view_wi) + "\n" +
			"window/size/viewport_height=" + itos(view_hi) + "\n\n[rendering]\n\n" +
			"renderer/rendering_method=\"forward_plus\"\n";
	Error err = _write_text(p_dest.path_join("project.godot"), project_text);
	if (err != OK) {
		r_error = TTR("Could not write project.godot.");
		return err;
	}
	err = _write_text(p_dest.path_join("icon.svg"), _icon());
	if (err != OK) {
		r_error = TTR("Could not write the GameMaker icon.");
		return err;
	}
	Dictionary manifest;
	manifest["title"] = p_project.title;
	manifest["format"] = p_project.format;
	manifest["version"] = p_project.version;
	Array manifest_rooms;
	for (int i = 0; i < p_project.rooms.size(); i++) {
		Dictionary room;
		room["name"] = p_project.rooms[i].name;
		room["width"] = _jnum(p_project.rooms[i].width);
		room["height"] = _jnum(p_project.rooms[i].height);
		room["instances"] = p_project.rooms[i].instances.size();
		manifest_rooms.push_back(room);
	}
	manifest["rooms"] = manifest_rooms;
	Array manifest_sprites;
	for (int i = 0; i < p_project.sprites.size(); i++) {
		manifest_sprites.push_back(p_project.sprites[i].name);
	}
	manifest["sprites"] = manifest_sprites;
	Array manifest_sounds;
	for (int i = 0; i < p_project.sounds.size(); i++) {
		manifest_sounds.push_back(p_project.sounds[i].name);
	}
	manifest["sounds"] = manifest_sounds;
	Array manifest_warnings;
	for (int i = 0; i < p_project.warnings.size(); i++) {
		manifest_warnings.push_back(p_project.warnings[i]);
	}
	manifest["warnings"] = manifest_warnings;
	manifest["source"] = "gamemaker";
	err = _write_text(p_dest.path_join("data/gamemaker_manifest.json"), JSON::stringify(manifest, "  ", false) + "\n");
	if (err != OK) {
		r_error = TTR("Could not write the GameMaker manifest.");
		return err;
	}
	String room_list;
	for (int i = 0; i < rooms.size(); i++) {
		if (i) {
			room_list += ", ";
		}
		room_list += rooms[i].name;
	}
	String warning_block;
	if (!p_project.warnings.is_empty()) {
		warning_block = "## Warnings\n";
		for (int i = 0; i < p_project.warnings.size(); i++) {
			warning_block += "- " + p_project.warnings[i] + "\n";
		}
	}
	String notes = String("# ") + p_project.title + " — GameMaker → Blazium\n\n" +
			"Generated by **EverythingToBlazium**.\n\n" +
			"## Source\n" +
			"- Format: " + p_project.format + version_bit + "\n" +
			"- Rooms: " + room_list + "\n" +
			"- Sprites copied: " + itos(sprite_res.size()) + "\n" +
			"- Sounds copied: " + itos(p_project.sounds.size()) + "\n\n" +
			"## How to open\n" +
			"1. Open this folder in **Blazium** (or Godot 4.x).\n" +
			"2. Run `" + main_scene.trim_prefix("res://") + "`.\n\n" +
			"## What was mapped\n" +
			"- Rooms → `scenes/*.tscn` (Node2D)\n" +
			"- Object instances and room asset sprites → Sprite2D\n" +
			"- Tile layers → TileMapLayer, including mirror and flip\n" +
			"- GameMaker Y-down coordinates are kept (Godot 2D is Y-down)\n" +
			"- `image_angle` is converted to a clockwise Godot rotation\n" +
			"- Sounds → `assets/audio/`\n\n" +
			"## Limitations\n" +
			"- GML, timelines, paths, and physics are not executed.\n" +
			"- Only the first sprite frame is copied.\n" +
			"- GameMaker Studio 1 support reads `.gmx` rooms, objects, and sprite frames.\n\n" +
			warning_block;
	return _write_text(p_dest.path_join("CONVERT.md"), notes);
}

bool _zip_name_ok(const String &p_name) {
	String name = p_name.replace("\\", "/");
	if (name.begins_with("/") || name.contains(":")) {
		return false;
	}
	Vector<String> parts = name.split("/", false);
	for (int i = 0; i < parts.size(); i++) {
		if (parts[i] == "..") {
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
		r_error = TTR("Could not open the GameMaker project zip.");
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
				r_error = TTR("The GameMaker zip contains an unsafe path.");
				return ERR_FILE_CORRUPT;
			}
			String target = p_dest.path_join(name);
			if (name.ends_with("/")) {
				DirAccess::make_dir_recursive_absolute(target);
			} else if (info.uncompressed_size > 512 * 1024 * 1024) {
				unzClose(pkg);
				r_error = TTR("A file in the GameMaker zip is too large.");
				return ERR_FILE_CORRUPT;
			} else {
				PackedByteArray data;
				data.resize(info.uncompressed_size);
				unzOpenCurrentFile(pkg);
				int got = info.uncompressed_size == 0 ? 0 : unzReadCurrentFile(pkg, data.ptrw(), data.size());
				unzCloseCurrentFile(pkg);
				if (got < 0) {
					unzClose(pkg);
					r_error = TTR("Could not read a file from the GameMaker zip.");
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

bool _inside(const String &p_path, const String &p_ceiling) {
	if (p_ceiling.is_empty()) {
		return true;
	}
	String ceiling = p_ceiling.simplify_path();
	String path = p_path.simplify_path();
	return path == ceiling || path.begins_with(ceiling + "/");
}

bool _is_root(const String &p_dir) {
	return !_first_project_file(p_dir, true).is_empty() || !_first_project_file(p_dir, false).is_empty();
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

void _walk_down(const String &p_dir, int p_depth, String &r_found) {
	if (p_depth > 4) {
		return;
	}
	if (_is_root(p_dir)) {
		r_found = p_dir;
	}
	if (p_depth == 4) {
		return;
	}
	Ref<DirAccess> dir = DirAccess::open(p_dir);
	if (dir.is_null()) {
		return;
	}
	Vector<String> children;
	dir->list_dir_begin();
	for (String name = dir->get_next(); !name.is_empty(); name = dir->get_next()) {
		if (name.begins_with(".") || name == "node_modules" || !dir->current_is_dir()) {
			continue;
		}
		children.push_back(p_dir.path_join(name));
	}
	dir->list_dir_end();
	for (int i = 0; i < children.size(); i++) {
		_walk_down(children[i], p_depth + 1, r_found);
	}
}

String _find_root(const String &p_path, const String &p_ceiling) {
	String start = p_path;
	if (FileAccess::exists(p_path) && !DirAccess::dir_exists_absolute(p_path)) {
		start = p_path.get_base_dir();
	}
	String current = start;
	for (int i = 0; i < 8; i++) {
		if (_is_root(current)) {
			return current;
		}
		String parent = current.get_base_dir();
		if (parent == current || !_inside(parent, p_ceiling)) {
			break;
		}
		current = parent;
	}
	if (!DirAccess::dir_exists_absolute(start)) {
		return String();
	}
	String unique = _unique_child(start);
	if (!unique.is_empty()) {
		return unique;
	}
	String found;
	_walk_down(start, 0, found);
	return found;
}

String _unwrap_single_dir(const String &p_dir) {
	Ref<DirAccess> dir = DirAccess::open(p_dir);
	if (dir.is_null()) {
		return p_dir;
	}
	String only;
	int count = 0;
	dir->list_dir_begin();
	for (String name = dir->get_next(); !name.is_empty(); name = dir->get_next()) {
		if (name.begins_with(".")) {
			continue;
		}
		count++;
		if (count > 1 || !dir->current_is_dir()) {
			dir->list_dir_end();
			return p_dir;
		}
		only = p_dir.path_join(name);
	}
	dir->list_dir_end();
	return count == 1 ? only : p_dir;
}

} // namespace

Error convert_gamemaker_project(const String &p_source, const String &p_destination, String &r_error) {
	String source = p_source.strip_edges();
	if (source.is_empty() || (!FileAccess::exists(source) && !DirAccess::dir_exists_absolute(source))) {
		r_error = TTR("GameMaker project was not found.");
		return ERR_FILE_NOT_FOUND;
	}
	Error temp_err = OK;
	Ref<DirAccess> temp;
	String root;
	if (!DirAccess::dir_exists_absolute(source) && source.get_extension().to_lower() == "zip") {
		temp = DirAccess::create_temp("e2b-gamemaker", false, &temp_err);
		if (temp.is_null() || temp_err != OK) {
			r_error = TTR("Could not create a temporary folder for the GameMaker zip.");
			return temp_err == OK ? FAILED : temp_err;
		}
		String extracted = temp->get_current_dir();
		Error err = _extract_zip(source, extracted, r_error);
		if (err != OK) {
			return err;
		}
		root = _find_root(_unwrap_single_dir(extracted), extracted);
		if (root.is_empty()) {
			r_error = TTR("ZIP has no GameMaker project.");
			return ERR_FILE_UNRECOGNIZED;
		}
	} else {
		root = _find_root(source, String());
		if (root.is_empty()) {
			r_error = TTR("Not a GameMaker project (no .yyp or .gmx).");
			return ERR_FILE_UNRECOGNIZED;
		}
	}
	GmProject project;
	project.root = root;
	_parse_project(project);
	Error err = _write_project(project, p_destination, r_error);
	if (err != OK) {
		return err;
	}
	if (!FileAccess::exists(p_destination.path_join("project.godot"))) {
		r_error = TTR("GameMaker import finished without writing project.godot.");
		return FAILED;
	}
	return OK;
}
