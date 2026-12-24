/**************************************************************************/
/*  yaml_emitter.cpp                                                      */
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

#include "yaml_emitter.h"

#include "core/crypto/crypto_core.h"
#include "core/io/resource.h"
#include "core/math/color.h"
#include "core/math/rect2.h"
#include "core/math/rect2i.h"
#include "core/math/vector2.h"
#include "core/math/vector2i.h"
#include "core/math/vector3.h"
#include "core/math/vector3i.h"
#include "core/math/vector4.h"
#include "core/math/vector4i.h"
#include "core/object/object.h"
#include "core/string/node_path.h"
#include "core/string/string_name.h"

namespace YAMLImpl {

static const int MAX_EMIT_DEPTH = 512;

bool EmitOptions::from_dictionary(const Dictionary &p_options, String &r_error) {
	for (const KeyValue<Variant, Variant> &kv : p_options) {
		String key = kv.key;
		const Variant &v = kv.value;
		if (key == "indent") {
			indent = CLAMP((int)v, 1, 9);
		} else if (key == "flow_level") {
			flow_level = (int)v;
		} else if (key == "sort_keys") {
			sort_keys = v;
		} else if (key == "quote_strings") {
			String s = String(v).to_lower();
			if (s == "auto") {
				quote_always = false;
			} else if (s == "always") {
				quote_always = true;
			} else {
				r_error = vformat("invalid option quote_strings = '%s' (expected \"auto\" or \"always\")", String(v));
				return false;
			}
		} else if (key == "line_width") {
			line_width = MAX(1, (int)v);
		}
	}
	return true;
}

class Emitter {
	const EmitOptions &opts;

public:
	String error;

	explicit Emitter(const EmitOptions &p_options) :
			opts(p_options) {}

	static String spaces(int p_count) {
		return String(" ").repeat(MAX(0, p_count));
	}

	static String format_float(double p_value, bool p_single_precision = false) {
		if (Math::is_nan(p_value)) {
			return ".nan";
		}
		if (Math::is_inf(p_value)) {
			return p_value > 0 ? ".inf" : "-.inf";
		}
		// Shortest text that reads back to the same value.
		String s = p_single_precision ? String::num_scientific((float)p_value) : String::num_scientific(p_value);
		if (s.find_char('.') < 0 && s.find_char('e') < 0 && s.find_char('E') < 0) {
			s += ".0";
		}
		return s;
	}

	static bool looks_like_non_string(const String &p_s) {
		// Values a YAML 1.2 (or 1.1) reader would not read back as text.
		String l = p_s.to_lower();
		if (l == "~" || l == "null" || l == "true" || l == "false" || l == "yes" || l == "no" || l == "on" || l == "off" || l == "y" || l == "n" || l == "<<" || l == "=") {
			return true;
		}
		if (l == ".inf" || l == "-.inf" || l == "+.inf" || l == ".nan") {
			return true;
		}
		char32_t c = p_s[0];
		if ((c >= '0' && c <= '9') || c == '-' || c == '+' || c == '.') {
			// Anything number-like (including 1_000, 0b101, 1e3, 12:30) is quoted.
			bool number_chars = true;
			for (int i = 0; i < p_s.length(); i++) {
				char32_t d = p_s[i];
				if (!((d >= '0' && d <= '9') || d == '.' || d == '-' || d == '+' || d == '_' || d == ':' || d == 'e' || d == 'E' || d == 'x' || d == 'X' || d == 'o' || d == 'b' || (d >= 'a' && d <= 'f') || (d >= 'A' && d <= 'F'))) {
					number_chars = false;
					break;
				}
			}
			if (number_chars) {
				return true;
			}
		}
		return false;
	}

