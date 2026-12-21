/**************************************************************************/
/*  rpgmaker_convert.cpp                                                  */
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
/* RPG Maker, including RPG Maker MV and RPG Maker MZ, is a trademark     */
/* of Gotcha Gotcha Games Inc. Blazium is not affiliated with,            */
/* sponsored by, or endorsed by Gotcha Gotcha Games Inc. or KADOKAWA.     */
/**************************************************************************/

#include "rpgmaker_convert.h"

#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "core/io/json.h"
#include "core/io/zip_io.h"
#include "core/math/math_funcs.h"
#include "core/templates/hash_map.h"

namespace {

#include "rpgmaker_templates.inc"

const int TILE_C = 256;
const int TILE_D = 512;
const int TILE_E = 768;
const int TILE_A5 = 1536;
const int TILE_A1 = 2048;
const int TILE_A2 = 2816;
const int TILE_A3 = 4352;
const int TILE_A4 = 5888;
const int TILE_MAX = 8192;
const int SHEET_A1 = 0;
const int SHEET_A2 = 1;
const int SHEET_A3 = 2;
const int SHEET_A4 = 3;
const int SHEET_A5 = 4;
const int SHEET_B = 5;

struct AtlasCell {
	int sheet = 0;
	int col = 0;
	int row = 0;
};

struct SheetInfo {
	int index = 0;
	String name;
	String res;
	int width = 0;
	int height = 0;
};

bool _keep_command(int p_code) {
	switch (p_code) {
		case 0:
		case 101:
		case 102:
		case 108:
		case 111:
		case 121:
		case 122:
		case 123:
		case 201:
		case 401:
		case 402:
		case 404:
		case 411:
		case 412:
			return true;
		default:
			return false;
	}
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

int _int(const Variant &p_value, int p_fallback = 0) {
	return (int)_num(p_value, p_fallback);
}

bool _truthy(const Variant &p_value) {
	switch (p_value.get_type()) {
		case Variant::NIL:
			return false;
		case Variant::BOOL:
			return p_value;
		case Variant::INT:
			return (int64_t)p_value != 0;
		case Variant::FLOAT:
			return (double)p_value != 0.0 && Math::is_finite((double)p_value);
		case Variant::STRING:
			return !String(p_value).is_empty();
		default:
			return true;
	}
}

String _as_string(const Variant &p_value) {
	if (p_value.get_type() == Variant::NIL) {
		return String();
	}
	if (p_value.get_type() == Variant::STRING) {
		return p_value;
	}
	return String(p_value);
}

Array _as_array(const Variant &p_value) {
	if (p_value.get_type() == Variant::ARRAY) {
		return p_value;
	}
	return Array();
}

String _escape(const String &p_text) {
	return p_text.replace("\\", "\\\\").replace("\"", "\\\"");
}

String _pad3(int p_id) {
	String text = itos(p_id);
	while (text.length() < 3) {
		text = "0" + text;
	}
	return text;
}

String _read_text(const String &p_path) {
	if (!FileAccess::exists(p_path)) {
		return String();
	}
	return FileAccess::get_file_as_string(p_path);
}

String _strip_conflicts(const String &p_text) {
	if (!p_text.contains("<<<<<<<")) {
		return p_text;
	}
	Vector<String> lines = p_text.split("\n", true);
	String out;
	bool in_conflict = false;
	bool skip = false;
	for (int i = 0; i < lines.size(); i++) {
		const String &line = lines[i];
		if (line.begins_with("<<<<<<<")) {
			in_conflict = true;
			skip = false;
			continue;
		}
		if (in_conflict && line.begins_with("=======")) {
			skip = true;
			continue;
		}
		if (in_conflict && line.begins_with(">>>>>>>")) {
			in_conflict = false;
			skip = false;
			continue;
		}
		if (!skip) {
			out += line;
			out += "\n";
		}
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
	text = _strip_conflicts(text);
	return JSON::parse_string(text);
}

bool _png_size(const String &p_path, int &r_width, int &r_height) {
	Ref<FileAccess> file = FileAccess::open(p_path, FileAccess::READ);
	if (file.is_null()) {
		return false;
	}
	uint8_t buf[24];
	if (file->get_buffer(buf, 24) < 24) {
		return false;
	}
	if (buf[1] != 'P' || buf[2] != 'N' || buf[3] != 'G') {
		return false;
	}
	r_width = (buf[16] << 24) | (buf[17] << 16) | (buf[18] << 8) | buf[19];
	r_height = (buf[20] << 24) | (buf[21] << 16) | (buf[22] << 8) | buf[23];
	return true;
}

String _find_image(const String &p_dir, const String &p_name) {
	String direct = p_dir.path_join(p_name + ".png");
	if (FileAccess::exists(direct)) {
		return direct;
	}
	Ref<DirAccess> dir = DirAccess::open(p_dir);
	if (dir.is_null()) {
		return String();
	}
	String want = (p_name + ".png").to_lower();
	dir->list_dir_begin();
	for (String name = dir->get_next(); !name.is_empty(); name = dir->get_next()) {
		if (!dir->current_is_dir() && name.to_lower() == want) {
			dir->list_dir_end();
			return p_dir.path_join(name);
		}
	}
	dir->list_dir_end();
	return String();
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

String _icon(const String &p_letter) {
	return String("<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"128\" height=\"128\" viewBox=\"0 0 128 128\">\n") +
			"  <rect width=\"128\" height=\"128\" rx=\"24\" fill=\"#1a1a2e\"/>\n" +
			"  <circle cx=\"64\" cy=\"64\" r=\"36\" fill=\"#2563eb\"/>\n" +
			"  <text x=\"64\" y=\"74\" text-anchor=\"middle\" font-size=\"28\" fill=\"white\" font-family=\"sans-serif\">" + p_letter + "</text>\n" +
			"</svg>\n";
}

bool _load_table(const Variant &p_value, Vector<Vector<Vector2i>> &r_table) {
	if (p_value.get_type() != Variant::ARRAY) {
		return false;
	}
	Array shapes = p_value;
	for (int i = 0; i < shapes.size(); i++) {
		Vector<Vector2i> row;
		Array pairs = _as_array(shapes[i]);
		for (int j = 0; j < pairs.size(); j++) {
			Array xy = _as_array(pairs[j]);
			int x = xy.size() > 0 ? _int(xy[0]) : 0;
			int y = xy.size() > 1 ? _int(xy[1]) : 0;
			row.push_back(Vector2i(x, y));
		}
		r_table.push_back(row);
	}
	return !r_table.is_empty();
}

struct AutoTables {
	Vector<Vector<Vector2i>> floor;
	Vector<Vector<Vector2i>> wall;
	Vector<Vector<Vector2i>> waterfall;
	bool ok = false;
};

AutoTables _autotiles() {
	AutoTables tables;
	Variant parsed = JSON::parse_string(String::utf8(RPG_AUTOTILES));
	if (parsed.get_type() != Variant::DICTIONARY) {
		return tables;
	}
	Dictionary data = parsed;
	_load_table(data.get("floor", Variant()), tables.floor);
	_load_table(data.get("wall", Variant()), tables.wall);
	_load_table(data.get("waterfall", Variant()), tables.waterfall);
	tables.ok = !tables.floor.is_empty() && !tables.wall.is_empty() && !tables.waterfall.is_empty();
	return tables;
}

bool _tile_atlas(int p_id, AtlasCell &r_cell) {
	if (p_id <= 0 || p_id >= TILE_A1) {
		return false;
	}
	if (p_id >= 1024 && p_id < TILE_A5) {
		return false;
	}
	r_cell.sheet = p_id >= TILE_A5 ? SHEET_A5 : SHEET_B + p_id / 256;
	r_cell.col = ((p_id / 128) % 2) * 8 + (p_id % 8);
	r_cell.row = ((p_id % 256) / 8) % 16;
	return true;
}

bool _autotile_quarters(int p_id, const AutoTables &p_tables, Vector<AtlasCell> &r_cells) {
	if (p_id < TILE_A1 || p_id >= TILE_MAX) {
		return false;
	}
	int kind = (p_id - TILE_A1) / 48;
	int shape = (p_id - TILE_A1) % 48;
	int tx = kind % 8;
	int ty = kind / 8;
	int sheet = SHEET_A2;
	int bx = 0;
	int by = 0;
	const Vector<Vector<Vector2i>> *table = &p_tables.floor;
	if (p_id < TILE_A2) {
		sheet = SHEET_A1;
		if (kind == 0) {
			by = 0;
		} else if (kind == 1) {
			by = 3;
		} else if (kind == 2) {
			bx = 6;
		} else if (kind == 3) {
			bx = 6;
			by = 3;
		} else {
			bx = (tx / 4) * 8;
			by = ty * 6 + ((tx / 2) % 2) * 3;
			if (kind % 2 == 1) {
				bx += 6;
				table = &p_tables.waterfall;
			}
		}
	} else if (p_id < TILE_A3) {
		sheet = SHEET_A2;
		bx = tx * 2;
		by = (ty - 2) * 3;
	} else if (p_id < TILE_A4) {
		sheet = SHEET_A3;
		bx = tx * 2;
		by = (ty - 6) * 2;
		table = &p_tables.wall;
	} else {
		sheet = SHEET_A4;
		by = (int)Math::floor((ty - 10) * 2.5 + (ty % 2 == 1 ? 0.5 : 0.0));
		bx = tx * 2;
		if (ty % 2 == 1) {
			table = &p_tables.wall;
		}
	}
	if (shape < 0 || shape >= table->size()) {
		return false;
	}
	const Vector<Vector2i> &row = (*table)[shape];
	for (int i = 0; i < row.size(); i++) {
		AtlasCell cell;
		cell.sheet = sheet;
		cell.col = bx * 2 + row[i].x;
		cell.row = by * 2 + row[i].y;
		r_cells.push_back(cell);
	}
	return !r_cells.is_empty();
}

int _place_tile(Array &r_layer, int p_x, int p_y, int p_tile, const HashMap<int, int> &p_slots, const Vector<SheetInfo> &p_sheets, int p_tile_size, const AutoTables &p_tables) {
	Vector<AtlasCell> quarters;
	if (_autotile_quarters(p_tile, p_tables, quarters)) {
		int placed = 0;
		for (int i = 0; i < quarters.size(); i++) {
			const int *slot = p_slots.getptr(quarters[i].sheet);
			if (!slot || *slot < 0 || *slot >= p_sheets.size()) {
				continue;
			}
			const SheetInfo &image = p_sheets[*slot];
			int half = MAX(1, p_tile_size / 2);
			int columns = half > 0 ? image.width / half : 0;
			int rows = half > 0 ? image.height / half : 0;
			if (quarters[i].col < 0 || quarters[i].row < 0 || quarters[i].col >= columns || quarters[i].row >= rows) {
				continue;
			}
			Array cell;
			cell.push_back(p_x * 2 + (i % 2));
			cell.push_back(p_y * 2 + i / 2);
			cell.push_back(*slot);
			cell.push_back(quarters[i].col);
			cell.push_back(quarters[i].row);
			cell.push_back(1);
			r_layer.push_back(cell);
			placed++;
		}
		return placed ? 1 : 0;
	}
	AtlasCell cell;
	if (!_tile_atlas(p_tile, cell)) {
		return 0;
	}
	const int *slot = p_slots.getptr(cell.sheet);
	if (!slot || *slot < 0 || *slot >= p_sheets.size()) {
		return 0;
	}
	const SheetInfo &image = p_sheets[*slot];
	int half = MAX(1, p_tile_size / 2);
	int columns = half > 0 ? image.width / half : 0;
	int rows = half > 0 ? image.height / half : 0;
	int col = cell.col * 2;
	int row = cell.row * 2;
	if (col < 0 || row < 0 || col + 1 >= columns || row + 1 >= rows) {
		return 0;
	}
	Array packed;
	packed.push_back(p_x * 2);
	packed.push_back(p_y * 2);
	packed.push_back(*slot);
	packed.push_back(col);
	packed.push_back(row);
	packed.push_back(2);
	r_layer.push_back(packed);
	return 1;
}

int _passage_mask(const Vector<int> &p_ids, const Array &p_flags) {
	int mask = 0;
	for (int bit = 1; bit <= 8; bit <<= 1) {
		for (int z = p_ids.size() - 1; z >= 0; z--) {
			int id = p_ids[z];
			if (!id) {
				continue;
			}
			int flag = id >= 0 && id < p_flags.size() ? _int(p_flags[id]) : 0;
			if (flag & 0x10) {
				continue;
			}
			if ((flag & bit) != 0) {
				mask |= bit;
			}
			break;
		}
	}
	return mask;
}

Dictionary _actor_by_id(const Array &p_actors, int p_id) {
	if (p_id >= 0 && p_id < p_actors.size() && p_actors[p_id].get_type() == Variant::DICTIONARY) {
		return p_actors[p_id];
	}
	for (int i = 0; i < p_actors.size(); i++) {
		if (p_actors[i].get_type() != Variant::DICTIONARY) {
			continue;
		}
		Dictionary actor = p_actors[i];
		if (_int(actor.get("id", Variant()), -1) == p_id) {
			return actor;
		}
	}
	return Dictionary();
}

struct BuiltMap {
	Dictionary map;
	int drawn = 0;
	int events = 0;
	Vector<String> warnings;
};

BuiltMap _build_map(const Dictionary &p_map, int p_id, const Array &p_infos, const Array &p_tilesets, int p_tile_size, const String &p_root, HashMap<String, String> &r_copied, Dictionary &r_characters, const String &p_dest, const AutoTables &p_tables, String &r_error, Error &r_err) {
	BuiltMap built;
	r_err = OK;
	String info_name;
	for (int i = 0; i < p_infos.size(); i++) {
		if (p_infos[i].get_type() != Variant::DICTIONARY) {
			continue;
		}
		Dictionary info = p_infos[i];
		if (_int(info.get("id", Variant()), -1) == p_id) {
			info_name = _as_string(info.get("name", Variant()));
			break;
		}
	}
	int tileset_id = _int(p_map.get("tilesetId", Variant()));
	Dictionary tileset;
	if (tileset_id >= 0 && tileset_id < p_tilesets.size() && p_tilesets[tileset_id].get_type() == Variant::DICTIONARY) {
		tileset = p_tilesets[tileset_id];
	}
	Array names = _as_array(tileset.get("tilesetNames", Variant()));
	Array flags = _as_array(tileset.get("flags", Variant()));
	Vector<SheetInfo> sheets;
	HashMap<int, int> slots;
	for (int i = 0; i < names.size(); i++) {
		String name = _as_string(names[i]);
		if (name.is_empty()) {
			continue;
		}
		String src = _find_image(p_root.path_join("img/tilesets"), name);
		if (src.is_empty()) {
			built.warnings.push_back("Tileset image img/tilesets/" + name + ".png was not found.");
			continue;
		}
		String res;
		if (const String *cached = r_copied.getptr(src)) {
			res = *cached;
		} else {
			String dest_rel = String("assets/img/tilesets/") + src.get_file();
			r_err = _copy_file(src, p_dest.path_join(dest_rel));
			if (r_err != OK) {
				r_error = TTR("Could not copy an RPG Maker tileset.");
				return built;
			}
			res = "res://" + dest_rel;
			r_copied.insert(src, res);
		}
		SheetInfo sheet;
		sheet.index = i;
		sheet.name = name;
		sheet.res = res;
		_png_size(src, sheet.width, sheet.height);
		slots.insert(i, sheets.size());
		sheets.push_back(sheet);
	}
	int width = _int(p_map.get("width", Variant()));
	int height = _int(p_map.get("height", Variant()));
	if (width <= 0) {
		width = 17;
	}
	if (height <= 0) {
		height = 13;
	}
	Array data = _as_array(p_map.get("data", Variant()));
	Array layer0;
	Array layer1;
	Array layer2;
	Array layer3;
	Array *layers_ptr[4] = { &layer0, &layer1, &layer2, &layer3 };
	Array block;
	for (int i = 0; i < width * height; i++) {
		block.push_back(0);
	}
	for (int y = 0; y < height; y++) {
		for (int x = 0; x < width; x++) {
			Vector<int> ids;
			for (int z = 0; z < 4; z++) {
				int index = (z * height + y) * width + x;
				int tile = index >= 0 && index < data.size() ? _int(data[index]) : 0;
				ids.push_back(tile);
				if (!tile) {
					continue;
				}
				built.drawn += _place_tile(*layers_ptr[z], x, y, tile, slots, sheets, p_tile_size, p_tables);
			}
			block[y * width + x] = _passage_mask(ids, flags);
		}
	}
	Array events_out;
	Array events = _as_array(p_map.get("events", Variant()));
	for (int i = 0; i < events.size(); i++) {
		if (events[i].get_type() != Variant::DICTIONARY) {
			continue;
		}
		Dictionary event = events[i];
		Array pages_out;
		Array pages = _as_array(event.get("pages", Variant()));
		for (int p = 0; p < pages.size(); p++) {
			if (pages[p].get_type() != Variant::DICTIONARY) {
				continue;
			}
			Dictionary page = pages[p];
			Dictionary image;
			if (page.get("image", Variant()).get_type() == Variant::DICTIONARY) {
				image = page["image"];
			}
			String character = _as_string(image.get("characterName", Variant()));
			if (!character.is_empty() && !r_characters.has(character)) {
				String src = _find_image(p_root.path_join("img/characters"), character);
				if (src.is_empty()) {
					built.warnings.push_back("Character image img/characters/" + character + ".png was not found.");
				} else {
					String res;
					if (const String *cached = r_copied.getptr(src)) {
						res = *cached;
					} else {
						String dest_rel = String("assets/img/characters/") + src.get_file();
						r_err = _copy_file(src, p_dest.path_join(dest_rel));
						if (r_err != OK) {
							r_error = TTR("Could not copy an RPG Maker character.");
							return built;
						}
						res = "res://" + dest_rel;
						r_copied.insert(src, res);
					}
					r_characters[character] = res;
				}
			}
			Dictionary conditions;
			if (page.get("conditions", Variant()).get_type() == Variant::DICTIONARY) {
				conditions = page["conditions"];
			}
			Dictionary cond_out;
			cond_out["switch1"] = _truthy(conditions.get("switch1Valid", Variant())) ? _int(conditions.get("switch1Id", Variant())) : 0;
			cond_out["switch2"] = _truthy(conditions.get("switch2Valid", Variant())) ? _int(conditions.get("switch2Id", Variant())) : 0;
			cond_out["variableId"] = _truthy(conditions.get("variableValid", Variant())) ? _int(conditions.get("variableId", Variant())) : 0;
			cond_out["variableValue"] = _truthy(conditions.get("variableValid", Variant())) ? _int(conditions.get("variableValue", Variant())) : 0;
			cond_out["selfSwitch"] = _truthy(conditions.get("selfSwitchValid", Variant())) ? _as_string(conditions.get("selfSwitchCh", Variant())) : String();
			cond_out["blocked"] = _truthy(conditions.get("itemValid", Variant())) || _truthy(conditions.get("actorValid", Variant()));
			Array list_out;
			Array list = _as_array(page.get("list", Variant()));
			for (int c = 0; c < list.size(); c++) {
				if (list[c].get_type() != Variant::DICTIONARY) {
					continue;
				}
				Dictionary cmd = list[c];
				int code = _int(cmd.get("code", Variant()));
				if (!_keep_command(code)) {
					continue;
				}
				Dictionary kept;
				kept["code"] = code;
				kept["indent"] = _int(cmd.get("indent", Variant()));
				kept["parameters"] = _as_array(cmd.get("parameters", Variant()));
				list_out.push_back(kept);
			}
			Dictionary page_out;
			page_out["trigger"] = _int(page.get("trigger", Variant()));
			page_out["priority"] = _int(page.get("priorityType", Variant()));
			page_out["through"] = _truthy(page.get("through", Variant()));
			int direction = _int(image.get("direction", Variant()));
			int pattern = _int(image.get("pattern", Variant()));
			page_out["direction"] = direction ? direction : 2;
			page_out["pattern"] = pattern ? pattern : 1;
			page_out["character"] = character;
			page_out["characterIndex"] = _int(image.get("characterIndex", Variant()));
			page_out["conditions"] = cond_out;
			page_out["list"] = list_out;
			pages_out.push_back(page_out);
		}
		Dictionary event_out;
		int fallback_id = events_out.size() + 1;
		event_out["id"] = _int(event.get("id", Variant()), fallback_id);
		event_out["name"] = _as_string(event.get("name", Variant()));
		event_out["x"] = _int(event.get("x", Variant()));
		event_out["y"] = _int(event.get("y", Variant()));
		event_out["pages"] = pages_out;
		events_out.push_back(event_out);
	}
	Array layers;
	layers.push_back(layer0);
	layers.push_back(layer1);
	layers.push_back(layer2);
	layers.push_back(layer3);
	Array sheet_out;
	for (int i = 0; i < sheets.size(); i++) {
		Dictionary sheet;
		sheet["path"] = sheets[i].res;
		sheet["name"] = sheets[i].name;
		sheet["width"] = sheets[i].width;
		sheet["height"] = sheets[i].height;
		sheet_out.push_back(sheet);
	}
	built.events = events_out.size();
	built.map["id"] = p_id;
	built.map["name"] = info_name.is_empty() ? String("Map") + itos(p_id) : info_name;
	built.map["width"] = width;
	built.map["height"] = height;
	built.map["sheets"] = sheet_out;
	built.map["layers"] = layers;
	built.map["block"] = block;
	built.map["events"] = events_out;
	return built;
}

struct RpgProject {
	String root;
	String edition = "mv";
	String title;
	int tile_size = 48;
	int start_map = 1;
	int start_x = 0;
	int start_y = 0;
	String character_name;
	int character_index = 0;
	Array map_infos;
	Array tilesets;
	Vector<int> map_ids;
	HashMap<int, Dictionary> maps;
	Vector<String> warnings;
};

void _collect_maps(RpgProject &r_project) {
	Vector<int> queue;
	queue.push_back(r_project.start_map);
	int cursor = 0;
	while (cursor < queue.size() && r_project.maps.size() < 20) {
		int id = queue[cursor++];
		if (!id || r_project.maps.has(id)) {
			continue;
		}
		Variant parsed = _read_json(r_project.root.path_join("data/Map" + _pad3(id) + ".json"));
		if (parsed.get_type() != Variant::DICTIONARY) {
			continue;
		}
		Dictionary map = parsed;
		r_project.maps.insert(id, map);
		r_project.map_ids.push_back(id);
		Array events = _as_array(map.get("events", Variant()));
		for (int i = 0; i < events.size(); i++) {
			if (events[i].get_type() != Variant::DICTIONARY) {
				continue;
			}
			Dictionary event = events[i];
			Array pages = _as_array(event.get("pages", Variant()));
			for (int p = 0; p < pages.size(); p++) {
				if (pages[p].get_type() != Variant::DICTIONARY) {
					continue;
				}
				Dictionary page = pages[p];
				Array list = _as_array(page.get("list", Variant()));
				for (int c = 0; c < list.size(); c++) {
					if (list[c].get_type() != Variant::DICTIONARY) {
						continue;
					}
					Dictionary cmd = list[c];
					if (_int(cmd.get("code", Variant())) != 201) {
						continue;
					}
					Array params = _as_array(cmd.get("parameters", Variant()));
					if (params.size() > 1 && _int(params[0]) == 0) {
						int dest = _int(params[1]);
						if (dest > 0 && !r_project.maps.has(dest)) {
							queue.push_back(dest);
						}
					}
				}
			}
		}
	}
}

void _parse_project(RpgProject &r_project, int p_edition) {
	r_project.edition = p_edition == 1 ? "mz" : "mv";
	Variant system_v = _read_json(r_project.root.path_join("data/System.json"));
	Dictionary system;
	if (system_v.get_type() == Variant::DICTIONARY) {
		system = system_v;
	}
	Variant actors_v = _read_json(r_project.root.path_join("data/Actors.json"));
	Array actors = _as_array(actors_v);
	Variant infos = _read_json(r_project.root.path_join("data/MapInfos.json"));
	if (infos.get_type() == Variant::ARRAY) {
		r_project.map_infos = infos;
	}
	Variant tilesets = _read_json(r_project.root.path_join("data/Tilesets.json"));
	if (tilesets.get_type() == Variant::ARRAY) {
		r_project.tilesets = tilesets;
	}
	String title = _as_string(system.get("gameTitle", Variant()));
	r_project.title = title.is_empty() ? r_project.root.get_file() : title;
	int tile = _int(system.get("tileSize", Variant()));
	r_project.tile_size = tile > 0 ? tile : 48;
	int start = _int(system.get("startMapId", Variant()));
	r_project.start_map = start > 0 ? start : 1;
	if (system.has("startX")) {
		r_project.start_x = _int(system["startX"]);
	}
	if (system.has("startY")) {
		r_project.start_y = _int(system["startY"]);
	}
	Array party = _as_array(system.get("partyMembers", Variant()));
	int actor_id = party.is_empty() ? 1 : _int(party[0], 1);
	Dictionary actor = _actor_by_id(actors, actor_id);
	if (!actor.is_empty()) {
		r_project.character_name = _as_string(actor.get("characterName", Variant()));
		r_project.character_index = _int(actor.get("characterIndex", Variant()));
	}
	_collect_maps(r_project);
	if (!r_project.maps.has(r_project.start_map)) {
		r_project.warnings.push_back("Starting map Map" + _pad3(r_project.start_map) + ".json was not found.");
	}
}

Error _write_project(RpgProject &p_project, const String &p_dest, String &r_error) {
	AutoTables tables = _autotiles();
	if (!tables.ok) {
		r_error = TTR("RPG Maker autotile tables are missing.");
		return ERR_INVALID_DATA;
	}
	HashMap<String, String> copied;
	Dictionary characters;
	auto remember = [&](const String &name) {
		if (name.is_empty() || characters.has(name)) {
			return OK;
		}
		String src = _find_image(p_project.root.path_join("img/characters"), name);
		if (src.is_empty()) {
			p_project.warnings.push_back("Character image img/characters/" + name + ".png was not found.");
			return OK;
		}
		String dest_rel = String("assets/img/characters/") + src.get_file();
		Error err = _copy_file(src, p_dest.path_join(dest_rel));
		if (err != OK) {
			r_error = TTR("Could not copy an RPG Maker character.");
			return err;
		}
		String res = "res://" + dest_rel;
		copied.insert(src, res);
		characters[name] = res;
		return OK;
	};
	Error err = remember(p_project.character_name);
	if (err != OK) {
		return err;
	}
	Dictionary maps_out;
	int drawn = 0;
	int event_count = 0;
	for (int i = 0; i < p_project.map_ids.size(); i++) {
		int id = p_project.map_ids[i];
		const Dictionary *map = p_project.maps.getptr(id);
		if (!map) {
			continue;
		}
		Error build_err = OK;
		BuiltMap built = _build_map(*map, id, p_project.map_infos, p_project.tilesets, p_project.tile_size, p_project.root, copied, characters, p_dest, tables, r_error, build_err);
		if (build_err != OK) {
			return build_err;
		}
		maps_out[itos(id)] = built.map;
		drawn += built.drawn;
		event_count += built.events;
		for (int w = 0; w < built.warnings.size(); w++) {
			p_project.warnings.push_back(built.warnings[w]);
		}
	}
	if (!p_project.maps.is_empty() && drawn == 0) {
		p_project.warnings.push_back("No map tiles mapped onto a tileset image.");
	}
	Dictionary start_map;
	bool has_start = false;
	if (maps_out.has(itos(p_project.start_map)) && maps_out[itos(p_project.start_map)].get_type() == Variant::DICTIONARY) {
		start_map = maps_out[itos(p_project.start_map)];
		has_start = true;
	} else if (!p_project.map_ids.is_empty() && maps_out.has(itos(p_project.map_ids[0]))) {
		start_map = maps_out[itos(p_project.map_ids[0])];
		has_start = true;
	}
	int width = has_start ? _int(start_map.get("width", Variant()), 17) : 17;
	int height = has_start ? _int(start_map.get("height", Variant()), 13) : 13;
	int start_x = CLAMP(p_project.start_x, 0, MAX(0, width - 1));
	int start_y = CLAMP(p_project.start_y, 0, MAX(0, height - 1));
	Dictionary payload;
	payload["title"] = p_project.title;
	payload["edition"] = p_project.edition;
	payload["tileSize"] = p_project.tile_size;
	payload["startMap"] = p_project.start_map;
	Array start;
	start.push_back(start_x);
	start.push_back(start_y);
	payload["start"] = start;
	Dictionary leader;
	leader["name"] = p_project.character_name;
	leader["index"] = p_project.character_index;
	leader["path"] = _as_string(characters.get(p_project.character_name, ""));
	payload["leader"] = leader;
	payload["characters"] = characters;
	payload["maps"] = maps_out;
	err = _write_text(p_dest.path_join("data/map.json"), JSON::stringify(payload, "", false) + "\n");
	if (err != OK) {
		r_error = TTR("Could not write RPG Maker map data.");
		return err;
	}
	err = _write_text(p_dest.path_join("scripts/MapPlay.gd"), String::utf8(RPG_MAP_PLAY));
	if (err != OK) {
		r_error = TTR("Could not write the RPG Maker play script.");
		return err;
	}
	err = _write_text(p_dest.path_join("scenes/Map.tscn"), String::utf8(RPG_MAP_TSCN));
	if (err != OK) {
		r_error = TTR("Could not write the RPG Maker map scene.");
		return err;
	}
	err = _write_text(p_dest.path_join("icon.svg"), _icon(p_project.edition == "mz" ? "MZ" : "MV"));
	if (err != OK) {
		r_error = TTR("Could not write the RPG Maker icon.");
		return err;
	}
	int view_w = MIN(1280, MAX(p_project.tile_size * width, 480));
	int view_h = MIN(720, MAX(p_project.tile_size * height, 320));
	String edition_label = p_project.edition == "mz" ? "RPG Maker MZ" : "RPG Maker MV";
	String project_text = String("; Engine configuration file — Blazium / Godot 4 compatible\n") +
			"; Generated by EverythingToBlazium from " + edition_label + " project \"" + p_project.title + "\"\n\n" +
			"config_version=5\n\n[application]\n\n" +
			"config/name=\"" + _escape(p_project.title) + "\"\n" +
			"config/description=\"Converted from " + edition_label + " by EverythingToBlazium\"\n" +
			"run/main_scene=\"res://scenes/Map.tscn\"\n" +
			"config/features=PackedStringArray(\"4.3\", \"Forward Plus\")\n" +
			"config/icon=\"res://icon.svg\"\n\n[display]\n\n" +
			"window/size/viewport_width=" + itos(view_w) + "\n" +
			"window/size/viewport_height=" + itos(view_h) + "\n\n[rendering]\n\n" +
			"renderer/rendering_method=\"forward_plus\"\n";
	err = _write_text(p_dest.path_join("project.godot"), project_text);
	if (err != OK) {
		r_error = TTR("Could not write project.godot.");
		return err;
	}
	Dictionary manifest;
	manifest["title"] = p_project.title;
	manifest["edition"] = p_project.edition;
	manifest["tileSize"] = p_project.tile_size;
	manifest["startMapId"] = p_project.start_map;
	manifest["maps"] = maps_out.size();
	manifest["tiles"] = drawn;
	manifest["events"] = event_count;
	manifest["character"] = p_project.character_name;
	Array warnings;
	for (int i = 0; i < p_project.warnings.size(); i++) {
		warnings.push_back(p_project.warnings[i]);
	}
	manifest["warnings"] = warnings;
	manifest["source"] = p_project.edition == "mz" ? "rpgmaker-mz" : "rpgmaker-mv";
	err = _write_text(p_dest.path_join("data/rpgmaker_manifest.json"), JSON::stringify(manifest, "  ", false) + "\n");
	if (err != OK) {
		r_error = TTR("Could not write the RPG Maker manifest.");
		return err;
	}
	String notes = String("# ") + p_project.title + " — " + edition_label + " → Blazium\n\n" +
			"Generated by **EverythingToBlazium**.\n\n" +
			"## How to play\n" +
			"1. Open this folder in Blazium.\n" +
			"2. Run `scenes/Map.tscn`.\n" +
			"3. Arrow keys walk. Space or Enter talks to the event you are facing, and advances text.\n\n" +
			"## What was mapped\n" +
			"- `" + edition_label + "` project \"" + p_project.title + "\"\n" +
			"- " + itos(maps_out.size()) + " map(s) reached from the start, including transfers\n" +
			"- Autotile shapes stored in the map data (floor, wall, and waterfall tables)\n" +
			"- Tileset passability, so walls block movement\n" +
			"- Show Text, Show Choices, Transfer Player, switches, variables, and simple If conditions\n" +
			"- Party leader and event character sheets\n\n" +
			"## Limitations\n" +
			"- Battles, plugins, move routes, and picture commands are not converted.\n" +
			"- Autotile animation stays on the first frame. Table (counter) tiles use the ground shape.\n" +
			"- Shadow and region layers are skipped.\n";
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
		r_error = TTR("Could not open the RPG Maker project zip.");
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
				r_error = TTR("The RPG Maker zip contains an unsafe path.");
				return ERR_FILE_CORRUPT;
			}
			String target = p_dest.path_join(name);
			if (name.ends_with("/")) {
				DirAccess::make_dir_recursive_absolute(target);
			} else if (info.uncompressed_size > 512 * 1024 * 1024) {
				unzClose(pkg);
				r_error = TTR("A file in the RPG Maker zip is too large.");
				return ERR_FILE_CORRUPT;
			} else {
				PackedByteArray data;
				data.resize(info.uncompressed_size);
				unzOpenCurrentFile(pkg);
				int got = info.uncompressed_size == 0 ? 0 : unzReadCurrentFile(pkg, data.ptrw(), data.size());
				unzCloseCurrentFile(pkg);
				if (got < 0) {
					unzClose(pkg);
					r_error = TTR("Could not read a file from the RPG Maker zip.");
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

int _classify(const String &p_dir) {
	if (!FileAccess::exists(p_dir.path_join("data/System.json"))) {
		return -1;
	}
	if (FileAccess::exists(p_dir.path_join("js/rmmz_core.js")) || FileAccess::exists(p_dir.path_join("js/rmmz_managers.js")) || FileAccess::exists(p_dir.path_join("game.rmmzproject"))) {
		return 1;
	}
	if (FileAccess::exists(p_dir.path_join("js/rpg_core.js")) || FileAccess::exists(p_dir.path_join("Game.rpgproject"))) {
		return 0;
	}
	return -1;
}

bool _inside(const String &p_path, const String &p_ceiling) {
	if (p_ceiling.is_empty()) {
		return true;
	}
	String ceiling = p_ceiling.simplify_path();
	String path = p_path.simplify_path();
	return path == ceiling || path.begins_with(ceiling + "/");
}

String _unique_child(const String &p_dir, int p_edition) {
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
		if (_classify(child) == p_edition) {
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

void _walk_down(const String &p_dir, int p_edition, int p_depth, String &r_found) {
	if (p_depth > 4) {
		return;
	}
	if (_classify(p_dir) == p_edition) {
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
		_walk_down(children[i], p_edition, p_depth + 1, r_found);
	}
}

String _find_root(const String &p_path, int p_edition, const String &p_ceiling) {
	String start = p_path;
	if (FileAccess::exists(p_path) && !DirAccess::dir_exists_absolute(p_path)) {
		start = p_path.get_base_dir();
	}
	String current = start;
	for (int i = 0; i < 8; i++) {
		if (_classify(current) == p_edition) {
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
	String unique = _unique_child(start, p_edition);
	if (!unique.is_empty()) {
		return unique;
	}
	String found;
	_walk_down(start, p_edition, 0, found);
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

Error convert_rpgmaker_project(const String &p_source, const String &p_destination, int p_edition, String &r_error) {
	String source = p_source.strip_edges();
	if (source.is_empty() || (!FileAccess::exists(source) && !DirAccess::dir_exists_absolute(source))) {
		r_error = TTR("RPG Maker project was not found.");
		return ERR_FILE_NOT_FOUND;
	}
	String label = p_edition == 1 ? "RPG Maker MZ" : "RPG Maker MV";
	Error temp_err = OK;
	Ref<DirAccess> temp;
	String root;
	if (!DirAccess::dir_exists_absolute(source) && source.get_extension().to_lower() == "zip") {
		temp = DirAccess::create_temp("e2b-rpgmaker", false, &temp_err);
		if (temp.is_null() || temp_err != OK) {
			r_error = vformat(TTR("Could not create a temporary folder for the %s zip."), label);
			return temp_err == OK ? FAILED : temp_err;
		}
		String extracted = temp->get_current_dir();
		Error err = _extract_zip(source, extracted, r_error);
		if (err != OK) {
			return err;
		}
		root = _find_root(_unwrap_single_dir(extracted), p_edition, extracted);
	} else {
		root = _find_root(source, p_edition, String());
	}
	if (root.is_empty()) {
		r_error = vformat(TTR("Not an %s project."), label);
		return ERR_FILE_UNRECOGNIZED;
	}
	RpgProject project;
	project.root = root;
	_parse_project(project, p_edition);
	Error err = _write_project(project, p_destination, r_error);
	if (err != OK) {
		return err;
	}
	if (!FileAccess::exists(p_destination.path_join("project.godot"))) {
		r_error = vformat(TTR("%s import finished without writing project.godot."), label);
		return FAILED;
	}
	return OK;
}
