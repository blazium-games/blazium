/**************************************************************************/
/*  json_file.cpp                                                         */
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

#include "json_file.h"

#include "core/config/engine.h"
#include "core/io/file_access.h"
#include "core/object/class_db.h"

String JSONFile::strip_comments(const String &p_jsonc) {
	String out;
	const int len = p_jsonc.length();
	bool in_string = false;
	bool escaped = false;
	bool in_line_comment = false;
	bool in_block_comment = false;

	for (int i = 0; i < len; i++) {
		char32_t c = p_jsonc[i];
		char32_t next = (i + 1 < len) ? p_jsonc[i + 1] : 0;

		if (in_line_comment) {
			if (c == '\n') {
				in_line_comment = false;
				out += c;
			}
			continue;
		}
		if (in_block_comment) {
			if (c == '*' && next == '/') {
				in_block_comment = false;
				i++;
			} else if (c == '\n') {
				out += c;
			}
			continue;
		}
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
		} else if (c == '/' && next == '/') {
			in_line_comment = true;
			i++;
		} else if (c == '/' && next == '*') {
			in_block_comment = true;
			i++;
		} else {
			out += c;
		}
	}

	return out;
}

Dictionary JSONFile::validate_text(const String &p_text, bool p_allow_comments, bool p_is_jsonl) {
	Dictionary result;
	Ref<JSONFile> jf;
	jf.instantiate();
	Error err = jf->parse_text(p_text, p_allow_comments, p_is_jsonl);
	result["valid"] = (err == OK);
	result["error_line"] = jf->get_error_line();
	result["error_message"] = jf->get_error_message();
	return result;
}

String JSONFile::format_text(const String &p_text, const String &p_indent, bool p_sort_keys, bool p_allow_comments) {
	Ref<JSON> json;
	json.instantiate();
	const String input = p_allow_comments ? strip_comments(p_text) : p_text;
	Error err = json->parse(input, false);
	if (err != OK) {
		return String();
	}
	return JSON::stringify(json->get_data(), p_indent, p_sort_keys, false);
}

String JSONFile::minify_text(const String &p_text, bool p_allow_comments) {
	return format_text(p_text, "", false, p_allow_comments);
}

Error JSONFile::parse_text(const String &p_text, bool p_allow_comments, bool p_is_jsonl) {
	raw_text = p_text;
	last_error_message = String();
	last_error_line = 0;

	if (p_is_jsonl) {
		Array records;
		PackedStringArray lines = p_text.split("\n");
		for (int i = 0; i < lines.size(); i++) {
			String line = lines[i].strip_edges();
			if (line.is_empty()) {
				continue;
			}
			Ref<JSON> json;
			json.instantiate();
			Error err = json->parse(line, false);
			if (err != OK) {
				last_error_line = i + 1;
				last_error_message = json->get_error_message();
				return err;
			}
			records.push_back(json->get_data());
		}
		data = records;
		return OK;
	}

	Ref<JSON> json;
	json.instantiate();
	const String input = p_allow_comments ? strip_comments(p_text) : p_text;
	Error err = json->parse(input, true);
	if (err != OK) {
		last_error_line = json->get_error_line();
		last_error_message = json->get_error_message();
		return err;
	}
	data = json->get_data();
	return OK;
}

Error JSONFile::load_file(const String &p_path) {
	Error err = OK;
	String text = FileAccess::get_file_as_string(p_path, &err);
	if (err != OK) {
		last_error_message = vformat("Cannot open JSON file: %s", p_path);
		last_error_line = 0;
		return err;
	}
	const String ext = p_path.get_extension().to_lower();
	const bool allow_comments = (ext == "jsonc");
	const bool is_jsonl = (ext == "jsonl");
	return parse_text(text, allow_comments, is_jsonl);
}

Error JSONFile::save_file(const String &p_path, const String &p_indent, bool p_sort_keys) const {
	Error err = OK;
	Ref<FileAccess> f = FileAccess::open(p_path, FileAccess::WRITE, &err);
	if (err != OK || f.is_null()) {
		return err != OK ? err : ERR_CANT_CREATE;
	}
	const String ext = p_path.get_extension().to_lower();
	if (ext == "jsonl" && data.get_type() == Variant::ARRAY) {
		Array arr = data;
		for (int i = 0; i < arr.size(); i++) {
			f->store_line(JSON::stringify(arr[i], "", p_sort_keys, false));
		}
	} else {
		f->store_string(JSON::stringify(data, p_indent, p_sort_keys, false));
	}
	return OK;
}