	static bool needs_double_quotes(const String &p_s) {
		for (int i = 0; i < p_s.length(); i++) {
			char32_t c = p_s[i];
			// Anything YAML doesn't allow unescaped (control characters, C1
			// controls, surrogates, U+FFFE/U+FFFF), plus line separators.
			const bool printable = c == 0x09 || (c >= 0x20 && c <= 0x7E) || (c >= 0xA0 && c <= 0xD7FF) || (c >= 0xE000 && c <= 0xFFFD) || (c >= 0x10000 && c <= 0x10FFFF);
			if (!printable || c == 0x2028 || c == 0x2029 || c == 0xFEFF) {
				return true;
			}
		}
		return false;
	}

	static bool plain_is_safe(const String &p_s) {
		int n = p_s.length();
		if (n == 0) {
			return false;
		}
		if (looks_like_non_string(p_s)) {
			return false;
		}
		char32_t first = p_s[0];
		switch (first) {
			case '-':
			case '?':
			case ':':
			case ',':
			case '[':
			case ']':
			case '{':
			case '}':
			case '#':
			case '&':
			case '*':
			case '!':
			case '|':
			case '>':
			case '\'':
			case '"':
			case '%':
			case '@':
			case '`':
			case ' ':
			case '\t':
				return false;
			default:
				break;
		}
		char32_t last = p_s[n - 1];
		if (last == ' ' || last == '\t' || last == ':') {
			return false;
		}
		for (int i = 0; i < n; i++) {
			char32_t c = p_s[i];
			if (c == ',' || c == '[' || c == ']' || c == '{' || c == '}' || c == '\t') {
				return false;
			}
			if (c == ':' && i + 1 < n && p_s[i + 1] == ' ') {
				return false;
			}
			if (c == '#' && i > 0 && p_s[i - 1] == ' ') {
				return false;
			}
		}
		if (p_s.begins_with("...") || p_s.begins_with("---")) {
			return false;
		}
		return !needs_double_quotes(p_s);
	}

	static String double_quoted(const String &p_s) {
		String out = "\"";
		for (int i = 0; i < p_s.length(); i++) {
			char32_t c = p_s[i];
			switch (c) {
				case '"':
					out += "\\\"";
					break;
				case '\\':
					out += "\\\\";
					break;
				case '\n':
					out += "\\n";
					break;
				case '\t':
					out += "\\t";
					break;
				case '\r':
					out += "\\r";
					break;
				case 0x85:
					out += "\\N";
					break;
				case 0x2028:
					out += "\\L";
					break;
				case 0x2029:
					out += "\\P";
					break;
				default:
					if (c < 32 || (c >= 127 && c <= 0x9F)) {
						out += vformat("\\x%02X", (int)c);
					} else if (c == 0xFEFF || c == 0xFFFE || c == 0xFFFF || (c >= 0xD800 && c <= 0xDFFF)) {
						out += vformat("\\u%04X", (int)c);
					} else {
						out += c;
					}
					break;
			}
		}
		out += "\"";
		return out;
	}

	String scalar_string(const String &p_s) const {
		if (!opts.quote_always && plain_is_safe(p_s)) {
			return p_s;
		}
		return double_quoted(p_s);
	}

	static bool use_literal_block(const String &p_s) {
		if (p_s.find_char('\n') < 0) {
			return false;
		}
		if (needs_double_quotes(p_s.replace("\n", "").replace("\t", ""))) {
			return false; // Other control characters need escapes.
		}
		// Only line breaks: keep it simple and quote.
		String stripped = p_s.replace("\n", "");
		if (stripped.is_empty()) {
			return false;
		}
		// Lines ending in spaces before the end are fine in literal style, but a
		// string starting with a newline or with leading spaces needs an
		// indentation indicator, which we add below.
		return true;
	}

