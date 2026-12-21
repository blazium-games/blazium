/**************************************************************************/
/*  unity_convert.cpp                                                     */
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
/* Unity and the Unity logo are registered trademarks of Unity            */
/* Technologies or its subsidiaries. Blazium is not affiliated with,      */
/* sponsored by, or endorsed by Unity Technologies or its affiliates.     */
/**************************************************************************/

#include "unity_convert.h"

#include "core/crypto/crypto_core.h"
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

#include "unity_templates.inc"

const char *WHITE_PNG_B64 = "iVBORw0KGgoAAAANSUhEUgAAAEAAAABACAYAAACqaXHeAAAAYElEQVR42u3QAQ0AAAwCIPuX1hzfIQLpcxEgQIAAAQIECBAgQIAAAQIECBAgQIAAAQIECBAgQIAAAQIECBAgQIAAAQIECBAgQIAAAQIECBAgQIAAAQIECBAgQIAAAQIECBAgQIAAAQIECBAgQIAAAQLuG0bQw7Ko2TvAAAAAAElFTkSuQmCC";

struct Vec3 {
	double x = 0;
	double y = 0;
	double z = 0;
};

struct UColor {
	double r = 1;
	double g = 1;
	double b = 1;
	double a = 1;
	bool ok = false;
};

struct UBox {
	double w = 0;
	double h = 0;
	double ox = 0;
	double oy = 0;
};

struct Rect4 {
	double x = 0;
	double y = 0;
	double w = 0;
	double h = 0;
};

struct TileCell {
	int x = 0;
	int y = 0;
	String guid;
	double sx = 0;
	double sy = 0;
	double sw = 0;
	double sh = 0;
	double ppu = 100;
	bool solid = false;
};

struct Tilemap {
	Vector<TileCell> cells;
	double anchor_x = 0.5;
	double anchor_y = 0.5;
	bool has_cell = false;
	double cell_x = 1;
	double cell_y = 1;
};

struct UNode {
	String name;
	bool active = true;
	String transform_id;
	String parent_id;
	Vec3 position;
	double rotation_z = 0;
	Vec3 scale;
	String sprite_guid;
	UColor color;
	int sorting = 0;
	bool is_camera = false;
	bool is_rect = false;
	bool has_text = false;
	String text;
	bool has_ortho = false;
	double ortho = 0;
	bool has_box = false;
	UBox box;
	bool has_cell = false;
	Vec3 cell_size;
	bool tilemap_solid = false;
	bool has_tilemap = false;
	Tilemap tilemap;
	Vector<String> component_ids;
	bool linked = false;
	Vector<int> children;
};

struct UScene {
	String name;
	String unity_path;
	Vector<UNode> nodes;
	Vector<int> roots;
	int stat_nodes = 0;
	int sprites = 0;
	int prefabs = 0;
	int mesh_hints = 0;
	int tiles = 0;
	Vector<String> warnings;
};

struct SpriteInfo {
	double ppu = 100;
	int width = 0;
	int height = 0;
	HashMap<String, Rect4> rects;
};

struct UDoc {
	String id;
	int class_id = 0;
	bool stripped = false;
	HashMap<String, String> fields;
	String raw;
};

struct ObjRef {
	String guid;
	String file_id = "0";
	bool ok = false;
};

struct UnityProject {
	String root;
	String title;
	String version;
	bool is_2d = true;
	Vector<UScene> scenes;
	Vector<String> texture_guids;
	Vector<String> texture_paths;
	Vector<String> warnings;
	HashMap<String, String> guids;
};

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
	return out.is_empty() ? String("Scene") : out;
}

String _sanitize_node(const String &p_name) {
	String cleaned = p_name.replace("\"", "").strip_edges();
	return cleaned.is_empty() ? String("Node") : cleaned;
}

double _num(const String &p_text, double p_fallback) {
	String text = p_text.strip_edges();
	if (text.is_empty() || !text.is_valid_float()) {
		return p_fallback;
	}
	double n = text.to_float();
	return Math::is_finite(n) ? n : p_fallback;
}

