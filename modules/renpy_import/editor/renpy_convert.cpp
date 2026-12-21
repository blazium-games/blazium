/**************************************************************************/
/*  renpy_convert.cpp                                                     */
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
/* Ren'Py is a registered trademark of its owner. Blazium is not          */
/* affiliated with, sponsored by, or endorsed by Ren'Py or its            */
/* developers.                                                            */
/**************************************************************************/

#include "renpy_convert.h"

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

#include "renpy_templates.inc"

namespace {

struct Branch {
	Dictionary test;
	Array lines;
};

struct Model {
	String root;
	String title;
	Vector<Dictionary> characters;
	HashSet<String> seen_characters;
	Dictionary labels;
	Dictionary variables;
	Dictionary image_defs;
	Vector<String> warnings;
};

struct RpyOrder {
	_FORCE_INLINE_ bool operator()(const String &a, const String &b) const {
		auto rank = [](const String &p) {
			String base = p.get_file();
			if (base == "script.rpy") {
				return 0;
			}
			if (base == "options.rpy") {
				return 2;
			}
			return 1;
		};
		int ra = rank(a);
		int rb = rank(b);
		if (ra == rb) {
			return a < b;
		}
		return ra < rb;
	}
};

Ref<RegExMatch> _match_at(const String &p_pattern, const String &p_text) {
	Ref<RegEx> re = RegEx::create_from_string(p_pattern);
	if (!re.is_valid() || !re->is_valid()) {
		return Ref<RegExMatch>();
	}
	Ref<RegExMatch> found = re->search(p_text);
	if (found.is_null() || found->get_start(0) != 0) {
		return Ref<RegExMatch>();
	}
	return found;
}

Ref<RegExMatch> _match_full(const String &p_pattern, const String &p_text) {
	Ref<RegExMatch> found = _match_at(p_pattern, p_text);
	if (found.is_null() || found->get_end(0) != p_text.length()) {
		return Ref<RegExMatch>();
	}
	return found;
}

String _sub_all(const String &p_pattern, const String &p_text) {
	Ref<RegEx> re = RegEx::create_from_string(p_pattern);
	if (!re.is_valid() || !re->is_valid()) {
		return p_text;
	}
	return re->sub(p_text, "", true);
}

int _indent(const String &p_line) {
	int i = 0;
	while (i < p_line.length()) {
		char32_t c = p_line[i];
		if (c != ' ' && c != '\t') {
			break;
		}
		i++;
	}
	return i;
}

String _unescape(String p_text) {
	return p_text.replace("\\\"", "\"").replace("\\n", "\n");
}

String _strip_show(const String &p_text) {
	String image = _sub_all("(?i)\\s+at\\s+.+$", p_text.strip_edges());
	return _sub_all("(?i)\\s+with\\s+\\w+$", image).strip_edges();
}

bool _literal(const String &p_text, Variant &r_value) {
	String text = p_text.strip_edges();
	if (text == "True" || text == "true") {
		r_value = true;
		return true;
	}
	if (text == "False" || text == "false") {
		r_value = false;
		return true;
	}
	if (text == "None" || text == "null") {
		r_value = Variant();
		return true;
	}
	if (_match_full("^-?\\d+$", text).is_valid()) {
		r_value = text.to_int();
		return true;
	}
	if (_match_full("^-?\\d+\\.\\d+$", text).is_valid()) {
		r_value = text.to_float();
		return true;
	}
	Ref<RegExMatch> quoted = _match_full("^[\"']([^\"']*)[\"']$", text);
	if (quoted.is_valid()) {
		r_value = quoted->get_string(1);
		return true;
	}
	return false;
}

Dictionary _condition(const String &p_source) {
	String text = p_source.strip_edges();
	Dictionary test;
	if (text == "True" || text == "true") {
		test["op"] = "true";
		return test;
	}
	if (text == "False" || text == "false" || text == "None" || text == "null") {
		test["op"] = "false";
		return test;
	}
	Ref<RegExMatch> neg = _match_full("^not\\s+([A-Za-z_]\\w*)$", text);
	if (neg.is_valid()) {
		test["op"] = "not";
		test["name"] = neg->get_string(1);
		return test;
	}
	if (_match_full("^[A-Za-z_]\\w*$", text).is_valid()) {
		test["op"] = "var";
		test["name"] = text;
		return test;
	}
	Ref<RegExMatch> cmp = _match_full("^([A-Za-z_]\\w*)\\s*(==|!=|<=|>=|<|>)\\s*(.+)$", text);
	if (cmp.is_valid()) {
		Variant value;
		if (_literal(cmp->get_string(3), value)) {
			test["op"] = "cmp";
			test["name"] = cmp->get_string(1);
			test["cmp"] = cmp->get_string(2);
			test["value"] = value;
			return test;
		}
	}
	test["op"] = "unknown";
	return test;
}

void _add_character(Model &p_model, const String &p_id, const String &p_name, const String &p_color) {
	if (p_model.seen_characters.has(p_id)) {
		return;
	}
	p_model.seen_characters.insert(p_id);
	Dictionary entry;
	entry["id"] = p_id;
	entry["name"] = p_name;
	if (!p_color.is_empty()) {
		entry["color"] = p_color;
	}
	p_model.characters.push_back(entry);
}

void _append_label(Model &p_model, const String &p_name, const Dictionary &p_line) {
	Array lines;
	if (p_model.labels.has(p_name)) {
		lines = p_model.labels[p_name];
	}
	lines.push_back(p_line);
	p_model.labels[p_name] = lines;
}

Dictionary _say(const String &p_speaker, const String &p_text) {
	Dictionary line;
	line["type"] = "say";
	line["speaker"] = p_speaker;
	line["text"] = _unescape(p_text);
	return line;
}

Dictionary _narration(const String &p_text) {
	Dictionary line;
	line["type"] = "narration";
	line["text"] = _unescape(p_text);
	return line;
}

int _parse_if(const Vector<String> &p_lines, int p_index, const String &p_if_line, const String &p_cond, Dictionary &r_line);

int _parse_menu(const Vector<String> &p_lines, int p_index, const String &p_menu_line, Dictionary &r_line) {
	Array choices;
	String prompt;
	String speaker;
	int menu_indent = _indent(p_menu_line);
	int i = p_index;
	while (i < p_lines.size()) {
		String raw = p_lines[i];
		int ind = _indent(raw);
		String text = raw.strip_edges();
		if (text.is_empty() || text.begins_with("#")) {
			i++;
			continue;
		}
		if (ind <= menu_indent && i > p_index) {
			break;
		}
		Ref<RegExMatch> speaker_line = _match_full("^([A-Za-z_]\\w*)\\s+\"(.*)\"\\s*$", text);
		if (speaker_line.is_valid() && prompt.is_empty() && !text.ends_with("\":")) {
			speaker = speaker_line->get_string(1);
			prompt = _unescape(speaker_line->get_string(2));
			i++;
			continue;
		}
		Ref<RegExMatch> prompt_line = _match_full("^\"(.*)\"\\s*$", text);
		if (prompt_line.is_valid() && prompt.is_empty() && !text.ends_with("\":")) {
			prompt = _unescape(prompt_line->get_string(1));
			i++;
			continue;
		}
		Ref<RegExMatch> choice_line = _match_full("^\"(.*)\"\\s*:\\s*$", text);
		if (choice_line.is_valid()) {
			String choice_text = _unescape(choice_line->get_string(1));
			int choice_indent = ind;
			i++;
			String jump;
			while (i < p_lines.size()) {
				String body = p_lines[i];
				int body_indent = _indent(body);
				String body_text = body.strip_edges();
				if (body_text.is_empty() || body_text.begins_with("#")) {
					i++;
					continue;
				}
				if (body_indent <= choice_indent) {
					break;
				}
				Ref<RegExMatch> jump_match = _match_at("^jump\\s+([A-Za-z_]\\w*)", body_text);
				if (jump_match.is_valid()) {
					jump = jump_match->get_string(1);
				}
				i++;
				while (i < p_lines.size() && _indent(p_lines[i]) > choice_indent) {
					i++;
				}
				break;
			}
			Dictionary choice;
			choice["text"] = choice_text;
			if (!jump.is_empty()) {
				choice["jump"] = jump;
			}
			choices.push_back(choice);
			continue;
		}
		i++;
	}
	r_line = Dictionary();
	r_line["type"] = "menu";
	r_line["choices"] = choices;
	if (!prompt.is_empty()) {
		r_line["text"] = prompt;
	}
	if (!speaker.is_empty()) {
		r_line["speaker"] = speaker;
	}
	return i;
}

int _parse_if(const Vector<String> &p_lines, int p_index, const String &p_if_line, const String &p_cond, Dictionary &r_line) {
	int if_indent = _indent(p_if_line);
	Vector<Branch> branches;
	Branch first;
	first.test = _condition(p_cond);
	branches.push_back(first);
	int i = p_index;
	while (i < p_lines.size()) {
		String raw = p_lines[i];
		String text = raw.strip_edges();
		int ind = _indent(raw);
		if (text.is_empty() || text.begins_with("#")) {
			i++;
			continue;
		}
		if (ind <= if_indent) {
			Ref<RegExMatch> elif_match = _match_full("^elif\\s+(.+):\\s*$", text);
			if (elif_match.is_valid() && ind == if_indent) {
				Branch next;
				next.test = _condition(elif_match->get_string(1));
				branches.push_back(next);
				i++;
				continue;
			}
			if (text == "else:" && ind == if_indent) {
				Branch next;
				Dictionary test;
				test["op"] = "else";
				next.test = test;
				branches.push_back(next);
				i++;
				continue;
			}
			break;
		}
		int current = branches.size() - 1;
		Ref<RegExMatch> nested = _match_full("^if\\s+(.+):\\s*$", text);
		if (nested.is_valid()) {
			Dictionary inner;
			i = _parse_if(p_lines, i + 1, raw, nested->get_string(1), inner);
			branches.write[current].lines.push_back(inner);
			continue;
		}
		Ref<RegExMatch> jump_match = _match_at("^jump\\s+([A-Za-z_]\\w*)", text);
		if (jump_match.is_valid()) {
			Dictionary line;
			line["type"] = "jump";
			line["target"] = jump_match->get_string(1);
			branches.write[current].lines.push_back(line);
			i++;
			continue;
		}
		Ref<RegExMatch> call_match = _match_at("^call\\s+([A-Za-z_]\\w*)", text);
		if (call_match.is_valid()) {
			Dictionary line;
			line["type"] = "call";
			line["target"] = call_match->get_string(1);
			branches.write[current].lines.push_back(line);
			i++;
			continue;
		}
		if (text == "return") {
			Dictionary line;
			line["type"] = "return";
			branches.write[current].lines.push_back(line);
			i++;
			continue;
		}
		if (text.begins_with("scene ")) {
			Dictionary line;
			line["type"] = "scene";
			line["image"] = _strip_show(text.substr(6));
			branches.write[current].lines.push_back(line);
			i++;
			continue;
		}
		if (text.begins_with("show ")) {
			Dictionary line;
			line["type"] = "show";
			line["image"] = _strip_show(text.substr(5));
			branches.write[current].lines.push_back(line);
			i++;
			continue;
		}
		if (text.begins_with("hide ")) {
			Dictionary line;
			line["type"] = "hide";
			line["image"] = text.substr(5).strip_edges();
			branches.write[current].lines.push_back(line);
			i++;
			continue;
		}
		Ref<RegExMatch> say_match = _match_full("^([A-Za-z_]\\w*)\\s+\"(.*?)\"(?:\\s+.*)?$", text);
		if (say_match.is_valid()) {
			branches.write[current].lines.push_back(_say(say_match->get_string(1), say_match->get_string(2)));
			i++;
			continue;
		}
		Ref<RegExMatch> narr_match = _match_full("^\"(.*)\"\\s*$", text);
		if (narr_match.is_valid()) {
			branches.write[current].lines.push_back(_narration(narr_match->get_string(1)));
			i++;
			continue;
		}
		i++;
	}
	Array out;
	for (int b = 0; b < branches.size(); b++) {
		Dictionary branch;
		branch["test"] = branches[b].test;
		branch["lines"] = branches[b].lines;
		out.push_back(branch);
	}
	r_line = Dictionary();
	r_line["type"] = "if";
	r_line["branches"] = out;
	return i;
}

Vector<String> _read_lines(const String &p_path) {
	Vector<String> out;
	Ref<FileAccess> file = FileAccess::open(p_path, FileAccess::READ);
	if (file.is_null()) {
		return out;
	}
	String text = file->get_as_utf8_string();
	if (!text.is_empty() && text[0] == 0xfeff) {
		text = text.substr(1);
	}
	text = text.replace("\r\n", "\n").replace("\r", "\n");
	if (text.is_empty()) {
		return out;
	}
	if (text.ends_with("\n")) {
		text = text.substr(0, text.length() - 1);
	}
	if (text.is_empty()) {
		out.push_back(String());
		return out;
	}
	PackedStringArray parts = text.split("\n", true);
	for (int i = 0; i < parts.size(); i++) {
		out.push_back(parts[i]);
	}
	return out;
}

void _parse_lines(Model &p_model, const Vector<String> &p_lines) {
	String current;
	int i = 0;
	while (i < p_lines.size()) {
		String raw = p_lines[i];
		String text = raw.strip_edges();
		i++;
		if (text.is_empty() || text.begins_with("#")) {
			continue;
		}
		if (text.begins_with("python:") || text.begins_with("init python:") || text.begins_with("screen ")) {
			int base = _indent(raw);
			while (i < p_lines.size()) {
				String skipped = p_lines[i].strip_edges();
				if (skipped.is_empty() || skipped.begins_with("#")) {
					i++;
					continue;
				}
				if (_indent(p_lines[i]) <= base) {
					break;
				}
				i++;
			}
			continue;
		}
		Ref<RegExMatch> character = _match_at("^define\\s+([A-Za-z_]\\w*)\\s*=\\s*Character\\(\\s*(?:_\\()?\\s*[\"']([^\"']+)[\"']\\s*(?:,\\s*color\\s*=\\s*[\"']([^\"']+)[\"'])?", text);
		if (character.is_valid()) {
			_add_character(p_model, character->get_string(1), character->get_string(2), character->get_string(3));
			continue;
		}
		Ref<RegExMatch> variable = _match_at("^(?:default|define)\\s+([A-Za-z_]\\w*)\\s*=\\s*(.+)$", text);
		if (variable.is_valid() && !text.contains("Character")) {
			Variant value;
			if (_literal(variable->get_string(2).strip_edges(), value) && !p_model.variables.has(variable->get_string(1))) {
				p_model.variables[variable->get_string(1)] = value;
			}
			continue;
		}
		Ref<RegExMatch> image = _match_full("^image\\s+(.+?)\\s*=\\s*[\"']([^\"']+)[\"']\\s*$", text);
		if (image.is_valid()) {
			p_model.image_defs[image->get_string(1).strip_edges()] = image->get_string(2);
			continue;
		}
		Ref<RegExMatch> label = _match_at("^label\\s+([A-Za-z_]\\w*)\\s*:", text);
		if (label.is_valid()) {
			current = label->get_string(1);
			Dictionary marker;
			marker["type"] = "label";
			marker["label"] = current;
			_append_label(p_model, current, marker);
			continue;
		}
		if (current.is_empty()) {
			current = "__top__";
		}
		Ref<RegExMatch> jump_match = _match_at("^jump\\s+([A-Za-z_]\\w*)", text);
		if (jump_match.is_valid()) {
			Dictionary line;
			line["type"] = "jump";
			line["target"] = jump_match->get_string(1);
			_append_label(p_model, current, line);
			continue;
		}
		Ref<RegExMatch> call_match = _match_at("^call\\s+([A-Za-z_]\\w*)", text);
		if (call_match.is_valid()) {
			Dictionary line;
			line["type"] = "call";
			line["target"] = call_match->get_string(1);
			_append_label(p_model, current, line);
			continue;
		}
		if (text == "return") {
			Dictionary line;
			line["type"] = "return";
			_append_label(p_model, current, line);
			continue;
		}
		Ref<RegExMatch> if_match = _match_full("^if\\s+(.+):\\s*$", text);
		if (if_match.is_valid()) {
			Dictionary branch;
			i = _parse_if(p_lines, i, raw, if_match->get_string(1), branch);
			_append_label(p_model, current, branch);
			continue;
		}
		if (text.begins_with("scene ")) {
			Dictionary line;
			line["type"] = "scene";
			line["image"] = _strip_show(text.substr(6));
			_append_label(p_model, current, line);
			continue;
		}
		if (text.begins_with("show ")) {
			Dictionary line;
			line["type"] = "show";
			line["image"] = _strip_show(text.substr(5));
			_append_label(p_model, current, line);
			continue;
		}
		if (text.begins_with("hide ")) {
			Dictionary line;
			line["type"] = "hide";
			line["image"] = text.substr(5).strip_edges();
			_append_label(p_model, current, line);
			continue;
		}
		if (text.begins_with("play ") || text.begins_with("stop ") || text.begins_with("queue ")) {
			Dictionary line;
			line["type"] = "play";
			line["text"] = text;
			_append_label(p_model, current, line);
			continue;
		}
		if (text == "menu:" || text.begins_with("menu ")) {
			Dictionary menu;
			i = _parse_menu(p_lines, i, raw, menu);
			_append_label(p_model, current, menu);
			continue;
		}
		Ref<RegExMatch> triple = _match_at("^([A-Za-z_]\\w*)\\s+\"\"\"(.*)$", text);
		if (triple.is_valid()) {
			String speaker = triple->get_string(1);
			String buf = triple->get_string(2);
			String body;
			int split_at = buf.find("\"\"\"");
			if (split_at >= 0) {
				body = buf.substr(0, split_at);
			} else {
				Vector<String> parts;
				parts.push_back(buf);
				while (i < p_lines.size()) {
					String next = p_lines[i];
					i++;
					int end = next.find("\"\"\"");
					if (end >= 0) {
						parts.push_back(next.substr(0, end));
						break;
					}
					parts.push_back(next);
				}
				body = "";
				for (int p = 0; p < parts.size(); p++) {
					if (p > 0) {
						body += "\n";
					}
					body += parts[p];
				}
			}
			_append_label(p_model, current, _say(speaker, body.strip_edges()));
			continue;
		}
		Ref<RegExMatch> say_match = _match_full("^([A-Za-z_]\\w*)\\s+\"(.*?)\"(?:\\s+.*)?$", text);
		if (say_match.is_valid()) {
			_append_label(p_model, current, _say(say_match->get_string(1), say_match->get_string(2)));
			continue;
		}
		Ref<RegExMatch> narr_match = _match_full("^\"(.*)\"\\s*$", text);
		if (narr_match.is_valid()) {
			_append_label(p_model, current, _narration(narr_match->get_string(1)));
		}
	}
}

bool _game_has_script(const String &p_game_dir) {
	Ref<DirAccess> game = DirAccess::open(p_game_dir);
	if (game.is_null()) {
		return false;
	}
	game->list_dir_begin();
	for (String name = game->get_next(); !name.is_empty(); name = game->get_next()) {
		if (game->current_is_dir()) {
			continue;
		}
		String ext = name.get_extension().to_lower();
		if (ext == "rpy" || ext == "rpyc" || ext == "rpa") {
			game->list_dir_end();
			return true;
		}
	}
	game->list_dir_end();
	return false;
}

bool _is_root(const String &p_dir) {
	return DirAccess::dir_exists_absolute(p_dir.path_join("game")) && _game_has_script(p_dir.path_join("game"));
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
		r_error = TTR("Could not open the Ren'Py project zip.");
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
				r_error = TTR("The Ren'Py zip contains an unsafe path.");
				return ERR_FILE_CORRUPT;
			}
			String target = p_dest.path_join(name);
			if (name.ends_with("/")) {
				DirAccess::make_dir_recursive_absolute(target);
			} else if (info.uncompressed_size > 512 * 1024 * 1024) {
				unzClose(pkg);
				r_error = TTR("A file in the Ren'Py zip is too large.");
				return ERR_FILE_CORRUPT;
			} else {
				PackedByteArray data;
				data.resize(info.uncompressed_size);
				unzOpenCurrentFile(pkg);
				int got = info.uncompressed_size == 0 ? 0 : unzReadCurrentFile(pkg, data.ptrw(), data.size());
				unzCloseCurrentFile(pkg);
				if (got < 0) {
					unzClose(pkg);
					r_error = TTR("Could not read a file from the Ren'Py zip.");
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

void _walk_files(const String &p_dir, const Vector<String> &p_skip_dirs, Vector<String> &r_files) {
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
		if (dir->current_is_dir()) {
			bool skip = false;
			for (const String &banned : p_skip_dirs) {
				if (name == banned) {
					skip = true;
					break;
				}
			}
			if (!skip) {
				children.push_back(p_dir.path_join(name));
			}
		} else {
			r_files.push_back(p_dir.path_join(name));
		}
	}
	dir->list_dir_end();
	for (const String &child : children) {
		_walk_files(child, p_skip_dirs, r_files);
	}
}

Vector<String> _script_files(const String &p_root) {
	Vector<String> files;
	Vector<String> skip;
	skip.push_back("tl");
	skip.push_back("cache");
	skip.push_back("__pycache__");
	_walk_files(p_root.path_join("game"), skip, files);
	Vector<String> scripts;
	for (const String &path : files) {
		String base = path.get_file();
		if (!base.ends_with(".rpy") || base == "screens.rpy" || base == "gui.rpy") {
			continue;
		}
		scripts.push_back(path);
	}
	scripts.sort_custom<RpyOrder>();
	return scripts;
}

String _title_from_options(const String &p_root) {
	String options = p_root.path_join("game/options.rpy");
	if (!FileAccess::exists(options)) {
		return String();
	}
	Ref<FileAccess> file = FileAccess::open(options, FileAccess::READ);
	if (file.is_null()) {
		return String();
	}
	String text = file->get_as_utf8_string();
	Ref<RegEx> re = RegEx::create_from_string("config\\.name\\s*=\\s*(?:_\\()?\\s*[\"']([^\"']+)[\"']");
	if (!re.is_valid() || !re->is_valid()) {
		return String();
	}
	Ref<RegExMatch> found = re->search(text);
	return found.is_valid() ? found->get_string(1) : String();
}

void _parse_project(Model &p_model) {
	Vector<String> scripts = _script_files(p_model.root);
	for (const String &path : scripts) {
		_parse_lines(p_model, _read_lines(path));
	}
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

bool _ext_is(const String &p_name, const char *const *p_exts) {
	String ext = String(".") + p_name.get_extension().to_lower();
	for (int i = 0; p_exts[i] != nullptr; i++) {
		if (ext == p_exts[i]) {
			return true;
		}
	}
	return false;
}

Dictionary _copy_assets(const String &p_root, const String &p_dest) {
	Dictionary image_map;
	const char *image_exts[] = { ".png", ".jpg", ".jpeg", ".webp", ".gif", nullptr };
	const char *audio_exts[] = { ".ogg", ".opus", ".mp3", ".wav", nullptr };
	String images = p_root.path_join("game/images");
	if (DirAccess::dir_exists_absolute(images)) {
		Vector<String> files;
		Vector<String> skip_dot_only;
		_walk_files(images, skip_dot_only, files);
		String prefix = images.trim_suffix("/") + "/";
		for (const String &src : files) {
			if (!_ext_is(src, image_exts) || !src.begins_with(prefix)) {
				continue;
			}
			String rel = src.substr(prefix.length());
			String target = p_dest.path_join("assets/images").path_join(rel);
			_copy_file(src, target);
			String stem = rel.get_basename().replace("/", " ");
			String res_path = String("res://assets/images/") + rel;
			image_map[stem] = res_path;
			image_map[stem.to_lower()] = res_path;
		}
	}
	Vector<String> audio_skip;
	audio_skip.push_back("cache");
	audio_skip.push_back("tl");
	Vector<String> game_files;
	_walk_files(p_root.path_join("game"), audio_skip, game_files);
	for (const String &src : game_files) {
		if (!_ext_is(src, audio_exts)) {
			continue;
		}
		_copy_file(src, p_dest.path_join("assets/audio").path_join(src.get_file()));
	}
	return image_map;
}

void _apply_image_defs(const Model &p_model, const String &p_dest, Dictionary &r_image_map) {
	String game = p_model.root.path_join("game").simplify_path();
	String game_prefix = game.trim_suffix("/") + "/";
	Array keys = p_model.image_defs.keys();
	for (int i = 0; i < keys.size(); i++) {
		String key = keys[i];
		String rel = String(p_model.image_defs[key]).replace("\\", "/");
		while (rel.begins_with("/")) {
			rel = rel.substr(1);
		}
		String src = game.path_join(rel).simplify_path();
		if (!FileAccess::exists(src) || !src.begins_with(game_prefix)) {
			continue;
		}
		String target_rel = rel.begins_with("images/") ? rel.substr(String("images/").length()) : rel.get_file();
		_copy_file(src, p_dest.path_join("assets/images").path_join(target_rel));
		String res_path = String("res://assets/images/") + target_rel.replace("\\", "/");
		r_image_map[key] = res_path;
		r_image_map[key.to_lower()] = res_path;
	}
}

bool _lines_playable(const Array &p_lines) {
	for (int i = 0; i < p_lines.size(); i++) {
		Dictionary line = p_lines[i];
		String kind = line.get("type", "");
		if (kind == "say" || kind == "narration" || kind == "menu" || kind == "scene" || kind == "show" || kind == "call") {
			return true;
		}
		if (kind == "if") {
			Array branches = line.get("branches", Array());
			for (int b = 0; b < branches.size(); b++) {
				Dictionary branch = branches[b];
				if (_lines_playable(branch.get("lines", Array()))) {
					return true;
				}
			}
		}
	}
	return false;
}

String _choose_start(const Dictionary &p_labels) {
	if (p_labels.has("start") && _lines_playable(p_labels["start"])) {
		return "start";
	}
	Array keys = p_labels.keys();
	for (int i = 0; i < keys.size(); i++) {
		String name = keys[i];
		if (name == "__top__") {
			continue;
		}
		if (_lines_playable(p_labels[name])) {
			return name;
		}
	}
	if (p_labels.has("__top__") && _lines_playable(p_labels["__top__"])) {
		return "__top__";
	}
	if (keys.is_empty()) {
		return "start";
	}
	return String(keys[0]);
}

String _godot_escape(String p_text) {
	return p_text.replace("\\", "\\\\").replace("\"", "\\\"");
}

Error _write_project(const Model &p_model, const String &p_dest, String &r_error) {
	Error err = DirAccess::make_dir_recursive_absolute(p_dest);
	if (err != OK && !DirAccess::dir_exists_absolute(p_dest)) {
		r_error = TTR("Could not create the Blazium project folder.");
		return err;
	}
	Dictionary image_map = _copy_assets(p_model.root, p_dest);
	_apply_image_defs(p_model, p_dest, image_map);
	Array characters;
	for (int i = 0; i < p_model.characters.size(); i++) {
		characters.push_back(p_model.characters[i]);
	}
	Array warnings;
	for (int i = 0; i < p_model.warnings.size(); i++) {
		warnings.push_back(p_model.warnings[i]);
	}
	Dictionary dialogue;
	dialogue["title"] = p_model.title;
	dialogue["characters"] = characters;
	dialogue["variables"] = p_model.variables;
	dialogue["start_label"] = _choose_start(p_model.labels);
	dialogue["labels"] = p_model.labels;
	dialogue["image_map"] = image_map;
	dialogue["warnings"] = warnings;
	dialogue["source"] = "renpy";
	dialogue["parser"] = "builtin";
	dialogue["renpy_version"] = "";
	err = _write_text(p_dest.path_join("data/dialogue.json"), JSON::stringify(dialogue, "  ", false) + "\n");
	if (err != OK) {
		r_error = TTR("Could not write the Ren'Py dialogue data.");
		return err;
	}
	err = _write_text(p_dest.path_join("scripts/DialogueRunner.gd"), String::utf8(DIALOGUE_RUNNER));
	if (err != OK) {
		r_error = TTR("Could not write the Ren'Py dialogue runner.");
		return err;
	}
	err = _write_text(p_dest.path_join("scenes/Main.tscn"), String::utf8(MAIN_TSCN));
	if (err != OK) {
		r_error = TTR("Could not write the Ren'Py main scene.");
		return err;
	}
	err = _write_text(p_dest.path_join("icon.svg"), String::utf8(ICON_SVG));
	if (err != OK) {
		r_error = TTR("Could not write the project icon.");
		return err;
	}
	String title = _godot_escape(p_model.title);
	String project = String("; Engine configuration file — Blazium / Godot 4 compatible\n") +
			"; Generated by the Ren'Py import module from \"" + title + "\"\n" +
			"; Parser: builtin \n\n" +
			"config_version=5\n\n" +
			"[application]\n\n" +
			"config/name=\"" + title + "\"\n" +
			"config/description=\"Imported from Ren'Py\"\n" +
			"run/main_scene=\"res://scenes/Main.tscn\"\n" +
			"config/features=PackedStringArray(\"4.3\", \"Forward Plus\")\n" +
			"config/icon=\"res://icon.svg\"\n\n" +
			"[display]\n\n" +
			"window/size/viewport_width=1280\n" +
			"window/size/viewport_height=720\n\n" +
			"[rendering]\n\n" +
			"renderer/rendering_method=\"forward_plus\"\n";
	err = _write_text(p_dest.path_join("project.godot"), project);
	if (err != OK) {
		r_error = TTR("Could not write project.godot.");
		return err;
	}
	String names;
	for (int i = 0; i < p_model.characters.size(); i++) {
		if (i > 0) {
			names += ", ";
		}
		names += String(p_model.characters[i].get("name", ""));
	}
	if (names.is_empty()) {
		names = "(none)";
	}
	String labels;
	Array keys = p_model.labels.keys();
	for (int i = 0; i < keys.size(); i++) {
		if (i > 0) {
			labels += ", ";
		}
		labels += String(keys[i]);
	}
	String warning_block;
	if (!p_model.warnings.is_empty()) {
		warning_block = "\n## Warnings\n";
		for (int i = 0; i < p_model.warnings.size(); i++) {
			warning_block += "- " + p_model.warnings[i] + "\n";
		}
	}
	String notes = String("# ") + p_model.title + " — Ren'Py → Blazium\n\n" +
			"Imported by the Blazium Ren'Py project importer.\n" +
			"Parser: builtin \n\n" +
			"## What was imported\n" +
			"- Characters: " + names + "\n" +
			"- Labels: " + labels + "\n" +
			"- Images: `assets/images/`\n" +
			"- Dialogue: `data/dialogue.json`\n\n" +
			"## How to open\n" +
			"1. Open this folder in Blazium.\n" +
			"2. Run `scenes/Main.tscn`.\n" +
			"3. Click or press Space to advance. Menus use on-screen buttons.\n" +
			warning_block;
	return _write_text(p_dest.path_join("CONVERT.md"), notes);
}

} // namespace

Error convert_renpy_project(const String &p_source, const String &p_destination, String &r_error) {
	String source = p_source.strip_edges();
	if (source.is_empty() || (!FileAccess::exists(source) && !DirAccess::dir_exists_absolute(source))) {
		r_error = TTR("Ren'Py project was not found.");
		return ERR_FILE_NOT_FOUND;
	}
	Error temp_err = OK;
	Ref<DirAccess> temp;
	String root;
	if (!DirAccess::dir_exists_absolute(source) && source.get_extension().to_lower() == "zip") {
		temp = DirAccess::create_temp("e2b-renpy", false, &temp_err);
		if (temp.is_null() || temp_err != OK) {
			r_error = TTR("Could not create a temporary folder for the Ren'Py zip.");
			return temp_err == OK ? FAILED : temp_err;
		}
		String extracted = temp->get_current_dir();
		Error err = _extract_zip(source, extracted, r_error);
		if (err != OK) {
			return err;
		}
		root = _find_root(extracted, extracted);
		if (root.is_empty()) {
			Ref<DirAccess> kids = DirAccess::open(extracted);
			if (kids.is_valid()) {
				kids->list_dir_begin();
				for (String name = kids->get_next(); !name.is_empty() && root.is_empty(); name = kids->get_next()) {
					if (name.begins_with(".") || !kids->current_is_dir()) {
						continue;
					}
					root = _find_root(extracted.path_join(name), extracted);
				}
				kids->list_dir_end();
			}
		}
		if (root.is_empty()) {
			r_error = TTR("ZIP has no Ren'Py project (game/*.rpy).");
			return ERR_FILE_UNRECOGNIZED;
		}
	} else {
		root = _find_root(source);
		if (root.is_empty()) {
			r_error = TTR("Not a Ren'Py project (no game/*.rpy).");
			return ERR_FILE_UNRECOGNIZED;
		}
	}
	Model model;
	model.root = root;
	String titled = _title_from_options(root);
	model.title = titled.is_empty() ? root.get_file() : titled;
	_parse_project(model);
	if (model.labels.is_empty()) {
		model.warnings.push_back("No labels were parsed.");
	}
	Error err = _write_project(model, p_destination, r_error);
	if (err != OK) {
		return err;
	}
	if (!FileAccess::exists(p_destination.path_join("project.godot"))) {
		r_error = TTR("Ren'Py import finished without writing project.godot.");
		return FAILED;
	}
	return OK;
}