	String literal_block(const String &p_s, int p_content_col, int p_indicator) const {
		int trailing = 0;
		int n = p_s.length();
		while (trailing < n && p_s[n - 1 - trailing] == '\n') {
			trailing++;
		}
		String body = p_s.substr(0, n - trailing);
		Vector<String> lines = body.split("\n");
		String header = "|";
		bool needs_indicator = false;
		for (int i = 0; i < lines.size(); i++) {
			if (!lines[i].is_empty()) {
				needs_indicator = lines[i][0] == ' ';
				break;
			}
		}
		if (needs_indicator) {
			header += itos(p_indicator);
		}
		if (trailing == 0) {
			header += "-";
		} else if (trailing > 1) {
			header += "+";
		}
		String out = header + "\n";
		String pad = spaces(p_content_col);
		for (int i = 0; i < lines.size(); i++) {
			if (lines[i].is_empty()) {
				out += "\n";
			} else {
				out += pad + lines[i] + "\n";
			}
		}
		for (int i = 1; i < trailing; i++) {
			out += "\n";
		}
		return out;
	}

	bool is_collection(const Variant &p_value) const {
		switch (p_value.get_type()) {
			case Variant::DICTIONARY:
			case Variant::ARRAY:
			case Variant::PACKED_INT32_ARRAY:
			case Variant::PACKED_INT64_ARRAY:
			case Variant::PACKED_FLOAT32_ARRAY:
			case Variant::PACKED_FLOAT64_ARRAY:
			case Variant::PACKED_STRING_ARRAY:
			case Variant::PACKED_VECTOR2_ARRAY:
			case Variant::PACKED_VECTOR3_ARRAY:
			case Variant::PACKED_COLOR_ARRAY:
			case Variant::PACKED_VECTOR4_ARRAY:
				return true;
			default:
				return false;
		}
	}

	static Array as_array(const Variant &p_value) {
		// Packed arrays convert to a plain Array of their elements.
		Array a = p_value;
		return a;
	}

	bool collection_empty(const Variant &p_value) const {
		if (p_value.get_type() == Variant::DICTIONARY) {
			return ((Dictionary)p_value).is_empty();
		}
		return as_array(p_value).is_empty();
	}

	Array sorted_keys(const Dictionary &p_dict) const {
		Array keys = p_dict.keys();
		if (opts.sort_keys) {
			keys.sort();
		}
		return keys;
	}

	String number_list(const double *p_values, int p_count, bool p_ints, bool p_single_precision = sizeof(real_t) == 4) const {
		String out = "[";
		for (int i = 0; i < p_count; i++) {
			if (i > 0) {
				out += ", ";
			}
			out += p_ints ? itos((int64_t)p_values[i]) : format_float(p_values[i], p_single_precision);
		}
		return out + "]";
	}