String _read_text(const String &p_path) {
	if (!FileAccess::exists(p_path)) {
		return String();
	}
	String text = FileAccess::get_file_as_string(p_path);
	if (!text.is_empty() && text[0] == 0xfeff) {
		text = text.substr(1);
	}
	return text;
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

Error _write_bytes(const String &p_path, const PackedByteArray &p_bytes) {
	String folder = p_path.get_base_dir();
	Error err = DirAccess::make_dir_recursive_absolute(folder);
	if (err != OK && !DirAccess::dir_exists_absolute(folder)) {
		return err;
	}
	Ref<FileAccess> file = FileAccess::open(p_path, FileAccess::WRITE);
	if (file.is_null()) {
		return ERR_CANT_CREATE;
	}
	if (!p_bytes.is_empty()) {
		file->store_buffer(p_bytes.ptr(), p_bytes.size());
	}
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

Ref<RegEx> _regex(const String &p_pattern) {
	return RegEx::create_from_string(p_pattern);
}

String _first_group(const String &p_text, const String &p_pattern) {
	Ref<RegEx> re = _regex(p_pattern);
	if (!re.is_valid()) {
		return String();
	}
	Ref<RegExMatch> match = re->search(p_text);
	return match.is_valid() ? match->get_string(1) : String();
}

bool _parse_vec(const String &p_text, Vec3 &r_vec) {
	Ref<RegEx> re = _regex("x:\\s*([^,}]+),\\s*y:\\s*([^,}]+),\\s*z:\\s*([^,}]+)");
	if (!re.is_valid()) {
		return false;
	}
	Ref<RegExMatch> match = re->search(p_text);
	if (match.is_null()) {
		return false;
	}
	r_vec.x = _num(match->get_string(1), 0);
	r_vec.y = _num(match->get_string(2), 0);
	r_vec.z = _num(match->get_string(3), 0);
	return true;
}

bool _parse_color(const String &p_text, UColor &r_color) {
	Ref<RegEx> re = _regex("r:\\s*([^,}]+),\\s*g:\\s*([^,}]+),\\s*b:\\s*([^,}]+),\\s*a:\\s*([^,}]+)");
	if (!re.is_valid()) {
		return false;
	}
	Ref<RegExMatch> match = re->search(p_text);
	if (match.is_null()) {
		return false;
	}
	r_color.r = _num(match->get_string(1), 0);
	r_color.g = _num(match->get_string(2), 0);
	r_color.b = _num(match->get_string(3), 0);
	r_color.a = _num(match->get_string(4), 0);
	r_color.ok = true;
	return true;
}

String _file_id(const String &p_text) {
	if (p_text.is_empty()) {
		return "0";
	}
	String found = _first_group(p_text, "fileID:\\s*(-?\\d+)");
	if (!found.is_empty()) {
		return found;
	}
	String trimmed = p_text.strip_edges();
	Ref<RegEx> re = _regex("^-?\\d+$");
	if (re.is_valid() && re->search(trimmed).is_valid()) {
		return trimmed;
	}
	return "0";
}

ObjRef _object_ref(const String &p_text) {
	ObjRef ref;
	if (p_text.is_empty()) {
		return ref;
	}
	String guid = _first_group(p_text, "guid:\\s*([a-fA-F0-9]+)");
	String file_id = _first_group(p_text, "fileID:\\s*(-?\\d+)");
	if (guid.is_empty() && file_id.is_empty()) {
		return ref;
	}
	ref.ok = true;
	ref.guid = guid;
	ref.file_id = file_id.is_empty() ? String("0") : file_id;
	return ref;
}

String _field_line(const String &p_raw, const String &p_field) {
	return _first_group(p_raw, "(?m)^\\s*" + p_field + ":\\s*(.+)$").strip_edges();
}

String _field(const UDoc &p_doc, const String &p_name) {
	const String *value = p_doc.fields.getptr(p_name);
	return value ? *value : String();
}

Vec3 _normalize_scale(Vec3 p_scale) {
	if (p_scale.x == 0) {
		p_scale.x = 1;
	}
	if (p_scale.y == 0) {
		p_scale.y = 1;
	}
	if (p_scale.z == 0) {
		p_scale.z = 1;
	}
	return p_scale;
}

double _euler_z(const UDoc &p_doc) {
	Vec3 hint;
	if (_parse_vec(_field(p_doc, "m_LocalEulerAnglesHint"), hint)) {
		return hint.z;
	}
	return 0;
}

Vector<String> _component_ids(const String &p_raw) {
	Vector<String> ids;
	String block = _first_group(p_raw, "m_Component:\\n([\\s\\S]*?)(?=\\n  m_\\w+:)");
	if (block.is_empty()) {
		block = _first_group(p_raw, "m_Component:\\n((?:  - .*\\n)+)");
	}
	if (block.is_empty()) {
		return ids;
	}
	Ref<RegEx> re = _regex("fileID:\\s*(-?\\d+)");
	if (!re.is_valid()) {
		return ids;
	}
	TypedArray<RegExMatch> matches = re->search_all(block);
	for (int i = 0; i < matches.size(); i++) {
		Ref<RegExMatch> match = matches[i];
		if (match.is_valid()) {
			ids.push_back(match->get_string(1));
		}
	}
	return ids;
}

Vector<UDoc> _documents(const String &p_text) {
	Vector<UDoc> docs;
	Ref<RegEx> re = _regex("(?m)^--- !u!(\\d+)\\s+&(\\d+)(\\s+stripped)?");
	if (!re.is_valid()) {
		return docs;
	}
	TypedArray<RegExMatch> matches = re->search_all(p_text);
	for (int i = 0; i < matches.size(); i++) {
		Ref<RegExMatch> match = matches[i];
		if (match.is_null()) {
			continue;
		}
		int header_end = match->get_end(0);
		int next = i + 1 < matches.size() ? Ref<RegExMatch>(matches[i + 1])->get_start(0) : p_text.length();
		UDoc doc;
		doc.class_id = match->get_string(1).to_int();
		doc.id = match->get_string(2);
		doc.stripped = !match->get_string(3).is_empty();
		doc.raw = p_text.substr(match->get_start(0), next - match->get_start(0));
		String body = p_text.substr(header_end, next - header_end);
		Vector<String> lines = body.split("\n", true);
		int start = 0;
		while (start < lines.size() && lines[start].strip_edges().is_empty()) {
			start++;
		}
		start++;
		Ref<RegEx> field_re = _regex("^  ([A-Za-z0-9_ ]+):\\s*(.*)$");
		for (int line_i = start; line_i < lines.size(); line_i++) {
			const String &line = lines[line_i];
			if (line.begins_with("---")) {
				break;
			}
			if (!field_re.is_valid()) {
				continue;
			}
			Ref<RegExMatch> field = field_re->search(line);
			if (field.is_null()) {
				continue;
			}
			String key = field->get_string(1).strip_edges();
			String value = field->get_string(2).strip_edges();
			if (!value.is_empty()) {
				doc.fields.insert(key, value);
			}
		}
		docs.push_back(doc);
	}
	return docs;
}

bool _png_size(const String &p_path, int &r_width, int &r_height) {
	Ref<FileAccess> file = FileAccess::open(p_path, FileAccess::READ);
	if (file.is_null()) {
		return false;
	}
	uint8_t buf[32];
	if (file->get_buffer(buf, 32) < 24) {
		return false;
	}
	if (buf[0] != 0x89 || buf[1] != 0x50 || buf[2] != 0x4e || buf[3] != 0x47) {
		return false;
	}
	r_width = (buf[16] << 24) | (buf[17] << 16) | (buf[18] << 8) | buf[19];
	r_height = (buf[20] << 24) | (buf[21] << 16) | (buf[22] << 8) | buf[23];
	return true;
}

SpriteInfo _sprite_info(const String &p_root, const HashMap<String, String> &p_guids, const String &p_guid, HashMap<String, SpriteInfo> &r_cache) {
	if (const SpriteInfo *cached = r_cache.getptr(p_guid)) {
		return *cached;
	}
	SpriteInfo info;
	const String *rel = p_guids.getptr(p_guid);
	if (!rel) {
		r_cache.insert(p_guid, info);
		return info;
	}
	String abs = _join(p_root, *rel);
	_png_size(abs, info.width, info.height);
	String meta = _read_text(abs + ".meta");
	if (!meta.is_empty()) {
		String ppu = _first_group(meta, "spritePixelsToUnits:\\s*([0-9.]+)");
		double parsed = _num(ppu, 100);
		if (parsed > 0) {
			info.ppu = parsed;
		}
		Ref<RegEx> re = _regex("rect:\\s*\\n\\s*(?:serializedVersion:\\s*\\d+\\s*\\n\\s*)?x:\\s*(-?\\d+(?:\\.\\d+)?)\\s*\\n\\s*y:\\s*(-?\\d+(?:\\.\\d+)?)\\s*\\n\\s*width:\\s*(-?\\d+(?:\\.\\d+)?)\\s*\\n\\s*height:\\s*(-?\\d+(?:\\.\\d+)?)[\\s\\S]*?internalID:\\s*(-?\\d+)");
		if (re.is_valid()) {
			TypedArray<RegExMatch> matches = re->search_all(meta);
			for (int i = 0; i < matches.size(); i++) {
				Ref<RegExMatch> match = matches[i];
				if (match.is_null()) {
					continue;
				}
				Rect4 rect;
				rect.x = _num(match->get_string(1), 0);
				rect.y = _num(match->get_string(2), 0);
				rect.w = _num(match->get_string(3), 0);
				rect.h = _num(match->get_string(4), 0);
				info.rects.insert(match->get_string(5), rect);
			}
		}
	}
	r_cache.insert(p_guid, info);
	return info;
}

bool _tile_solid(const String &p_root, const HashMap<String, String> &p_guids, const String &p_guid, HashMap<String, bool> &r_cache) {
	if (p_guid.is_empty()) {
		return false;
	}
	if (const bool *cached = r_cache.getptr(p_guid)) {
		return *cached;
	}
	bool solid = false;
	if (const String *rel = p_guids.getptr(p_guid)) {
		String text = _read_text(_join(p_root, *rel));
		String value = _first_group(text, "m_ColliderType:\\s*(-?\\d+)");
		solid = !value.is_empty() && value.to_int() != 0;
	}
	r_cache.insert(p_guid, solid);
	return solid;
}

struct FileGuid {
	String file_id;
	String guid;
};

Vector<FileGuid> _ref_list(const String &p_raw, const String &p_field) {
	Vector<FileGuid> refs;
	bool on = false;
	String pending;
	Vector<String> lines = p_raw.split("\n", true);
	Ref<RegEx> start_re = _regex("^  m_[A-Za-z]");
	Ref<RegEx> pair_re = _regex("fileID:\\s*(-?\\d+),\\s*guid:\\s*([a-fA-F0-9]+)");
	Ref<RegEx> guid_re = _regex("guid:\\s*[a-fA-F0-9]");
	for (int i = 0; i < lines.size(); i++) {
		const String &line = lines[i];
		if (start_re.is_valid() && start_re->search(line).is_valid()) {
			on = line.begins_with("  " + p_field + ":");
			pending = String();
			continue;
		}
		if (!on) {
			continue;
		}
		String combined = pending.is_empty() ? line : pending + " " + line.strip_edges();
		pending = String();
		bool has_guid = guid_re.is_valid() && guid_re->search(combined).is_valid();
		if (combined.contains("fileID:") && !has_guid) {
			pending = combined;
			continue;
		}
		if (!pair_re.is_valid()) {
			continue;
		}
		Ref<RegExMatch> match = pair_re->search(combined);
		if (match.is_valid()) {
			FileGuid ref;
			ref.file_id = match->get_string(1);
			ref.guid = match->get_string(2);
			refs.push_back(ref);
		}
	}
	return refs;
}

bool _parse_tilemap(const String &p_raw, const String &p_root, const HashMap<String, String> &p_guids, HashSet<String> &r_textures, HashMap<String, SpriteInfo> &r_sprites, HashMap<String, bool> &r_solids, Tilemap &r_map) {
	Vector<FileGuid> sprites = _ref_list(p_raw, "m_TileSpriteArray");
	Vector<FileGuid> assets = _ref_list(p_raw, "m_TileAssetArray");
	if (sprites.is_empty()) {
		return false;
	}
	Vec3 anchor;
	if (_parse_vec(_field_line(p_raw, "m_TileAnchor"), anchor)) {
		r_map.anchor_x = anchor.x;
		r_map.anchor_y = anchor.y;
	}
	Vector<String> lines = p_raw.split("\n", true);
	Ref<RegEx> head_re = _regex("- first:\\s*\\{x:\\s*(-?\\d+),\\s*y:\\s*(-?\\d+)");
	for (int i = 0; i < lines.size() && r_map.cells.size() < 8000; i++) {
		if (!head_re.is_valid()) {
			break;
		}
		Ref<RegExMatch> head = head_re->search(lines[i]);
		if (head.is_null()) {
			continue;
		}
		int tile_index = -1;
		int sprite_index = -1;
		int stop = MIN(lines.size(), i + 16);
		for (int j = i + 1; j < stop; j++) {
			if (lines[j].contains("- first:")) {
				break;
			}
			String tile = _first_group(lines[j], "m_TileIndex:\\s*(-?\\d+)");
			String sprite = _first_group(lines[j], "m_TileSpriteIndex:\\s*(-?\\d+)");
			if (!tile.is_empty()) {
				tile_index = tile.to_int();
			}
			if (!sprite.is_empty()) {
				sprite_index = sprite.to_int();
			}
		}
		if (sprite_index < 0 || sprite_index >= sprites.size()) {
			continue;
		}
		const FileGuid &sprite_ref = sprites[sprite_index];
		r_textures.insert(sprite_ref.guid);
		SpriteInfo info = _sprite_info(p_root, p_guids, sprite_ref.guid, r_sprites);
		const Rect4 *rect = info.rects.getptr(sprite_ref.file_id);
		bool full = !rect && (sprite_ref.file_id == "21300000" || info.rects.is_empty()) && info.width > 0 && info.height > 0;
		double sx = rect ? rect->x : 0;
		double sw = rect ? rect->w : (full ? info.width : 0);
		double sh = rect ? rect->h : (full ? info.height : 0);
		double unity_y = rect ? rect->y : 0;
		double sy = info.height > 0 && sh > 0 ? info.height - unity_y - sh : unity_y;
		if (!(sw > 0) || !(sh > 0)) {
			continue;
		}
		TileCell cell;
		cell.x = head->get_string(1).to_int();
		cell.y = head->get_string(2).to_int();
		cell.guid = sprite_ref.guid;
		cell.sx = sx;
		cell.sy = sy;
		cell.sw = sw;
		cell.sh = sh;
		cell.ppu = info.ppu > 0 ? info.ppu : 100;
		if (tile_index >= 0 && tile_index < assets.size()) {
			cell.solid = _tile_solid(p_root, p_guids, assets[tile_index].guid, r_solids);
		}
		r_map.cells.push_back(cell);
	}
	return !r_map.cells.is_empty();
}

void _walk_dirs(const String &p_dir, const String &p_skip, bool p_meta, Vector<String> &r_files) {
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
			if (name == p_skip) {
				continue;
			}
			children.push_back(full);
		} else if (p_meta ? name.ends_with(".meta") : name.ends_with(".unity")) {
			r_files.push_back(full);
		}
	}
	dir->list_dir_end();
	for (int i = 0; i < children.size(); i++) {
		_walk_dirs(children[i], p_skip, p_meta, r_files);
	}
}