bool JSONFile::has_path(const String &p_dot_path) const {
	if (p_dot_path.is_empty()) {
		return data.get_type() != Variant::NIL;
	}
	PackedStringArray parts = p_dot_path.split(".", false);
	Variant current = data;
	for (int i = 0; i < parts.size(); i++) {
		const String &part = parts[i];
		if (current.get_type() == Variant::DICTIONARY) {
			Dictionary dict = current;
			if (!dict.has(part)) {
				return false;
			}
			current = dict[part];
		} else if (current.get_type() == Variant::ARRAY && part.is_valid_int()) {
			Array arr = current;
			int idx = part.to_int();
			if (idx < 0 || idx >= arr.size()) {
				return false;
			}
			current = arr[idx];
		} else {
			return false;
		}
	}
	return true;
}

Variant JSONFile::get_value_at_path(const String &p_dot_path, const Variant &p_default) const {
	if (p_dot_path.is_empty()) {
		return data;
	}
	PackedStringArray parts = p_dot_path.split(".", false);
	Variant current = data;
	for (int i = 0; i < parts.size(); i++) {
		const String &part = parts[i];
		if (current.get_type() == Variant::DICTIONARY) {
			Dictionary dict = current;
			if (!dict.has(part)) {
				return p_default;
			}
			current = dict[part];
		} else if (current.get_type() == Variant::ARRAY && part.is_valid_int()) {
			Array arr = current;
			int idx = part.to_int();
			if (idx < 0 || idx >= arr.size()) {
				return p_default;
			}
			current = arr[idx];
		} else {
			return p_default;
		}
	}
	return current;
}

bool JSONFile::set_value_at_path(const String &p_dot_path, const Variant &p_value) {
	if (p_dot_path.is_empty()) {
		data = p_value;
		return true;
	}
	PackedStringArray parts = p_dot_path.split(".", false);
	if (parts.is_empty()) {
		return false;
	}
	if (data.get_type() != Variant::DICTIONARY) {
		data = Dictionary();
	}
	Dictionary current = data;
	for (int i = 0; i < parts.size() - 1; i++) {
		const String &part = parts[i];
		if (!current.has(part) || current[part].get_type() != Variant::DICTIONARY) {
			current[part] = Dictionary();
		}
		current = current[part];
	}
	current[parts[parts.size() - 1]] = p_value;
	return true;
}

void JSONFile::_bind_methods() {
	ClassDB::bind_static_method("JSONFile", D_METHOD("strip_comments", "jsonc"), &JSONFile::strip_comments);
	ClassDB::bind_static_method("JSONFile", D_METHOD("validate_text", "text", "allow_comments", "is_jsonl"), &JSONFile::validate_text, DEFVAL(false), DEFVAL(false));
	ClassDB::bind_static_method("JSONFile", D_METHOD("format_text", "text", "indent", "sort_keys", "allow_comments"), &JSONFile::format_text, DEFVAL("\t"), DEFVAL(false), DEFVAL(false));
	ClassDB::bind_static_method("JSONFile", D_METHOD("minify_text", "text", "allow_comments"), &JSONFile::minify_text, DEFVAL(false));

	ClassDB::bind_method(D_METHOD("parse_text", "text", "allow_comments", "is_jsonl"), &JSONFile::parse_text, DEFVAL(false), DEFVAL(false));
	ClassDB::bind_method(D_METHOD("load_file", "path"), &JSONFile::load_file);
	ClassDB::bind_method(D_METHOD("save_file", "path", "indent", "sort_keys"), &JSONFile::save_file, DEFVAL("\t"), DEFVAL(false));

	ClassDB::bind_method(D_METHOD("get_data"), &JSONFile::get_data);
	ClassDB::bind_method(D_METHOD("set_data", "data"), &JSONFile::set_data);
	ClassDB::bind_method(D_METHOD("get_raw_text"), &JSONFile::get_raw_text);
	ClassDB::bind_method(D_METHOD("get_error_message"), &JSONFile::get_error_message);
	ClassDB::bind_method(D_METHOD("get_error_line"), &JSONFile::get_error_line);

	ClassDB::bind_method(D_METHOD("has_path", "dot_path"), &JSONFile::has_path);
	ClassDB::bind_method(D_METHOD("get_value_at_path", "dot_path", "default_value"), &JSONFile::get_value_at_path, DEFVAL(Variant()));
	ClassDB::bind_method(D_METHOD("set_value_at_path", "dot_path", "value"), &JSONFile::set_value_at_path);

	ADD_PROPERTY(PropertyInfo(Variant::NIL, "data", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NIL_IS_VARIANT), "set_data", "get_data");
}