	// Inline (flow-safe) representation of any value.
	String inline_value(const Variant &p_value, int p_depth) {
		if (p_depth > MAX_EMIT_DEPTH) {
			error = "the value is nested too deeply to write as YAML (or it contains itself)";
			return String();
		}
		switch (p_value.get_type()) {
			case Variant::NIL:
				return "null";
			case Variant::BOOL:
				return (bool)p_value ? "true" : "false";
			case Variant::INT:
				return itos((int64_t)p_value);
			case Variant::FLOAT:
				return format_float((double)p_value);
			case Variant::STRING:
				return scalar_string(p_value);
			case Variant::STRING_NAME:
				return "!StringName " + double_quoted(String(p_value));
			case Variant::NODE_PATH:
				return "!NodePath " + double_quoted(String(p_value));
			case Variant::VECTOR2: {
				Vector2 v = p_value;
				double d[2] = { v.x, v.y };
				return "!Vector2 " + number_list(d, 2, false);
			}
			case Variant::VECTOR2I: {
				Vector2i v = p_value;
				double d[2] = { (double)v.x, (double)v.y };
				return "!Vector2i " + number_list(d, 2, true);
			}
			case Variant::VECTOR3: {
				Vector3 v = p_value;
				double d[3] = { v.x, v.y, v.z };
				return "!Vector3 " + number_list(d, 3, false);
			}
			case Variant::VECTOR3I: {
				Vector3i v = p_value;
				double d[3] = { (double)v.x, (double)v.y, (double)v.z };
				return "!Vector3i " + number_list(d, 3, true);
			}
			case Variant::VECTOR4: {
				Vector4 v = p_value;
				double d[4] = { v.x, v.y, v.z, v.w };
				return "!Vector4 " + number_list(d, 4, false);
			}
			case Variant::VECTOR4I: {
				Vector4i v = p_value;
				double d[4] = { (double)v.x, (double)v.y, (double)v.z, (double)v.w };
				return "!Vector4i " + number_list(d, 4, true);
			}
			case Variant::RECT2: {
				Rect2 r = p_value;
				double d[4] = { r.position.x, r.position.y, r.size.x, r.size.y };
				return "!Rect2 " + number_list(d, 4, false);
			}
			case Variant::RECT2I: {
				Rect2i r = p_value;
				double d[4] = { (double)r.position.x, (double)r.position.y, (double)r.size.x, (double)r.size.y };
				return "!Rect2i " + number_list(d, 4, true);
			}
			case Variant::COLOR: {
				Color c = p_value;
				double d[4] = { c.r, c.g, c.b, c.a };
				return "!Color " + number_list(d, 4, false, true);
			}
			case Variant::PACKED_BYTE_ARRAY: {
				PackedByteArray bytes = p_value;
				if (bytes.is_empty()) {
					return "!!binary \"\"";
				}
				return "!!binary " + CryptoCore::b64_encode_str(bytes.ptr(), bytes.size());
			}
			case Variant::OBJECT: {
				Object *obj = p_value;
				if (!obj) {
					return "null";
				}
				Resource *res = Object::cast_to<Resource>(obj);
				if (res && !res->get_path().is_empty() && !res->get_path().contains("::")) {
					return "!Res " + double_quoted(res->get_path());
				}
				error = vformat("can't write a %s as YAML (only resources saved to their own file can be written, as !Res \"path\")", obj->get_class());
				return String();
			}
			case Variant::DICTIONARY: {
				Dictionary d = p_value;
				if (d.is_empty()) {
					return "{}";
				}
				String out = "{";
				Array keys = sorted_keys(d);
				for (int i = 0; i < keys.size(); i++) {
					if (i > 0) {
						out += ", ";
					}
					String k = inline_value(keys[i], p_depth + 1);
					if (!error.is_empty()) {
						return String();
					}
					String v = inline_value(d[keys[i]], p_depth + 1);
					if (!error.is_empty()) {
						return String();
					}
					out += k + ": " + v;
				}
				return out + "}";
			}
			default:
				break;
		}
		if (is_collection(p_value)) {
			Array a = as_array(p_value);
			if (a.is_empty()) {
				return "[]";
			}
			String out = "[";
			for (int i = 0; i < a.size(); i++) {
				if (i > 0) {
					out += ", ";
				}
				out += inline_value(a[i], p_depth + 1);
				if (!error.is_empty()) {
					return String();
				}
			}
			return out + "]";
		}
		error = vformat("can't write a value of type %s as YAML", Variant::get_type_name(p_value.get_type()));
		return String();
	}

	String key_text(const Variant &p_key, int p_depth) {
		String k = inline_value(p_key, p_depth + 1);
		if (!error.is_empty()) {
			return String();
		}
		if (k.length() > 1000) {
			error = "a mapping key is too long to write as YAML (keys must be under 1024 characters)";
			return String();
		}
		return k;
	}

	bool use_flow(const Variant &p_value, int p_depth, String &r_flow) {
		if (opts.flow_level < 0 || p_depth < opts.flow_level) {
			return false;
		}
		r_flow = inline_value(p_value, p_depth);
		return error.is_empty() && r_flow.length() <= opts.line_width;
	}