HashMap<String, String> _guid_index(const String &p_root) {
	HashMap<String, String> map;
	Vector<String> metas;
	String assets = p_root.path_join("Assets");
	if (DirAccess::dir_exists_absolute(assets)) {
		_walk_dirs(assets, "Sirenix", true, metas);
	}
	for (int i = 0; i < metas.size(); i++) {
		String text = _read_text(metas[i]);
		String guid = _first_group(text, "(?m)^guid:\\s*([a-fA-F0-9]+)");
		if (guid.is_empty()) {
			continue;
		}
		String asset = metas[i].substr(0, metas[i].length() - 5);
		if (FileAccess::exists(asset) || DirAccess::dir_exists_absolute(asset)) {
			map.insert(guid, _relative(p_root, asset));
		}
	}
	return map;
}

Vector<String> _scene_files(const String &p_root) {
	Vector<String> files;
	String assets = p_root.path_join("Assets");
	if (DirAccess::dir_exists_absolute(assets)) {
		_walk_dirs(assets, "TextMesh Pro", false, files);
	}
	return files;
}

Vector<String> _build_scenes(const String &p_root) {
	Vector<String> paths;
	String text = _read_text(p_root.path_join("ProjectSettings/EditorBuildSettings.asset"));
	Ref<RegEx> re = _regex("path:\\s*(Assets/[^\\n]+\\.unity)");
	if (!re.is_valid() || text.is_empty()) {
		return paths;
	}
	TypedArray<RegExMatch> matches = re->search_all(text);
	for (int i = 0; i < matches.size(); i++) {
		Ref<RegExMatch> match = matches[i];
		if (match.is_valid()) {
			paths.push_back(match->get_string(1).strip_edges());
		}
	}
	return paths;
}

UNode _blank_node(const String &p_name) {
	UNode node;
	node.name = p_name;
	node.scale.x = 1;
	node.scale.y = 1;
	node.scale.z = 1;
	node.transform_id = "0";
	node.parent_id = "0";
	return node;
}

int _graft(Vector<UNode> &r_dst, const Vector<UNode> &p_src, int p_local) {
	Vector<int> kids = p_src[p_local].children;
	int idx = r_dst.size();
	r_dst.push_back(p_src[p_local]);
	r_dst.write[idx].children.clear();
	r_dst.write[idx].linked = true;
	for (int i = 0; i < kids.size(); i++) {
		int child = _graft(r_dst, p_src, kids[i]);
		r_dst.write[idx].children.push_back(child);
	}
	return idx;
}

struct Expand {
	String sprite;
	bool camera = false;
	bool has_ortho = false;
	double ortho = 0;
	Vector<UNode> nodes;
	Vector<int> roots;
	int extra = 0;
};

Expand _expand_prefab(const String &p_path, const HashMap<String, String> &p_guids, HashSet<String> &r_textures) {
	Expand expanded;
	String text = _read_text(p_path);
	if (text.is_empty()) {
		return expanded;
	}
	Vector<UDoc> docs = _documents(text);
	HashMap<String, int> by_id;
	for (int i = 0; i < docs.size(); i++) {
		by_id.insert(docs[i].id, i);
	}
	Vector<UNode> gos;
	int root_index = -1;
	for (int i = 0; i < docs.size(); i++) {
		const UDoc &doc = docs[i];
		if (doc.stripped || doc.class_id != 1) {
			continue;
		}
		UNode node = _blank_node(_field(doc, "m_Name").is_empty() ? String("Part") : _field(doc, "m_Name"));
		node.name = node.name;
		String active = _field(doc, "m_IsActive");
		node.active = active.is_empty() || active != "0";
		Vector<String> components = _component_ids(doc.raw);
		for (int c = 0; c < components.size(); c++) {
			const int *comp_index = by_id.getptr(components[c]);
			if (!comp_index) {
				continue;
			}
			const UDoc &comp = docs[*comp_index];
			if (comp.class_id != 4 && comp.class_id != 224) {
				continue;
			}
			node.transform_id = components[c];
			node.is_rect = comp.class_id == 224;
			Vec3 position = node.position;
			if (_parse_vec(_field(comp, "m_LocalPosition"), position)) {
				node.position = position;
			}
			Vec3 scale = node.scale;
			if (_parse_vec(_field(comp, "m_LocalScale"), scale)) {
				node.scale = _normalize_scale(scale);
			}
			node.rotation_z = _euler_z(comp);
			node.parent_id = _file_id(_field(comp, "m_Father"));
		}
		node.component_ids = components;
		if (node.parent_id == "0") {
			root_index = gos.size();
		}
		gos.push_back(node);
	}
	HashMap<String, int> transform_to_local;
	for (int i = 0; i < gos.size(); i++) {
		if (!gos[i].transform_id.is_empty() && gos[i].transform_id != "0") {
			transform_to_local.insert(gos[i].transform_id, i);
		}
	}
	int sprite_count = 0;
	for (int i = 0; i < gos.size(); i++) {
		for (int c = 0; c < gos[i].component_ids.size(); c++) {
			const int *comp_index = by_id.getptr(gos[i].component_ids[c]);
			if (!comp_index) {
				continue;
			}
			const UDoc &comp = docs[*comp_index];
			if (comp.stripped) {
				continue;
			}
			if (comp.class_id == 212) {
				ObjRef ref = _object_ref(_field_line(comp.raw, "m_Sprite"));
				if (!ref.guid.is_empty()) {
					gos.write[i].sprite_guid = ref.guid;
					r_textures.insert(ref.guid);
					sprite_count++;
					if (i == root_index) {
						expanded.sprite = ref.guid;
					}
				}
				_parse_color(_field(comp, "m_Color"), gos.write[i].color);
			}
			if (comp.class_id == 20) {
				expanded.camera = true;
				String size = _field(comp, "orthographic size");
				if (!size.is_empty() && size.is_valid_float()) {
					expanded.has_ortho = true;
					expanded.ortho = size.to_float();
				}
			}
			if (comp.class_id == 114 && !_field(comp, "m_text").is_empty()) {
				gos.write[i].has_text = true;
				gos.write[i].text = _field(comp, "m_text");
			}
		}
	}
	for (int i = 0; i < gos.size(); i++) {
		if (i == root_index) {
			continue;
		}
		const int *parent = transform_to_local.getptr(gos[i].parent_id);
		if (parent && *parent != i) {
			gos.write[*parent].children.push_back(i);
		} else if (root_index >= 0) {
			gos.write[root_index].children.push_back(i);
		} else {
			expanded.roots.push_back(i);
		}
	}
	expanded.nodes = gos;
	if (root_index >= 0) {
		expanded.roots = gos[root_index].children;
	}
	expanded.extra = expanded.sprite.is_empty() ? sprite_count : sprite_count - 1;
	return expanded;
}