// ResourceFormatLoaderJSONExtended / ResourceFormatSaverJSONExtended

Ref<Resource> ResourceFormatLoaderJSONExtended::load(const String &p_path, const String &p_original_path, Error *r_error, bool p_use_sub_threads, float *r_progress, CacheMode p_cache_mode) {
	if (r_error) {
		*r_error = ERR_FILE_CANT_OPEN;
	}
	Error err = OK;
	String text = FileAccess::get_file_as_string(p_path, &err);
	if (err != OK) {
		if (r_error) {
			*r_error = err;
		}
		return Ref<Resource>();
	}

	Ref<JSON> json;
	json.instantiate();
	// Store original source text for editor editing before overriding parsed data.
	json->parse(text, true);

	const String ext = p_path.get_extension().to_lower();
	if (ext == "jsonc") {
		Ref<JSONFile> jf;
		jf.instantiate();
		Error parse_err = jf->parse_text(text, true, false);
		if (parse_err != OK) {
			ERR_PRINT(vformat("Error parsing JSONC file at '%s', on line %d: %s", p_path, jf->get_error_line(), jf->get_error_message()));
			if (!Engine::get_singleton()->is_editor_hint()) {
				if (r_error) {
					*r_error = parse_err;
				}
				return Ref<Resource>();
			}
		} else {
			json->set_data(jf->get_data());
		}
	} else if (ext == "jsonl") {
		Ref<JSONFile> jf;
		jf.instantiate();
		Error parse_err = jf->parse_text(text, false, true);
		if (parse_err != OK) {
			ERR_PRINT(vformat("Error parsing JSONL file at '%s', on line %d: %s", p_path, jf->get_error_line(), jf->get_error_message()));
			if (!Engine::get_singleton()->is_editor_hint()) {
				if (r_error) {
					*r_error = parse_err;
				}
				return Ref<Resource>();
			}
		} else {
			json->set_data(jf->get_data());
		}
	}
	if (r_error) {
		*r_error = OK;
	}
	return json;
}

void ResourceFormatLoaderJSONExtended::get_recognized_extensions(List<String> *p_extensions) const {
	p_extensions->push_back("jsonc");
	p_extensions->push_back("jsonl");
}

bool ResourceFormatLoaderJSONExtended::handles_type(const String &p_type) const {
	return p_type == "JSON";
}

String ResourceFormatLoaderJSONExtended::get_resource_type(const String &p_path) const {
	const String ext = p_path.get_extension().to_lower();
	if (ext == "jsonc" || ext == "jsonl") {
		return "JSON";
	}
	return "";
}

Error ResourceFormatSaverJSONExtended::save(const Ref<Resource> &p_resource, const String &p_path, uint32_t p_flags) {
	Ref<JSON> json = p_resource;
	ERR_FAIL_COND_V(json.is_null(), ERR_INVALID_PARAMETER);

	String source = json->get_parsed_text().is_empty() ? JSON::stringify(json->get_data(), "\t", false, true) : json->get_parsed_text();
	Error err = OK;
	Ref<FileAccess> file = FileAccess::open(p_path, FileAccess::WRITE, &err);
	ERR_FAIL_COND_V_MSG(err != OK || file.is_null(), err != OK ? err : ERR_CANT_CREATE, vformat("Cannot save JSON file '%s'.", p_path));
	file->store_string(source);
	return OK;
}

void ResourceFormatSaverJSONExtended::get_recognized_extensions(const Ref<Resource> &p_resource, List<String> *p_extensions) const {
	if (Object::cast_to<JSON>(p_resource.ptr())) {
		p_extensions->push_back("jsonc");
		p_extensions->push_back("jsonl");
	}
}

bool ResourceFormatSaverJSONExtended::recognize(const Ref<Resource> &p_resource) const {
	return p_resource->get_class_name() == "JSON";
}