	// Writes the value that follows "key:" or "-" (already written to r_out).
	// p_col is the column of that key or dash.
	void emit_after_prefix(const Variant &p_value, int p_col, bool p_after_dash, int p_depth, String &r_out) {
		if (p_depth > MAX_EMIT_DEPTH) {
			error = "the value is nested too deeply to write as YAML (or it contains itself)";
			return;
		}
		if (p_value.get_type() == Variant::STRING && !opts.quote_always && use_literal_block(p_value)) {
			int content_col = p_col + opts.indent;
			r_out += " " + literal_block(p_value, content_col, opts.indent);
			return;
		}
		if (!is_collection(p_value) || collection_empty(p_value)) {
			String v = inline_value(p_value, p_depth);
			if (!error.is_empty()) {
				return;
			}
			r_out += " " + v + "\n";
			return;
		}
		String flow;
		if (use_flow(p_value, p_depth, flow)) {
			r_out += " " + flow + "\n";
			return;
		}
		if (!error.is_empty()) {
			return;
		}
		if (p_value.get_type() == Variant::DICTIONARY) {
			if (p_after_dash) {
				r_out += " ";
				emit_mapping(p_value, p_col + 2, true, p_depth, r_out);
			} else {
				r_out += "\n";
				emit_mapping(p_value, p_col + opts.indent, false, p_depth, r_out);
			}
		} else {
			Array a = as_array(p_value);
			if (p_after_dash) {
				r_out += " ";
				emit_sequence(a, p_col + 2, true, p_depth, r_out);
			} else {
				r_out += "\n";
				emit_sequence(a, p_col + opts.indent, false, p_depth, r_out);
			}
		}
	}

	void emit_mapping(const Dictionary &p_dict, int p_col, bool p_first_inline, int p_depth, String &r_out) {
		Array keys = sorted_keys(p_dict);
		String pad = spaces(p_col);
		for (int i = 0; i < keys.size(); i++) {
			if (i > 0 || !p_first_inline) {
				r_out += pad;
			}
			String k = key_text(keys[i], p_depth);
			if (!error.is_empty()) {
				return;
			}
			r_out += k + ":";
			emit_after_prefix(p_dict[keys[i]], p_col, false, p_depth + 1, r_out);
			if (!error.is_empty()) {
				return;
			}
		}
	}

	void emit_sequence(const Array &p_array, int p_col, bool p_first_inline, int p_depth, String &r_out) {
		String pad = spaces(p_col);
		for (int i = 0; i < p_array.size(); i++) {
			if (i > 0 || !p_first_inline) {
				r_out += pad;
			}
			r_out += "-";
			emit_after_prefix(p_array[i], p_col, true, p_depth + 1, r_out);
			if (!error.is_empty()) {
				return;
			}
		}
	}

	String emit_document(const Variant &p_value) {
		String out;
		if (p_value.get_type() == Variant::STRING && !opts.quote_always && use_literal_block(p_value)) {
			return literal_block(p_value, opts.indent, opts.indent + 1);
		}
		if (!is_collection(p_value) || collection_empty(p_value)) {
			String v = inline_value(p_value, 0);
			return error.is_empty() ? v + "\n" : String();
		}
		String flow;
		if (use_flow(p_value, 0, flow)) {
			return flow + "\n";
		}
		if (!error.is_empty()) {
			return String();
		}
		if (p_value.get_type() == Variant::DICTIONARY) {
			emit_mapping(p_value, 0, false, 0, out);
		} else {
			emit_sequence(as_array(p_value), 0, false, 0, out);
		}
		return out;
	}
};

bool emit(const Variant &p_value, const EmitOptions &p_options, String &r_text, String &r_error) {
	Emitter emitter(p_options);
	String text = emitter.emit_document(p_value);
	if (!emitter.error.is_empty()) {
		r_error = emitter.error;
		r_text = String();
		return false;
	}
	r_text = text;
	return true;
}

bool emit_documents(const Array &p_documents, const EmitOptions &p_options, String &r_text, String &r_error) {
	String out;
	for (int i = 0; i < p_documents.size(); i++) {
		String doc;
		if (!emit(p_documents[i], p_options, doc, r_error)) {
			return false;
		}
		if (i > 0 || p_documents.size() > 1) {
			out += "---\n";
		}
		out += doc;
	}
	r_text = out;
	return true;
}

} // namespace YAMLImpl