bool _convert_scene(const String &p_path, const String &p_root, const HashMap<String, String> &p_guids, HashSet<String> &r_textures, UScene &r_scene) {
	r_scene.unity_path = _relative(p_root, p_path);
	r_scene.name = p_path.get_file().get_basename();
	String text = _read_text(p_path);
	Vector<UDoc> docs = _documents(text);
	HashMap<String, int> by_id;
	for (int i = 0; i < docs.size(); i++) {
		by_id.insert(docs[i].id, i);
	}
	HashMap<String, String> owner;
	for (int i = 0; i < docs.size(); i++) {
		const UDoc &doc = docs[i];
		if (doc.stripped || doc.class_id != 1) {
			continue;
		}
		int index = r_scene.nodes.size();
		UNode node = _blank_node(_field(doc, "m_Name").is_empty() ? String("GameObject_") + doc.id : _field(doc, "m_Name"));
		String active = _field(doc, "m_IsActive");
		node.active = active.is_empty() || active != "0";
		Vector<String> components = _component_ids(doc.raw);
		for (int c = 0; c < components.size(); c++) {
			owner.insert(components[c], doc.id);
			const int *comp_index = by_id.getptr(components[c]);
			if (!comp_index || docs[*comp_index].stripped) {
				continue;
			}
			const UDoc &comp = docs[*comp_index];
			if (comp.class_id != 4 && comp.class_id != 224) {
				continue;
			}
			node.transform_id = components[c];
			node.is_rect = comp.class_id == 224;
			Vec3 position;
			if (_parse_vec(_field(comp, "m_LocalPosition"), position)) {
				node.position = position;
			}
			if (comp.class_id == 224) {
				Vec3 anchored;
				if (_parse_vec(_field(comp, "m_AnchoredPosition"), anchored)) {
					node.position.x = anchored.x;
					node.position.y = anchored.y;
				}
			}
			Vec3 scale = node.scale;
			if (_parse_vec(_field(comp, "m_LocalScale"), scale)) {
				node.scale = _normalize_scale(scale);
			}
			node.rotation_z = _euler_z(comp);
			node.parent_id = _file_id(_field(comp, "m_Father"));
		}
		r_scene.nodes.push_back(node);
		by_id.insert(String("go:") + doc.id, index);
	}
	HashMap<String, SpriteInfo> sprite_cache;
	HashMap<String, bool> solid_cache;
	for (int i = 0; i < docs.size(); i++) {
		const UDoc &doc = docs[i];
		if (doc.stripped) {
			continue;
		}
		String owner_id;
		if (const String *owned = owner.getptr(doc.id)) {
			owner_id = *owned;
		} else {
			owner_id = _file_id(_field(doc, "m_GameObject"));
		}
		const int *node_index = by_id.getptr(String("go:") + owner_id);
		if (!node_index) {
			continue;
		}
		UNode &go = r_scene.nodes.write[*node_index];
		if (doc.class_id == 212) {
			ObjRef ref = _object_ref(_field_line(doc.raw, "m_Sprite"));
			if (!ref.guid.is_empty()) {
				go.sprite_guid = ref.guid;
				r_textures.insert(ref.guid);
				r_scene.sprites++;
			}
			_parse_color(_field(doc, "m_Color"), go.color);
			String order = _field(doc, "m_SortingOrder");
			if (order.is_valid_float() || order.is_valid_int()) {
				go.sorting = order.to_int();
			}
		}
		if (doc.class_id == 20) {
			go.is_camera = true;
			String size = _field(doc, "orthographic size");
			if (size.is_empty()) {
				size = _field(doc, "orthographic_size");
			}
			if (!size.is_empty() && (size.is_valid_float() || size.is_valid_int())) {
				go.has_ortho = true;
				go.ortho = size.to_float();
			}
		}
		if (doc.class_id == 114 && !_field(doc, "m_text").is_empty()) {
			go.has_text = true;
			go.text = _field(doc, "m_text");
		}
		if (doc.class_id == 33 || doc.class_id == 23) {
			r_scene.mesh_hints++;
		}
		if (doc.class_id == 156049354) {
			Vec3 size;
			if (_parse_vec(_field(doc, "m_CellSize"), size) || _parse_vec(_field_line(doc.raw, "m_CellSize"), size)) {
				go.has_cell = true;
				go.cell_size = size;
			}
		}
		if (doc.class_id == 61) {
			Vec3 size;
			bool have = _parse_vec(_field(doc, "m_Size"), size) || _parse_vec(_field_line(doc.raw, "m_Size"), size);
			Vec3 offset;
			_parse_vec(_field(doc, "m_Offset"), offset) || _parse_vec(_field_line(doc.raw, "m_Offset"), offset);
			String trigger = _field(doc, "m_IsTrigger");
			if (trigger.is_empty()) {
				trigger = _field_line(doc.raw, "m_IsTrigger");
			}
			if (have && trigger != "1") {
				go.has_box = true;
				go.box.w = size.x;
				go.box.h = size.y;
				go.box.ox = offset.x;
				go.box.oy = offset.y;
			}
		}
		if (doc.class_id == 19719996) {
			go.tilemap_solid = true;
		}
		if (doc.class_id == 1839735485) {
			Tilemap tilemap;
			if (_parse_tilemap(doc.raw, p_root, p_guids, r_textures, sprite_cache, solid_cache, tilemap)) {
				go.has_tilemap = true;
				go.tilemap = tilemap;
				r_scene.tiles += tilemap.cells.size();
			}
		}
	}
	for (int i = 0; i < r_scene.nodes.size(); i++) {
		if (!r_scene.nodes[i].has_tilemap) {
			continue;
		}
		if (r_scene.nodes[i].has_cell) {
			r_scene.nodes.write[i].tilemap.has_cell = true;
			r_scene.nodes.write[i].tilemap.cell_x = r_scene.nodes[i].cell_size.x;
			r_scene.nodes.write[i].tilemap.cell_y = r_scene.nodes[i].cell_size.y;
		}
		if (r_scene.nodes[i].tilemap_solid) {
			bool any = false;
			for (int c = 0; c < r_scene.nodes[i].tilemap.cells.size(); c++) {
				if (r_scene.nodes[i].tilemap.cells[c].solid) {
					any = true;
					break;
				}
			}
			if (!any) {
				for (int c = 0; c < r_scene.nodes[i].tilemap.cells.size(); c++) {
					r_scene.nodes.write[i].tilemap.cells.write[c].solid = true;
				}
			}
		}
	}
	HashMap<String, int> by_transform;
	for (int i = 0; i < r_scene.nodes.size(); i++) {
		if (!r_scene.nodes[i].transform_id.is_empty() && r_scene.nodes[i].transform_id != "0") {
			by_transform.insert(r_scene.nodes[i].transform_id, i);
		}
	}
	for (int i = 0; i < docs.size(); i++) {
		const UDoc &doc = docs[i];
		if (doc.stripped || doc.class_id != 1001) {
			continue;
		}
		r_scene.prefabs++;
		ObjRef source = _object_ref(_field_line(doc.raw, "m_SourcePrefab"));
		String parent = _file_id(_first_group(doc.raw, "m_TransformParent:\\s*(\\{[^}]+\\}|[^\\n]+)"));
		String prefab_name = String("Prefab_") + doc.id;
		String prefab_path;
		if (!source.guid.is_empty()) {
			if (const String *rel = p_guids.getptr(source.guid)) {
				prefab_path = *rel;
				prefab_name = rel->get_file().get_basename();
			}
		}
		Vec3 position;
		Vec3 scale;
		scale.x = 1;
		scale.y = 1;
		scale.z = 1;
		Vec3 euler;
		bool has_ortho = false;
		double ortho = 0;
		Ref<RegEx> mod_re = _regex("propertyPath:\\s*(.+)\\n\\s*value:\\s*(.*)\\n\\s*objectReference:");
		if (mod_re.is_valid()) {
			int offset = 0;
			while (true) {
				Ref<RegExMatch> match = mod_re->search(doc.raw, offset);
				if (match.is_null()) {
					break;
				}
				String prop = match->get_string(1).strip_edges();
				String value = match->get_string(2).strip_edges();
				if (prop == "m_Name" && !value.is_empty()) {
					prefab_name = value;
				} else if (prop == "m_LocalPosition.x") {
					position.x = _num(value, 0);
				} else if (prop == "m_LocalPosition.y") {
					position.y = _num(value, 0);
				} else if (prop == "m_LocalPosition.z") {
					position.z = _num(value, 0);
				} else if (prop == "m_LocalScale.x") {
					scale.x = _num(value, 1);
				} else if (prop == "m_LocalScale.y") {
					scale.y = _num(value, 1);
				} else if (prop == "m_LocalScale.z") {
					scale.z = _num(value, 1);
				} else if (prop == "m_LocalEulerAnglesHint.z") {
					euler.z = _num(value, 0);
				} else if (prop == "orthographic size" && (value.is_valid_float() || value.is_valid_int())) {
					has_ortho = true;
					ortho = value.to_float();
				}
				int next = match->get_end(0);
				if (next <= offset) {
					break;
				}
				offset = next;
			}
		}
		int index = r_scene.nodes.size();
		UNode node = _blank_node(prefab_name);
		node.transform_id = doc.id;
		node.parent_id = parent;
		node.position = position;
		node.rotation_z = euler.z;
		node.scale = _normalize_scale(scale);
		node.is_camera = prefab_name.to_lower().contains("camera");
		node.has_ortho = has_ortho;
		node.ortho = ortho;
		r_scene.nodes.push_back(node);
		by_transform.insert(doc.id, index);
		if (!prefab_path.is_empty()) {
			Expand expanded = _expand_prefab(_join(p_root, prefab_path), p_guids, r_textures);
			if (!expanded.sprite.is_empty()) {
				r_scene.nodes.write[index].sprite_guid = expanded.sprite;
				r_scene.sprites++;
			}
			if (expanded.camera) {
				r_scene.nodes.write[index].is_camera = true;
			}
			if (expanded.has_ortho && !r_scene.nodes[index].has_ortho) {
				r_scene.nodes.write[index].has_ortho = true;
				r_scene.nodes.write[index].ortho = expanded.ortho;
			}
			for (int c = 0; c < expanded.roots.size(); c++) {
				int child = _graft(r_scene.nodes, expanded.nodes, expanded.roots[c]);
				r_scene.nodes.write[index].children.push_back(child);
			}
			r_scene.sprites += expanded.extra;
		} else if (!source.guid.is_empty()) {
			r_scene.warnings.push_back("Unresolved prefab guid " + source.guid);
		}
	}
	for (int i = 0; i < r_scene.nodes.size(); i++) {
		if (!r_scene.nodes[i].has_tilemap || r_scene.nodes[i].tilemap.has_cell) {
			continue;
		}
		const int *parent = by_transform.getptr(r_scene.nodes[i].parent_id);
		if (parent && r_scene.nodes[*parent].has_cell) {
			r_scene.nodes.write[i].tilemap.has_cell = true;
			r_scene.nodes.write[i].tilemap.cell_x = r_scene.nodes[*parent].cell_size.x;
			r_scene.nodes.write[i].tilemap.cell_y = r_scene.nodes[*parent].cell_size.y;
		}
	}
	for (int i = 0; i < docs.size(); i++) {
		const UDoc &doc = docs[i];
		if (!doc.stripped || (doc.class_id != 4 && doc.class_id != 224)) {
			continue;
		}
		String instance = _file_id(_field(doc, "m_PrefabInstance"));
		const int *prefab = by_transform.getptr(instance);
		if (prefab) {
			by_transform.insert(doc.id, *prefab);
		}
	}
	for (int i = 0; i < r_scene.nodes.size(); i++) {
		if (r_scene.nodes[i].linked) {
			continue;
		}
		String parent_id = r_scene.nodes[i].parent_id;
		if (parent_id.is_empty() || parent_id == "0") {
			r_scene.roots.push_back(i);
			continue;
		}
		const int *parent = by_transform.getptr(parent_id);
		if (parent && *parent != i) {
			r_scene.nodes.write[*parent].children.push_back(i);
		} else {
			r_scene.roots.push_back(i);
		}
	}
	// Prefab children were already linked. Roots include nodes whose parents were attached above.
	Vector<int> roots;
	for (int i = 0; i < r_scene.roots.size(); i++) {
		int index = r_scene.roots[i];
		bool nested = false;
		for (int n = 0; n < r_scene.nodes.size() && !nested; n++) {
			for (int c = 0; c < r_scene.nodes[n].children.size(); c++) {
				if (r_scene.nodes[n].children[c] == index) {
					nested = true;
					break;
				}
			}
		}
		if (!nested) {
			roots.push_back(index);
		}
	}
	r_scene.roots = roots;
	int count = 0;
	Vector<int> stack = r_scene.roots;
	HashSet<int> seen;
	while (!stack.is_empty()) {
		int index = stack[stack.size() - 1];
		stack.remove_at(stack.size() - 1);
		if (seen.has(index)) {
			continue;
		}
		seen.insert(index);
		count++;
		for (int i = 0; i < r_scene.nodes[index].children.size(); i++) {
			stack.push_back(r_scene.nodes[index].children[i]);
		}
	}
	r_scene.stat_nodes = count;
	return true;
}

bool _is_player_name(const String &p_name) {
	return p_name.to_lower() == "player";
}

bool _scene_has_player(const UScene &p_scene) {
	Vector<int> stack = p_scene.roots;
	while (!stack.is_empty()) {
		int index = stack[stack.size() - 1];
		stack.remove_at(stack.size() - 1);
		const UNode &node = p_scene.nodes[index];
		if (_is_player_name(node.name) && !node.sprite_guid.is_empty()) {
			return true;
		}
		for (int i = 0; i < node.children.size(); i++) {
			stack.push_back(node.children[i]);
		}
	}
	return false;
}

bool _scene_mentions(const UScene &p_scene, const String &p_pattern) {
	Ref<RegEx> re = _regex(p_pattern);
	if (!re.is_valid()) {
		return false;
	}
	Vector<int> stack = p_scene.roots;
	while (!stack.is_empty()) {
		int index = stack[stack.size() - 1];
		stack.remove_at(stack.size() - 1);
		if (re->search(p_scene.nodes[index].name).is_valid()) {
			return true;
		}
		for (int i = 0; i < p_scene.nodes[index].children.size(); i++) {
			stack.push_back(p_scene.nodes[index].children[i]);
		}
	}
	return false;
}

int _scene_ppu(const UScene &p_scene, const HashMap<String, double> &p_ppu) {
	HashMap<int, int> counts;
	Vector<int> stack = p_scene.roots;
	while (!stack.is_empty()) {
		int index = stack[stack.size() - 1];
		stack.remove_at(stack.size() - 1);
		const String &guid = p_scene.nodes[index].sprite_guid;
		if (!guid.is_empty() && p_ppu.has(guid)) {
			int key = (int)Math::round(p_ppu[guid]);
			int next = 1;
			if (const int *have = counts.getptr(key)) {
				next = *have + 1;
			}
			counts.insert(key, next);
		}
		for (int i = 0; i < p_scene.nodes[index].children.size(); i++) {
			stack.push_back(p_scene.nodes[index].children[i]);
		}
	}
	int best = 100;
	int best_count = 0;
	for (const KeyValue<int, int> &entry : counts) {
		if (entry.value > best_count) {
			best = entry.key;
			best_count = entry.value;
		}
	}
	return best_count ? best : 100;
}

String _unique_name(HashMap<String, HashMap<String, int>> &r_counts, const String &p_parent, const String &p_name) {
	String base = _sanitize_node(p_name);
	if (!r_counts.has(p_parent)) {
		r_counts.insert(p_parent, HashMap<String, int>());
	}
	HashMap<String, int> *counts = r_counts.getptr(p_parent);
	int n = 1;
	if (const int *have = counts->getptr(base)) {
		n = *have + 1;
	}
	counts->insert(base, n);
	return n == 1 ? base : base + "_" + itos(n);
}

String _pick_type(const UNode &p_node, bool p_2d) {
	if (p_node.is_camera) {
		return p_2d ? "Camera2D" : "Camera3D";
	}
	if (p_node.has_text) {
		return "Label";
	}
	if (!p_node.sprite_guid.is_empty() && p_2d) {
		return "Sprite2D";
	}
	if (p_node.is_rect) {
		return "Control";
	}
	return p_2d ? "Node2D" : "Node3D";
}

struct EmitNode {
	String name;
	String type;
	String parent;
	bool root = false;
	Vector<String> props;
	Vector<String> groups;
};

String _emit_scene(const UScene &p_scene, const HashMap<String, String> &p_res, bool p_2d, const HashMap<String, double> &p_ppu, const String &p_mode) {
	Vector<String> ext;
	HashMap<String, int> ext_ids;
	int ext_counter = 1;
	double ppu = p_2d ? _scene_ppu(p_scene, p_ppu) : 1;
	String script_path;
	if (p_mode == "platformer") {
		script_path = "res://scripts/Platformer.gd";
	} else if (p_mode == "move") {
		script_path = "res://scripts/Move.gd";
	}
	if (!script_path.is_empty()) {
		ext.push_back("[ext_resource type=\"Script\" path=\"" + script_path + "\" id=\"play_script\"]");
	}
	Vector<String> shapes;
	HashMap<String, String> shape_ids;
	int shape_counter = 1;
	auto ensure_ext = [&](const String &guid) -> int {
		if (guid.is_empty() || !p_res.has(guid)) {
			return 0;
		}
		if (const int *have = ext_ids.getptr(guid)) {
			return *have;
		}
		int id = ext_counter++;
		ext_ids.insert(guid, id);
		ext.push_back("[ext_resource type=\"Texture2D\" path=\"" + p_res[guid] + "\" id=\"" + itos(id) + "_tex\"]");
		return id;
	};
	auto ensure_shape = [&](double w, double h) -> String {
		String key = _fmt(Math::round(w * 100.0) / 100.0) + "x" + _fmt(Math::round(h * 100.0) / 100.0);
		if (const String *have = shape_ids.getptr(key)) {
			return *have;
		}
		String id = "shape_" + itos(shape_counter++);
		shape_ids.insert(key, id);
		shapes.push_back("[sub_resource type=\"RectangleShape2D\" id=\"" + id + "\"]\nsize = Vector2(" + _fmt(w) + ", " + _fmt(h) + ")");
		return id;
	};
	Vector<EmitNode> emitted;
	HashMap<String, HashMap<String, int>> siblings;
	EmitNode root;
	root.name = _sanitize_node(p_scene.name);
	root.type = p_2d ? "Node2D" : "Node3D";
	root.root = true;
	if (p_mode == "move") {
		root.props.push_back("script = ExtResource(\"play_script\")");
	}
	emitted.push_back(root);
	auto walk = [&](auto &&self, int p_index, const String &p_parent) -> void {
		const UNode &node = p_scene.nodes[p_index];
		String node_name = _unique_name(siblings, p_parent, node.name);
		String node_path = p_parent == "." ? node_name : p_parent + "/" + node_name;
		String type = _pick_type(node, p_2d);
		Vec3 scale = _normalize_scale(node.scale);
		Vector<String> props;
		if (p_2d) {
			double unit = node.is_rect ? 1 : ppu;
			props.push_back("position = Vector2(" + _fmt(node.position.x * unit) + ", " + _fmt(-node.position.y * unit) + ")");
			if (node.rotation_z) {
				props.push_back("rotation = " + _fmt((node.rotation_z * Math::PI) / 180.0));
			}
			if (scale.x != 1 || scale.y != 1) {
				props.push_back("scale = Vector2(" + _fmt(scale.x) + ", " + _fmt(scale.y) + ")");
			}
		} else {
			props.push_back("transform = Transform3D(1, 0, 0, 0, 1, 0, 0, 0, 1, " + _fmt(node.position.x) + ", " + _fmt(node.position.y) + ", " + _fmt(node.position.z) + ")");
		}
		if (!node.active) {
			props.push_back("visible = false");
		}
		if (type == "Sprite2D" && !node.sprite_guid.is_empty()) {
			int id = ensure_ext(node.sprite_guid);
			if (id) {
				props.push_back("texture = ExtResource(\"" + itos(id) + "_tex\")");
			}
			if (node.sorting) {
				props.push_back("z_index = " + itos(node.sorting));
			}
			if (node.color.ok) {
				props.push_back("modulate = Color(" + _fmt(node.color.r) + ", " + _fmt(node.color.g) + ", " + _fmt(node.color.b) + ", " + _fmt(node.color.a) + ")");
			}
		}
		if (type == "Camera2D" && node.has_ortho) {
			double ortho = node.ortho > 0 ? node.ortho : 5;
			double visible = ortho * 2 * (node.is_rect ? 1 : ppu);
			double zoom = visible > 0 ? 720.0 / visible : 1;
			props.push_back("zoom = Vector2(" + _fmt(zoom) + ", " + _fmt(zoom) + ")");
		}
		if (p_mode == "platformer" && type == "Sprite2D" && _is_player_name(node.name)) {
			props.push_back("script = ExtResource(\"play_script\")");
		}
		if (type == "Label" && node.has_text) {
			props.push_back("text = \"" + _escape(node.text) + "\"");
			props.push_back("horizontal_alignment = 1");
		}
		EmitNode emitted_node;
		emitted_node.name = node_name;
		emitted_node.type = type;
		emitted_node.parent = p_parent;
		emitted_node.props = props;
		emitted.push_back(emitted_node);
		if (type != "Sprite2D" && !node.sprite_guid.is_empty()) {
			int id = ensure_ext(node.sprite_guid);
			String sprite_name = _unique_name(siblings, node_path, "Sprite");
			EmitNode sprite;
			sprite.name = sprite_name;
			sprite.type = "Sprite2D";
			sprite.parent = node_path;
			if (id) {
				sprite.props.push_back("texture = ExtResource(\"" + itos(id) + "_tex\")");
			}
			emitted.push_back(sprite);
		}
		if (p_2d && node.has_box && !_is_player_name(node.name)) {
			double bw = Math::abs(node.box.w) * ppu;
			double bh = Math::abs(node.box.h) * ppu;
			if (bw > 0 && bh > 0) {
				String body_name = _unique_name(siblings, node_path, "Box");
				String body_path = node_path + "/" + body_name;
				String shape = ensure_shape(bw, bh);
				EmitNode body;
				body.name = body_name;
				body.type = "StaticBody2D";
				body.parent = node_path;
				body.props.push_back("position = Vector2(" + _fmt(node.box.ox * ppu) + ", " + _fmt(-node.box.oy * ppu) + ")");
				body.groups.push_back("e2b_solid");
				emitted.push_back(body);
				EmitNode shape_node;
				shape_node.name = "Shape";
				shape_node.type = "CollisionShape2D";
				shape_node.parent = body_path;
				shape_node.props.push_back("shape = SubResource(\"" + shape + "\")");
				emitted.push_back(shape_node);
			}
		}
		if (p_2d && node.has_tilemap && !node.tilemap.cells.is_empty()) {
			String tiles_name = _unique_name(siblings, node_path, "Tiles");
			String tiles_path = node_path + "/" + tiles_name;
			EmitNode tiles;
			tiles.name = tiles_name;
			tiles.type = "Node2D";
			tiles.parent = node_path;
			tiles.props.push_back("z_index = -10");
			emitted.push_back(tiles);
			double cell_x = node.tilemap.has_cell ? node.tilemap.cell_x : 1;
			double cell_y = node.tilemap.has_cell ? node.tilemap.cell_y : 1;
			int limit = MIN(node.tilemap.cells.size(), 8000);
			for (int i = 0; i < limit; i++) {
				const TileCell &cell = node.tilemap.cells[i];
				int id = ensure_ext(cell.guid);
				if (!id || !(cell.sw > 0) || !(cell.sh > 0)) {
					continue;
				}
				double scale_n = ppu / (cell.ppu > 0 ? cell.ppu : ppu);
				double px = (cell.x + node.tilemap.anchor_x) * cell_x * ppu;
				double py = -((cell.y + node.tilemap.anchor_y) * cell_y * ppu);
				String sprite_name = _unique_name(siblings, tiles_path, "Tile_" + itos(i));
				EmitNode sprite;
				sprite.name = sprite_name;
				sprite.type = "Sprite2D";
				sprite.parent = tiles_path;
				sprite.props.push_back("position = Vector2(" + _fmt(px) + ", " + _fmt(py) + ")");
				sprite.props.push_back("texture = ExtResource(\"" + itos(id) + "_tex\")");
				sprite.props.push_back("region_enabled = true");
				sprite.props.push_back("region_rect = Rect2(" + _fmt(cell.sx) + ", " + _fmt(cell.sy) + ", " + _fmt(cell.sw) + ", " + _fmt(cell.sh) + ")");
				if (Math::abs(scale_n - 1.0) > 0.001) {
					sprite.props.push_back("scale = Vector2(" + _fmt(scale_n) + ", " + _fmt(scale_n) + ")");
				}
				sprite.groups.push_back("e2b_tile");
				emitted.push_back(sprite);
				if (cell.solid && !_is_player_name(node.name)) {
					String body_name = _unique_name(siblings, tiles_path, "Solid_" + itos(i));
					String body_path = tiles_path + "/" + body_name;
					String shape = ensure_shape(cell.sw * scale_n, cell.sh * scale_n);
					EmitNode body;
					body.name = body_name;
					body.type = "StaticBody2D";
					body.parent = tiles_path;
					body.props.push_back("position = Vector2(" + _fmt(px) + ", " + _fmt(py) + ")");
					body.groups.push_back("e2b_solid");
					emitted.push_back(body);
					EmitNode shape_node;
					shape_node.name = "Shape";
					shape_node.type = "CollisionShape2D";
					shape_node.parent = body_path;
					shape_node.props.push_back("shape = SubResource(\"" + shape + "\")");
					emitted.push_back(shape_node);
				}
			}
		}
		for (int i = 0; i < node.children.size(); i++) {
			self(self, node.children[i], node_path);
		}
	};
	for (int i = 0; i < p_scene.roots.size(); i++) {
		walk(walk, p_scene.roots[i], ".");
	}
	String out = "[gd_scene load_steps=" + itos(ext.size() + shapes.size() + 1) + " format=3]\n\n";
	if (!ext.is_empty()) {
		for (int i = 0; i < ext.size(); i++) {
			out += ext[i] + "\n";
		}
		out += "\n";
	}
	if (!shapes.is_empty()) {
		for (int i = 0; i < shapes.size(); i++) {
			if (i) {
				out += "\n\n";
			}
			out += shapes[i];
		}
		out += "\n\n";
	}
	for (int i = 0; i < emitted.size(); i++) {
		const EmitNode &node = emitted[i];
		String groups;
		if (!node.groups.is_empty()) {
			groups = " groups=[";
			for (int g = 0; g < node.groups.size(); g++) {
				if (g) {
					groups += ", ";
				}
				groups += "\"" + node.groups[g] + "\"";
			}
			groups += "]";
		}
		if (node.root) {
			out += "[node name=\"" + node.name + "\" type=\"" + node.type + "\"" + groups + "]\n";
		} else {
			out += "[node name=\"" + node.name + "\" type=\"" + node.type + "\" parent=\"" + node.parent + "\"" + groups + "]\n";
		}
		for (int p = 0; p < node.props.size(); p++) {
			out += node.props[p] + "\n";
		}
		out += "\n";
	}
	return out;
}

void _parse_project(UnityProject &r_project) {
	r_project.title = r_project.root.get_file();
	String version = _read_text(r_project.root.path_join("ProjectSettings/ProjectVersion.txt"));
	r_project.version = _first_group(version, "m_EditorVersion:\\s*(\\S+)");
	String settings = _read_text(r_project.root.path_join("ProjectSettings/ProjectSettings.asset"));
	String product = _first_group(settings, "productName:\\s*(.+)");
	if (!product.strip_edges().is_empty()) {
		r_project.title = product.strip_edges();
	}
	r_project.guids = _guid_index(r_project.root);
	Vector<String> scenes = _scene_files(r_project.root);
	if (scenes.is_empty()) {
		r_project.warnings.push_back("No .unity scene files found under Assets/");
		return;
	}
	HashSet<String> textures;
	int sprites = 0;
	int meshes = 0;
	for (int i = 0; i < scenes.size(); i++) {
		UScene scene;
		_convert_scene(scenes[i], r_project.root, r_project.guids, textures, scene);
		sprites += scene.sprites;
		meshes += scene.mesh_hints;
		for (int w = 0; w < scene.warnings.size(); w++) {
			r_project.warnings.push_back(scene.name + ": " + scene.warnings[w]);
		}
		r_project.scenes.push_back(scene);
	}
	r_project.is_2d = sprites > 0 || meshes == 0;
	for (const String &guid : textures) {
		const String *path = r_project.guids.getptr(guid);
		if (!path) {
			continue;
		}
		String lower = path->to_lower();
		if (lower.ends_with(".png") || lower.ends_with(".jpg") || lower.ends_with(".jpeg") || lower.ends_with(".webp") || lower.ends_with(".tga") || lower.ends_with(".bmp") || lower.ends_with(".gif")) {
			r_project.texture_guids.push_back(guid);
			r_project.texture_paths.push_back(*path);
		}
	}
	Vector<String> build = _build_scenes(r_project.root);
	if (!build.is_empty()) {
		struct Rank {
			int order = 0;
			int index = 0;
			bool operator<(const Rank &p_other) const {
				if (order == p_other.order) {
					return index < p_other.index;
				}
				return order < p_other.order;
			}
		};
		Vector<Rank> ranks;
		for (int i = 0; i < r_project.scenes.size(); i++) {
			Rank rank;
			rank.index = i;
			rank.order = 999;
			for (int b = 0; b < build.size(); b++) {
				if (build[b] == r_project.scenes[i].unity_path) {
					rank.order = b;
					break;
				}
			}
			ranks.push_back(rank);
		}
		ranks.sort();
		Vector<UScene> ordered;
		for (int i = 0; i < ranks.size(); i++) {
			ordered.push_back(r_project.scenes[ranks[i].index]);
		}
		r_project.scenes = ordered;
	}
}

int _choose_scene(const UnityProject &p_project) {
	Vector<int> players;
	for (int i = 0; i < p_project.scenes.size(); i++) {
		if (_scene_has_player(p_project.scenes[i])) {
			players.push_back(i);
		}
	}
	for (int i = 0; i < players.size(); i++) {
		const UScene &scene = p_project.scenes[players[i]];
		bool boring = _scene_mentions(scene, "(?i)menu|title|victory|credit|logo") || scene.name.to_lower().contains("menu") || scene.name.to_lower().contains("title") || scene.name.to_lower().contains("victory") || scene.name.to_lower().contains("credit") || scene.name.to_lower().contains("logo");
		if (!boring && scene.tiles + scene.sprites > 0) {
			return players[i];
		}
	}
	if (!players.is_empty()) {
		return players[0];
	}
	int best = -1;
	int best_score = 0;
	for (int i = 0; i < p_project.scenes.size(); i++) {
		int score = p_project.scenes[i].sprites + MIN(p_project.scenes[i].tiles / 8, 40);
		if (score > best_score) {
			best = i;
			best_score = score;
		}
	}
	return best;
}

bool _project_is_tetris(const UnityProject &p_project) {
	for (int i = 0; i < p_project.scenes.size(); i++) {
		if (p_project.scenes[i].sprites > 0) {
			return false;
		}
	}
	if (p_project.title.to_lower().contains("tetri")) {
		return true;
	}
	for (int i = 0; i < p_project.scenes.size(); i++) {
		if (_scene_mentions(p_project.scenes[i], "(?i)tetri")) {
			return true;
		}
	}
	return false;
}

void _collect_missing(const UScene &p_scene, const HashMap<String, String> &p_res, HashSet<String> &r_missing) {
	Vector<int> stack = p_scene.roots;
	while (!stack.is_empty()) {
		int index = stack[stack.size() - 1];
		stack.remove_at(stack.size() - 1);
		const String &guid = p_scene.nodes[index].sprite_guid;
		if (!guid.is_empty() && !p_res.has(guid)) {
			r_missing.insert(guid);
		}
		for (int i = 0; i < p_scene.nodes[index].children.size(); i++) {
			stack.push_back(p_scene.nodes[index].children[i]);
		}
		for (int i = 0; i < p_scene.nodes[index].tilemap.cells.size(); i++) {
			const String &cell_guid = p_scene.nodes[index].tilemap.cells[i].guid;
			if (!cell_guid.is_empty() && !p_res.has(cell_guid)) {
				r_missing.insert(cell_guid);
			}
		}
	}
}

double _pixels_per_unit(const String &p_meta) {
	String text = _read_text(p_meta);
	if (text.is_empty()) {
		return 100;
	}
	double value = _num(_first_group(text, "spritePixelsToUnits:\\s*([0-9.]+)"), 100);
	return value > 0 ? value : 100;
}

Error _write_project(UnityProject &p_project, const String &p_dest, String &r_error) {
	bool tetris = _project_is_tetris(p_project);
	int play = _choose_scene(p_project);
	String main_scene = "res://scenes/Main.tscn";
	if (tetris) {
		main_scene = "res://scenes/Play.tscn";
	} else if (play >= 0) {
		main_scene = "res://scenes/" + _sanitize_file(p_project.scenes[play].name) + ".tscn";
	} else if (!p_project.scenes.is_empty()) {
		main_scene = "res://scenes/" + _sanitize_file(p_project.scenes[0].name) + ".tscn";
	}
	String project_text = String("; Engine configuration file — Blazium / Godot 4 compatible\n") +
			"; Generated by EverythingToBlazium from Unity project \"" + p_project.title + "\"\n" +
			"; Unity " + (p_project.version.is_empty() ? String("unknown") : p_project.version) + "\n\n" +
			"config_version=5\n\n[application]\n\n" +
			"config/name=\"" + _escape(p_project.title) + "\"\n" +
			"config/description=\"Converted from Unity by EverythingToBlazium\"\n" +
			"run/main_scene=\"" + main_scene + "\"\n" +
			"config/features=PackedStringArray(\"4.3\", \"Forward Plus\")\n" +
			"config/icon=\"res://icon.svg\"\n\n[display]\n\n" +
			"window/size/viewport_width=1280\nwindow/size/viewport_height=720\n\n[rendering]\n\n" +
			"renderer/rendering_method=\"forward_plus\"\n";
	Error err = _write_text(p_dest.path_join("project.godot"), project_text);
	if (err != OK) {
		r_error = TTR("Could not write project.godot.");
		return err;
	}
	err = _write_text(p_dest.path_join("icon.svg"), String::utf8(UNITY_ICON));
	if (err != OK) {
		r_error = TTR("Could not write the Unity icon.");
		return err;
	}
	HashMap<String, String> res_by_guid;
	HashMap<String, double> ppu_by_guid;
	for (int i = 0; i < p_project.texture_guids.size(); i++) {
		String src = _join(p_project.root, p_project.texture_paths[i]);
		if (!FileAccess::exists(src)) {
			continue;
		}
		String rel = p_project.texture_paths[i];
		if (rel.begins_with("Assets/")) {
			rel = rel.substr(7);
		}
		String dest_rel = String("assets/textures/") + rel;
		err = _copy_file(src, p_dest.path_join(dest_rel));
		if (err != OK) {
			r_error = TTR("Could not copy a Unity texture.");
			return err;
		}
		res_by_guid.insert(p_project.texture_guids[i], "res://" + dest_rel);
		ppu_by_guid.insert(p_project.texture_guids[i], _pixels_per_unit(src + ".meta"));
	}
	HashSet<String> missing;
	for (int i = 0; i < p_project.scenes.size(); i++) {
		_collect_missing(p_project.scenes[i], res_by_guid, missing);
	}
	if (!missing.is_empty()) {
		PackedByteArray png;
		CharString b64 = String::utf8(WHITE_PNG_B64).utf8();
		png.resize(b64.length());
		size_t got = 0;
		if (CryptoCore::b64_decode(png.ptrw(), png.size(), &got, (const uint8_t *)b64.get_data(), b64.length()) != OK) {
			r_error = TTR("Could not write Unity's built-in white sprite.");
			return FAILED;
		}
		png.resize(got);
		err = _write_bytes(p_dest.path_join("assets/textures/_builtin_white.png"), png);
		if (err != OK) {
			r_error = TTR("Could not write Unity's built-in white sprite.");
			return err;
		}
		for (const String &guid : missing) {
			res_by_guid.insert(guid, "res://assets/textures/_builtin_white.png");
			if (!ppu_by_guid.has(guid)) {
				ppu_by_guid.insert(guid, 100);
			}
		}
	}
	bool needs_platformer = false;
	bool needs_move = false;
	for (int i = 0; i < p_project.scenes.size(); i++) {
		bool player = _scene_has_player(p_project.scenes[i]);
		bool playable = p_project.scenes[i].sprites > 0 || p_project.scenes[i].tiles > 0;
		if (player) {
			needs_platformer = true;
		}
		if (playable && !player) {
			needs_move = true;
		}
	}
	if (needs_platformer) {
		err = _write_text(p_dest.path_join("scripts/Platformer.gd"), String::utf8(UNITY_PLATFORMER));
		if (err != OK) {
			r_error = TTR("Could not write the Unity platformer script.");
			return err;
		}
	}
	if (needs_move) {
		err = _write_text(p_dest.path_join("scripts/Move.gd"), String::utf8(UNITY_MOVE));
		if (err != OK) {
			r_error = TTR("Could not write the Unity movement script.");
			return err;
		}
	}
	if (tetris) {
		err = _write_text(p_dest.path_join("scripts/TetrisPlay.gd"), String::utf8(UNITY_TETRIS));
		if (err != OK) {
			r_error = TTR("Could not write the Unity stand-in script.");
			return err;
		}
		err = _write_text(p_dest.path_join("scenes/Play.tscn"), String::utf8(UNITY_TETRIS_SCENE));
		if (err != OK) {
			r_error = TTR("Could not write the Unity stand-in scene.");
			return err;
		}
	}
	for (int i = 0; i < p_project.scenes.size(); i++) {
		String mode = "none";
		if (_scene_has_player(p_project.scenes[i])) {
			mode = "platformer";
		} else if (p_project.scenes[i].sprites > 0 || p_project.scenes[i].tiles > 0) {
			mode = "move";
		}
		err = _write_text(p_dest.path_join("scenes/" + _sanitize_file(p_project.scenes[i].name) + ".tscn"), _emit_scene(p_project.scenes[i], res_by_guid, p_project.is_2d, ppu_by_guid, mode));
		if (err != OK) {
			r_error = TTR("Could not write a Unity scene.");
			return err;
		}
	}
	Dictionary manifest;
	manifest["title"] = p_project.title;
	manifest["unityVersion"] = p_project.version;
	manifest["is2D"] = p_project.is_2d;
	Array scenes;
	for (int i = 0; i < p_project.scenes.size(); i++) {
		Dictionary scene;
		scene["name"] = p_project.scenes[i].name;
		scene["unityPath"] = p_project.scenes[i].unity_path;
		scene["nodes"] = p_project.scenes[i].stat_nodes;
		scene["sprites"] = p_project.scenes[i].sprites;
		scene["prefabs"] = p_project.scenes[i].prefabs;
		scenes.push_back(scene);
	}
	manifest["scenes"] = scenes;
	manifest["textures"] = p_project.texture_guids.size();
	Array warnings;
	for (int i = 0; i < p_project.warnings.size(); i++) {
		warnings.push_back(p_project.warnings[i]);
	}
	manifest["warnings"] = warnings;
	manifest["source"] = "unity";
	err = _write_text(p_dest.path_join("data/unity_manifest.json"), JSON::stringify(manifest, "  ", false) + "\n");
	if (err != OK) {
		r_error = TTR("Could not write the Unity manifest.");
		return err;
	}
	String scene_list;
	for (int i = 0; i < p_project.scenes.size(); i++) {
		if (i) {
			scene_list += ", ";
		}
		scene_list += p_project.scenes[i].name;
	}
	if (scene_list.is_empty()) {
		scene_list = "(none)";
	}
	String warning_block;
	if (!p_project.warnings.is_empty()) {
		warning_block = "## Warnings\n";
		for (int i = 0; i < p_project.warnings.size(); i++) {
			warning_block += "- " + p_project.warnings[i] + "\n";
		}
	}
	String notes = String("# ") + p_project.title + " — Unity → Blazium conversion\n\n" +
			"Generated by **EverythingToBlazium**.\n\n" +
			"## Source\n" +
			"- Unity " + (p_project.version.is_empty() ? String("unknown") : p_project.version) + "\n" +
			"- Mode: " + String(p_project.is_2d ? "2D (SpriteRenderer → Sprite2D)" : "3D (Node3D hierarchy)") + "\n" +
			"- Scenes: " + scene_list + "\n" +
			"- Textures copied: " + itos(p_project.texture_guids.size()) + "\n\n" +
			"## How to open\n" +
			"1. Open this folder in **Blazium** (or Godot 4.x).\n" +
			"2. Run main scene `" + main_scene.trim_prefix("res://") + "`.\n\n" +
			"## What was mapped\n" +
			"- GameObject + Transform / RectTransform → Node2D / Control\n" +
			"- SpriteRenderer → Sprite2D (texture via .meta GUID)\n" +
			"- Camera → Camera2D\n" +
			"- TMP / UI `m_text` → Label\n" +
			"- PrefabInstance → expanded one-level prefab subtree (name + transform + sprites)\n" +
			"- Tilemap cells → Sprite2D regions from the sprite `.meta` rect (Y flipped into Godot)\n" +
			"- BoxCollider2D and solid tiles → StaticBody2D in group `e2b_solid`\n\n" +
			"## Limitations (v0.1)\n" +
			"- C# scripts, Animator controllers, and 3D physics are not converted.\n" +
			"- Prefab nesting deeper than one expand pass is flattened to placeholders.\n" +
			"- A SpriteRenderer still uses the whole texture. Tilemap sprites use the sliced rect.\n" +
			"- Lighting, URP, and post-processing are skipped.\n\n" +
			warning_block;
	return _write_text(p_dest.path_join("CONVERT.md"), notes);
}

bool _is_unity_root(const String &p_dir) {
	if (!DirAccess::dir_exists_absolute(p_dir.path_join("Assets")) || !DirAccess::dir_exists_absolute(p_dir.path_join("ProjectSettings"))) {
		return false;
	}
	return FileAccess::exists(p_dir.path_join("ProjectSettings/ProjectVersion.txt")) || FileAccess::exists(p_dir.path_join("ProjectSettings/ProjectSettings.asset"));
}

bool _inside(const String &p_path, const String &p_ceiling) {
	if (p_ceiling.is_empty()) {
		return true;
	}
	String ceiling = p_ceiling.simplify_path();
	String path = p_path.simplify_path();
	return path == ceiling || path.begins_with(ceiling + "/");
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
		if (_is_unity_root(child)) {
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
	if (_is_unity_root(p_dir)) {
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
		if (_is_unity_root(current)) {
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
		r_error = TTR("Could not open the Unity project zip.");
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
				r_error = TTR("The Unity zip contains an unsafe path.");
				return ERR_FILE_CORRUPT;
			}
			String target = p_dest.path_join(name);
			if (name.ends_with("/")) {
				DirAccess::make_dir_recursive_absolute(target);
			} else if (info.uncompressed_size > 512 * 1024 * 1024) {
				unzClose(pkg);
				r_error = TTR("A file in the Unity zip is too large.");
				return ERR_FILE_CORRUPT;
			} else {
				PackedByteArray data;
				data.resize(info.uncompressed_size);
				unzOpenCurrentFile(pkg);
				int got = info.uncompressed_size == 0 ? 0 : unzReadCurrentFile(pkg, data.ptrw(), data.size());
				unzCloseCurrentFile(pkg);
				if (got < 0) {
					unzClose(pkg);
					r_error = TTR("Could not read a file from the Unity zip.");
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

} // namespace

Error convert_unity_project(const String &p_source, const String &p_destination, String &r_error) {
	String source = p_source.strip_edges();
	if (source.is_empty() || (!FileAccess::exists(source) && !DirAccess::dir_exists_absolute(source))) {
		r_error = TTR("Unity project was not found.");
		return ERR_FILE_NOT_FOUND;
	}
	Error temp_err = OK;
	Ref<DirAccess> temp;
	String root;
	if (!DirAccess::dir_exists_absolute(source) && source.get_extension().to_lower() == "zip") {
		temp = DirAccess::create_temp("e2b-unity", false, &temp_err);
		if (temp.is_null() || temp_err != OK) {
			r_error = TTR("Could not create a temporary folder for the Unity zip.");
			return temp_err == OK ? FAILED : temp_err;
		}
		String extracted = temp->get_current_dir();
		Error err = _extract_zip(source, extracted, r_error);
		if (err != OK) {
			return err;
		}
		root = _find_root(_unwrap_single_dir(extracted), extracted);
		if (root.is_empty()) {
			r_error = TTR("ZIP has no Unity project.");
			return ERR_FILE_UNRECOGNIZED;
		}
	} else {
		root = _find_root(source, String());
		if (root.is_empty()) {
			r_error = TTR("Not a Unity project (no Assets and ProjectSettings).");
			return ERR_FILE_UNRECOGNIZED;
		}
	}
	UnityProject project;
	project.root = root;
	_parse_project(project);
	Error err = _write_project(project, p_destination, r_error);
	if (err != OK) {
		return err;
	}
	if (!FileAccess::exists(p_destination.path_join("project.godot"))) {
		r_error = TTR("Unity import finished without writing project.godot.");
		return FAILED;
	}
	return OK;
}
