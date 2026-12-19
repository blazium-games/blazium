/**************************************************************************/
/*  yaml_parser.cpp                                                       */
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

#include "yaml_parser.h"

#include "core/crypto/crypto_core.h"
#include "core/io/resource_loader.h"
#include "core/math/color.h"
#include "core/math/rect2.h"
#include "core/math/rect2i.h"
#include "core/math/vector2.h"
#include "core/math/vector2i.h"
#include "core/math/vector3.h"
#include "core/math/vector3i.h"
#include "core/math/vector4.h"
#include "core/math/vector4i.h"
#include "core/string/node_path.h"
#include "core/string/string_name.h"
#include "core/templates/hash_set.h"

namespace YAMLImpl {

static const char *TAG_PREFIX_CORE = "tag:yaml.org,2002:";

/* ---------------------------------------------------------------------- */
/* Shared error state                                                      */
/* ---------------------------------------------------------------------- */

struct ErrorState {
	bool failed = false;
	String message;
	int line = -1; // 0-based internally.
	int column = -1;

	void set(const String &p_message, int p_line, int p_column) {
		if (failed) {
			return; // Keep the first problem.
		}
		failed = true;
		message = p_message;
		line = p_line;
		column = p_column;
	}
};

static _FORCE_INLINE_ bool is_break(char32_t c) {
	return c == '\n' || c == '\r';
}

static _FORCE_INLINE_ bool is_blank(char32_t c) {
	return c == ' ' || c == '\t';
}

static _FORCE_INLINE_ bool is_blankz(char32_t c) {
	return c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == 0;
}

static _FORCE_INLINE_ bool is_flow_indicator(char32_t c) {
	return c == ',' || c == '[' || c == ']' || c == '{' || c == '}';
}

// c-printable in YAML 1.2: tab, line breaks, and printable Unicode.
static _FORCE_INLINE_ bool is_printable(char32_t c) {
	return c == 0x09 || c == 0x0A || c == 0x0D || (c >= 0x20 && c <= 0x7E) || c == 0x85 || (c >= 0xA0 && c <= 0xD7FF) || (c >= 0xE000 && c <= 0xFFFD) || (c >= 0x10000 && c <= 0x10FFFF);
}

static _FORCE_INLINE_ bool is_hex(char32_t c) {
	return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F');
}

static _FORCE_INLINE_ int hex_value(char32_t c) {
	if (c >= '0' && c <= '9') {
		return c - '0';
	}
	if (c >= 'a' && c <= 'f') {
		return c - 'a' + 10;
	}
	return c - 'A' + 10;
}

static String char_description(char32_t c) {
	switch (c) {
		case 0:
			return "the end of the file";
		case '\t':
			return "a tab character";
		case '\n':
		case '\r':
			return "a line break";
		case ' ':
			return "a space";
		default:
			break;
	}
	if (c < 32 || c == 127) {
		return vformat("the control character U+%04X", (int)c);
	}
	return "'" + String::chr(c) + "'";
}

static String quote_for_message(const String &p_text, int p_max = 40) {
	String s = p_text;
	if (s.length() > p_max) {
		s = s.substr(0, p_max) + "...";
	}
	s = s.replace("\n", "\\n").replace("\t", "\\t");
	return "'" + s + "'";
}

/* ---------------------------------------------------------------------- */
/* Tokens                                                                  */
/* ---------------------------------------------------------------------- */

enum TokenType : uint8_t {
	TK_NONE,
	TK_STREAM_START,
	TK_STREAM_END,
	TK_VERSION_DIRECTIVE,
	TK_TAG_DIRECTIVE,
	TK_DOCUMENT_START,
	TK_DOCUMENT_END,
	TK_BLOCK_SEQUENCE_START,
	TK_BLOCK_MAPPING_START,
	TK_BLOCK_END,
	TK_FLOW_SEQUENCE_START,
	TK_FLOW_MAPPING_START,
	TK_FLOW_SEQUENCE_END,
	TK_FLOW_MAPPING_END,
	TK_BLOCK_ENTRY,
	TK_FLOW_ENTRY,
	TK_KEY,
	TK_VALUE,
	TK_ALIAS,
	TK_ANCHOR,
	TK_TAG,
	TK_SCALAR,
};

enum ScalarStyle : uint8_t {
	STYLE_PLAIN,
	STYLE_SINGLE_QUOTED,
	STYLE_DOUBLE_QUOTED,
	STYLE_LITERAL,
	STYLE_FOLDED,
};

enum IndentKind : uint8_t {
	INDENT_NONE,
	INDENT_SEQUENCE,
	INDENT_MAPPING,
};

struct Token {
	TokenType type = TK_NONE;
	ScalarStyle style = STYLE_PLAIN;
	bool verbatim = false; // Verbatim tag (!<...>).
	int line = 0;
	int column = 0;
	String value; // Scalar text, anchor/alias name, tag handle, directive data.
	String suffix; // Tag suffix, %TAG prefix.

	// Indentation context, used to explain indentation mistakes.
	int enclosing_indent = -1;
	IndentKind enclosing_kind = INDENT_NONE;
	int popped_indent = -1;
	IndentKind popped_kind = INDENT_NONE;
};

static String token_description(const Token &p_token) {
	switch (p_token.type) {
		case TK_STREAM_END:
			return "the end of the file";
		case TK_VERSION_DIRECTIVE:
		case TK_TAG_DIRECTIVE:
			return "a '%' directive";
		case TK_DOCUMENT_START:
			return "'---'";
		case TK_DOCUMENT_END:
			return "'...'";
		case TK_BLOCK_SEQUENCE_START:
			return "a '-' list item";
		case TK_BLOCK_MAPPING_START:
			return "a new 'key: value' mapping";
		case TK_BLOCK_END:
			return "the end of an indented block";
		case TK_FLOW_SEQUENCE_START:
			return "'['";
		case TK_FLOW_MAPPING_START:
			return "'{'";
		case TK_FLOW_SEQUENCE_END:
			return "']'";
		case TK_FLOW_MAPPING_END:
			return "'}'";
		case TK_BLOCK_ENTRY:
			return "'-'";
		case TK_FLOW_ENTRY:
			return "','";
		case TK_KEY:
			return "a key";
		case TK_VALUE:
			return "':'";
		case TK_ALIAS:
			return "the alias '*" + p_token.value + "'";
		case TK_ANCHOR:
			return "the anchor '&" + p_token.value + "'";
		case TK_TAG:
			return "a tag";
		case TK_SCALAR:
			return "the value " + quote_for_message(p_token.value);
		default:
			return "an unexpected token";
	}
}

/* ---------------------------------------------------------------------- */
/* Scanner                                                                 */
/* ---------------------------------------------------------------------- */

class Scanner {
	struct SimpleKey {
		bool possible = false;
		bool required = false;
		int token_number = 0;
		int index = 0;
		int line = 0;
		int column = 0;
	};

	const char32_t *src = nullptr;
	int len = 0;
	int pos = 0;
	int line = 0;
	int column = 0;
	int line_start_pos = 0;

	ErrorState *err = nullptr;

	bool stream_start_produced = false;
	bool stream_end_produced = false;
	int flow_level = 0;

	LocalVector<Token> tokens;
	uint32_t head = 0;
	int tokens_taken = 0;

	int indent = -1;
	IndentKind indent_kind = INDENT_NONE;
	LocalVector<int> indents;
	LocalVector<IndentKind> indent_kinds;

	bool allow_simple_key = true;
	LocalVector<SimpleKey> simple_keys;

	// Indentation context of the token currently being fetched.
	int fetch_enclosing_indent = -1;
	IndentKind fetch_enclosing_kind = INDENT_NONE;
	int fetch_popped_indent = -1;
	IndentKind fetch_popped_kind = INDENT_NONE;

	TokenType last_token_type = TK_NONE;
	ScalarStyle last_token_style = STYLE_PLAIN;

	LocalVector<char32_t> buf;
	int block_header_line = -1;

	// For each open [ ] or { }: true if it is a mapping. Implicit keys in a
	// { } mapping may span lines ({"key"\n: value}); elsewhere they can't.
	LocalVector<bool> flow_is_mapping;

	_FORCE_INLINE_ char32_t peek(int p_k = 0) const {
		int p = pos + p_k;
		return p < len ? src[p] : 0;
	}

	void forward(int p_n = 1) {
		for (int i = 0; i < p_n && pos < len; i++) {
			char32_t c = src[pos++];
			if (c == '\n' || (c == '\r' && (pos >= len || src[pos] != '\n'))) {
				line++;
				column = 0;
				line_start_pos = pos;
			} else if (c != 0xFEFF) {
				column++;
			}
		}
	}

	// Consumes one line break, returns true if there was one.
	bool scan_line_break() {
		char32_t c = peek();
		if (c == '\r') {
			forward(peek(1) == '\n' ? 2 : 1);
			return true;
		}
		if (c == '\n') {
			forward();
			return true;
		}
		return false;
	}

	bool at_document_marker() const {
		if (column != 0) {
			return false;
		}
		char32_t c = peek();
		if (c != '-' && c != '.') {
			return false;
		}
		return peek(1) == c && peek(2) == c && is_blankz(peek(3));
	}

	void error(const String &p_message) {
		err->set(p_message, line, column);
	}

	void error_at(const String &p_message, int p_line, int p_column) {
		err->set(p_message, p_line, p_column);
	}

	void add_token(Token &p_token) {
		p_token.enclosing_indent = fetch_enclosing_indent;
		p_token.enclosing_kind = fetch_enclosing_kind;
		p_token.popped_indent = fetch_popped_indent;
		p_token.popped_kind = fetch_popped_kind;
		last_token_type = p_token.type;
		last_token_style = p_token.style;
		tokens.push_back(p_token);
	}

	void add_simple(TokenType p_type, int p_line, int p_column) {
		Token t;
		t.type = p_type;
		t.line = p_line;
		t.column = p_column;
		add_token(t);
	}

	void insert_token(uint32_t p_index, Token &p_token) {
		// Copy the indentation context from the token that is being pushed back.
		uint32_t at = head + p_index;
		if (at < tokens.size()) {
			const Token &other = tokens[at];
			p_token.enclosing_indent = other.enclosing_indent;
			p_token.enclosing_kind = other.enclosing_kind;
			p_token.popped_indent = other.popped_indent;
			p_token.popped_kind = other.popped_kind;
			tokens.insert(at, p_token);
		} else {
			p_token.enclosing_indent = fetch_enclosing_indent;
			p_token.enclosing_kind = fetch_enclosing_kind;
			p_token.popped_indent = fetch_popped_indent;
			p_token.popped_kind = fetch_popped_kind;
			tokens.push_back(p_token);
		}
	}

	/* Simple keys */

	int next_possible_simple_key() const {
		int min_token = -1;
		for (int level = 0; level <= flow_level && level < (int)simple_keys.size(); level++) {
			const SimpleKey &key = simple_keys[level];
			if (key.possible && (min_token < 0 || key.token_number < min_token)) {
				min_token = key.token_number;
			}
		}
		return min_token;
	}

	String simple_key_text(const SimpleKey &p_key) const {
		int index = p_key.token_number - tokens_taken;
		if (index >= 0 && head + index < tokens.size()) {
			const Token &t = tokens[head + index];
			if (t.type == TK_SCALAR) {
				return t.value;
			}
		}
		return String();
	}

	void missing_colon_error(const SimpleKey &p_key) {
		String text = simple_key_text(p_key);
		if (!text.is_empty()) {
			error_at(vformat("expected ':' after %s: every line at this indentation inside a mapping must be 'key: value' (or check the indentation)", quote_for_message(text)), p_key.line, p_key.column);
		} else {
			error_at("expected ':' after this key: every line at this indentation inside a mapping must be 'key: value' (or check the indentation)", p_key.line, p_key.column);
		}
	}

	void stale_possible_simple_keys() {
		for (int level = 0; level <= flow_level && level < (int)simple_keys.size(); level++) {
			SimpleKey &key = simple_keys[level];
			const bool multiline_ok = level > 0 && level <= (int)flow_is_mapping.size() && flow_is_mapping[level - 1];
			if (key.possible && ((key.line != line && !multiline_ok) || key.index + 1024 < pos)) {
				if (key.required) {
					missing_colon_error(key);
					return;
				}
				key.possible = false;
			}
		}
	}

	void save_possible_simple_key() {
		bool required = flow_level == 0 && indent == column;
		if (allow_simple_key) {
			remove_possible_simple_key();
			if (err->failed) {
				return;
			}
			if ((int)simple_keys.size() <= flow_level) {
				simple_keys.resize(flow_level + 1);
			}
			SimpleKey &key = simple_keys[flow_level];
			key.possible = true;
			key.required = required;
			key.token_number = tokens_taken + (int)(tokens.size() - head);
			key.index = pos;
			key.line = line;
			key.column = column;
		}
	}

	void remove_possible_simple_key() {
		if (flow_level < (int)simple_keys.size()) {
			SimpleKey &key = simple_keys[flow_level];
			if (key.possible && key.required) {
				missing_colon_error(key);
				return;
			}
			key.possible = false;
		}
	}

	/* Indentation */

	void unwind_indent(int p_column) {
		if (flow_level > 0) {
			return; // Indentation is ignored inside [ ] and { }.
		}
		while (indent > p_column) {
			fetch_popped_indent = indent;
			fetch_popped_kind = indent_kind;
			Token t;
			t.type = TK_BLOCK_END;
			t.line = line;
			t.column = column;
			add_token(t);
			indent = indents[indents.size() - 1];
			indent_kind = indent_kinds[indent_kinds.size() - 1];
			indents.resize(indents.size() - 1);
			indent_kinds.resize(indent_kinds.size() - 1);
		}
	}

	bool add_indent(int p_column, IndentKind p_kind) {
		if (indent < p_column) {
			indents.push_back(indent);
			indent_kinds.push_back(indent_kind);
			indent = p_column;
			indent_kind = p_kind;
			return true;
		}
		return false;
	}

	/* Whitespace and comments */

	bool rest_of_line_is_blank_or_comment() const {
		int p = pos;
		while (p < len && is_blank(src[p])) {
			p++;
		}
		return p >= len || is_break(src[p]) || src[p] == '#';
	}

	// True if the whitespace just before p_index contains a tab.
	bool tab_separator_before(int p_index) const {
		bool tab = false;
		for (int p = p_index - 1; p >= 0 && is_blank(src[p]); p--) {
			if (src[p] == '\t') {
				tab = true;
			}
		}
		return tab;
	}

	// True if p_index is the first token on its line and the indentation
	// before it contains a tab.
	bool line_prefix_has_tab(int p_index) const {
		bool tab = false;
		int p = p_index - 1;
		for (; p >= 0 && is_blank(src[p]); p--) {
			if (src[p] == '\t') {
				tab = true;
			}
		}
		return tab && (p < 0 || is_break(src[p]) || src[p] == 0xFEFF);
	}

	int leading_spaces_of_line() const {
		int n = 0;
		for (int p = line_start_pos; p < len && src[p] == ' '; p++) {
			n++;
		}
		return n;
	}

	// Block lists and mappings can't be indented with tabs.
	bool check_tab_indent(int p_index, bool p_creates_collection, int p_line, int p_column) {
		if (flow_level > 0) {
			return true;
		}
		if (line_prefix_has_tab(p_index)) {
			error_at("found a tab character in the indentation of this line; YAML indentation must use spaces", p_line, p_column);
			return false;
		}
		if (p_creates_collection && tab_separator_before(p_index)) {
			error_at("a tab can't be used to indent a nested list or mapping; use spaces", p_line, p_column);
			return false;
		}
		return true;
	}

	bool only_blanks_since_line_start() const {
		for (int p = line_start_pos; p < pos; p++) {
			if (!is_blank(src[p]) && src[p] != 0xFEFF) {
				return false;
			}
		}
		return true;
	}

	bool only_spaces_since_line_start() const {
		for (int p = line_start_pos; p < pos; p++) {
			if (src[p] != ' ' && src[p] != 0xFEFF) {
				return false;
			}
		}
		return true;
	}

	void scan_to_next_token() {
		if (pos == 0 && peek() == 0xFEFF) {
			forward();
		}
		while (true) {
			while (true) {
				char32_t c = peek();
				if (c == ' ') {
					forward();
				} else if (c == '\t') {
					// Tabs separate tokens; a list or mapping indented with a
					// tab is reported where it starts (see check_tab_indent()).
					forward();
				} else {
					break;
				}
			}
			if (peek() == '#') {
				if (pos > line_start_pos && !is_blank(src[pos - 1]) && src[pos - 1] != 0xFEFF) {
					error("a comment needs a space before the '#'");
					return;
				}
				while (pos < len && !is_break(peek())) {
					forward();
				}
			}
			if (scan_line_break()) {
				if (flow_level == 0) {
					allow_simple_key = true;
				}
			} else {
				return;
			}
		}
	}

	/* Fetchers */

	void fetch_stream_start() {
		stream_start_produced = true;
		add_simple(TK_STREAM_START, line, column);
	}

	void fetch_stream_end() {
		unwind_indent(-1);
		remove_possible_simple_key();
		if (err->failed) {
			return;
		}
		allow_simple_key = false;
		for (uint32_t i = 0; i < simple_keys.size(); i++) {
			simple_keys[i].possible = false;
		}
		add_simple(TK_STREAM_END, line, column);
		stream_end_produced = true;
	}

	void scan_directive() {
		int start_line = line;
		int start_column = column;
		forward(); // '%'
		int length = 0;
		while (!is_blankz(peek(length))) {
			length++;
		}
		String name = String::utf32(Span(src + pos, length));
		forward(length);
		if (name == "YAML") {
			while (is_blank(peek())) {
				forward();
			}
			length = 0;
			while (!is_blankz(peek(length))) {
				length++;
			}
			String version = String::utf32(Span(src + pos, length));
			forward(length);
			PackedStringArray parts = version.split(".");
			if (parts.size() != 2 || !parts[0].is_valid_int() || !parts[1].is_valid_int()) {
				error_at(vformat("invalid %%YAML directive version '%s' (expected something like '1.2')", version), start_line, start_column);
				return;
			}
			if (parts[0].to_int() != 1) {
				error_at(vformat("unsupported YAML version %s (only 1.x is supported)", version), start_line, start_column);
				return;
			}
			Token t;
			t.type = TK_VERSION_DIRECTIVE;
			t.line = start_line;
			t.column = start_column;
			t.value = version;
			add_token(t);
		} else if (name == "TAG") {
			while (is_blank(peek())) {
				forward();
			}
			length = 0;
			while (!is_blankz(peek(length))) {
				length++;
			}
			String handle = String::utf32(Span(src + pos, length));
			forward(length);
			if (!handle.begins_with("!") || !handle.ends_with("!")) {
				error_at(vformat("invalid %%TAG handle '%s' (it must start and end with '!')", handle), start_line, start_column);
				return;
			}
			while (is_blank(peek())) {
				forward();
			}
			length = 0;
			while (!is_blankz(peek(length))) {
				length++;
			}
			if (length == 0) {
				error_at("expected a tag prefix after the %TAG handle", line, column);
				return;
			}
			String prefix = String::utf32(Span(src + pos, length));
			forward(length);
			Token t;
			t.type = TK_TAG_DIRECTIVE;
			t.line = start_line;
			t.column = start_column;
			t.value = handle;
			t.suffix = prefix;
			add_token(t);
		} else {
			// Reserved directive: ignore the rest of the line.
			while (pos < len && !is_break(peek())) {
				forward();
			}
		}
		// Rest of the line: whitespace and an optional comment.
		while (is_blank(peek())) {
			forward();
		}
		if (peek() == '#') {
			while (pos < len && !is_break(peek())) {
				forward();
			}
		}
		if (!is_break(peek()) && peek() != 0) {
			error(vformat("expected a comment or the end of the line after the directive, but found %s", char_description(peek())));
			return;
		}
		scan_line_break();
	}

	void fetch_directive() {
		unwind_indent(-1);
		remove_possible_simple_key();
		if (err->failed) {
			return;
		}
		allow_simple_key = false;
		scan_directive();
	}

	void fetch_document_indicator(TokenType p_type) {
		unwind_indent(-1);
		remove_possible_simple_key();
		if (err->failed) {
			return;
		}
		allow_simple_key = false;
		int l = line;
		int c = column;
		forward(3);
		if (p_type == TK_DOCUMENT_END && !rest_of_line_is_blank_or_comment()) {
			error("nothing but a comment can follow '...' on the same line");
			return;
		}
		add_simple(p_type, l, c);
	}

	void fetch_flow_collection_start(TokenType p_type) {
		save_possible_simple_key();
		if (err->failed) {
			return;
		}
		flow_level++;
		flow_is_mapping.push_back(p_type == TK_FLOW_MAPPING_START);
		if ((int)simple_keys.size() <= flow_level) {
			simple_keys.resize(flow_level + 1);
		}
		simple_keys[flow_level].possible = false;
		allow_simple_key = true;
		int l = line;
		int c = column;
		forward();
		add_simple(p_type, l, c);
	}

	void fetch_flow_collection_end(TokenType p_type) {
		remove_possible_simple_key();
		if (err->failed) {
			return;
		}
		if (flow_level > 0) {
			flow_level--;
			flow_is_mapping.resize(flow_level);
		}
		allow_simple_key = false;
		int l = line;
		int c = column;
		forward();
		add_simple(p_type, l, c);
	}

	void fetch_flow_entry() {
		allow_simple_key = true;
		remove_possible_simple_key();
		if (err->failed) {
			return;
		}
		int l = line;
		int c = column;
		forward();
		add_simple(TK_FLOW_ENTRY, l, c);
	}

	void fetch_block_entry() {
		if (flow_level == 0) {
			if (!allow_simple_key) {
				error("a '-' list item can't start here: a list must start on its own line (put the value in quotes if the '-' is part of the text)");
				return;
			}
			if (!check_tab_indent(pos, indent < column, line, column)) {
				return;
			}
			if (add_indent(column, INDENT_SEQUENCE)) {
				add_simple(TK_BLOCK_SEQUENCE_START, line, column);
			}
		}
		allow_simple_key = true;
		remove_possible_simple_key();
		if (err->failed) {
			return;
		}
		int l = line;
		int c = column;
		forward();
		add_simple(TK_BLOCK_ENTRY, l, c);
	}

	void fetch_key() {
		if (flow_level == 0) {
			if (!allow_simple_key) {
				error("a '?' key can't start here");
				return;
			}
			if (!check_tab_indent(pos, indent < column, line, column)) {
				return;
			}
			if (add_indent(column, INDENT_MAPPING)) {
				add_simple(TK_BLOCK_MAPPING_START, line, column);
			}
		}
		allow_simple_key = flow_level == 0;
		remove_possible_simple_key();
		if (err->failed) {
			return;
		}
		int l = line;
		int c = column;
		forward();
		add_simple(TK_KEY, l, c);
	}

	void fetch_value() {
		SimpleKey *key = nullptr;
		if (flow_level < (int)simple_keys.size() && simple_keys[flow_level].possible) {
			key = &simple_keys[flow_level];
		}
		if (key) {
			key->possible = false;
			int index = key->token_number - tokens_taken;
			Token k;
			k.type = TK_KEY;
			k.line = key->line;
			k.column = key->column;
			insert_token(index, k);
			if (flow_level == 0) {
				if (!check_tab_indent(key->index, indent < key->column, key->line, key->column)) {
					return;
				}
				if (add_indent(key->column, INDENT_MAPPING)) {
					Token m;
					m.type = TK_BLOCK_MAPPING_START;
					m.line = key->line;
					m.column = key->column;
					insert_token(index, m);
				}
			}
			allow_simple_key = false;
		} else {
			if (flow_level == 0) {
				if (!allow_simple_key) {
					error("unexpected ':' (a ':' followed by a space can't appear inside an unquoted value; put the value in quotes, or check the indentation)");
					return;
				}
				if (!check_tab_indent(pos, indent < column, line, column)) {
					return;
				}
				if (add_indent(column, INDENT_MAPPING)) {
					add_simple(TK_BLOCK_MAPPING_START, line, column);
				}
			}
			allow_simple_key = flow_level == 0;
			remove_possible_simple_key();
			if (err->failed) {
				return;
			}
		}
		int l = line;
		int c = column;
		forward();
		add_simple(TK_VALUE, l, c);
	}

	void scan_anchor(TokenType p_type) {
		int l = line;
		int c = column;
		char32_t indicator = peek();
		forward();
		int length = 0;
		while (!is_blankz(peek(length)) && !is_flow_indicator(peek(length))) {
			length++;
		}
		if (length == 0) {
			error(vformat("expected a name after '%s', but found %s", String::chr(indicator), char_description(peek())));
			return;
		}
		Token t;
		t.type = p_type;
		t.line = l;
		t.column = c;
		t.value = String::utf32(Span(src + pos, length));
		forward(length);
		add_token(t);
	}

	void fetch_anchor_or_alias(TokenType p_type) {
		save_possible_simple_key();
		if (err->failed) {
			return;
		}
		allow_simple_key = false;
		scan_anchor(p_type);
	}

	// Reads tag characters, decoding %XX escapes (UTF-8).
	bool scan_tag_chars(String &r_out, bool p_verbatim) {
		CharString bytes;
		LocalVector<char32_t> out;
		while (true) {
			char32_t c = peek();
			if (c == 0 || is_blank(c) || is_break(c)) {
				break;
			}
			if (p_verbatim) {
				if (c == '>') {
					break;
				}
			} else if (is_flow_indicator(c) || c == '!') {
				break;
			}
			if (c == '%') {
				LocalVector<uint8_t> raw;
				while (peek() == '%') {
					if (!is_hex(peek(1)) || !is_hex(peek(2))) {
						error("invalid %-escape in tag (expected two hexadecimal digits)");
						return false;
					}
					raw.push_back((uint8_t)(hex_value(peek(1)) * 16 + hex_value(peek(2))));
					forward(3);
				}
				String decoded;
				if (decoded.append_utf8((const char *)raw.ptr(), raw.size()) != OK) {
					error("invalid UTF-8 in %-escaped tag");
					return false;
				}
				for (int i = 0; i < decoded.length(); i++) {
					out.push_back(decoded[i]);
				}
				continue;
			}
			out.push_back(c);
			forward();
		}
		r_out = String::utf32(Span(out.ptr(), out.size()));
		return true;
	}

	void fetch_tag() {
		save_possible_simple_key();
		if (err->failed) {
			return;
		}
		allow_simple_key = false;

		int l = line;
		int c = column;
		Token t;
		t.type = TK_TAG;
		t.line = l;
		t.column = c;

		char32_t next = peek(1);
		if (next == '<') {
			forward(2);
			String uri;
			if (!scan_tag_chars(uri, true)) {
				return;
			}
			if (peek() != '>') {
				error("expected '>' to close the verbatim tag '!<...>'");
				return;
			}
			forward();
			t.verbatim = true;
			t.suffix = uri;
		} else if (is_blankz(next) || (flow_level > 0 && is_flow_indicator(next))) {
			forward();
			t.value = "";
			t.suffix = "!"; // Non-specific tag.
		} else {
			int length = 1;
			bool use_handle = false;
			while (!is_blankz(peek(length)) && !is_flow_indicator(peek(length))) {
				if (peek(length) == '!') {
					use_handle = true;
					break;
				}
				length++;
			}
			if (use_handle) {
				t.value = String::utf32(Span(src + pos, length + 1));
				forward(length + 1);
			} else {
				t.value = "!";
				forward();
			}
			String suffix;
			if (!scan_tag_chars(suffix, false)) {
				return;
			}
			if (suffix.is_empty() && t.value != "!") {
				error(vformat("expected a tag name after '%s'", t.value));
				return;
			}
			t.suffix = suffix;
		}
		char32_t after = peek();
		if (!is_blankz(after) && !(flow_level > 0 && (after == ',' || after == ']' || after == '}'))) {
			error(vformat("expected a space after the tag, but found %s", char_description(after)));
			return;
		}
		add_token(t);
	}

	// Reads empty lines inside a block scalar. Returns false on error.
	bool scan_block_scalar_breaks(int p_indent, LocalVector<char32_t> &r_breaks) {
		while (true) {
			while (column < p_indent && peek() == ' ') {
				forward();
			}
			if (p_indent == 0 && at_document_marker()) {
				return true;
			}
			if (peek() == '\t' && column < p_indent && rest_of_line_is_blank_or_comment() && !only_spaces_until_comment()) {
				error("found a tab character in the indentation of a block scalar; use spaces");
				return false;
			}
			if (is_break(peek())) {
				scan_line_break();
				r_breaks.push_back('\n');
			} else {
				if (peek() == 0 && pos > line_start_pos && line != block_header_line) {
					r_breaks.push_back('\n'); // A last line of spaces without a line break.
				}
				return true;
			}
		}
	}

	bool only_spaces_until_comment() const {
		int p = pos;
		while (p < len && is_blank(src[p])) {
			p++;
		}
		return p < len && src[p] == '#';
	}

	void fetch_block_scalar(bool p_folded) {
		allow_simple_key = true;
		remove_possible_simple_key();
		if (err->failed) {
			return;
		}

		int start_line = line;
		int start_column = column;
		forward(); // '|' or '>'

		int chomping = 0; // -1 strip, 0 clip, 1 keep.
		int increment = 0;
		for (int i = 0; i < 2; i++) {
			char32_t c = peek();
			if ((c == '+' || c == '-') && chomping == 0) {
				chomping = c == '+' ? 1 : -1;
				forward();
			} else if (c >= '1' && c <= '9' && increment == 0) {
				increment = c - '0';
				forward();
			} else if (c == '0') {
				error("the indentation indicator of a block scalar must be between 1 and 9");
				return;
			}
		}
		while (is_blank(peek())) {
			forward();
		}
		if (peek() == '#') {
			if (!is_blank(src[pos - 1])) {
				error("a comment after a block scalar indicator needs a space before '#'");
				return;
			}
			while (pos < len && !is_break(peek())) {
				forward();
			}
		}
		if (!is_break(peek()) && peek() != 0) {
			error(vformat("expected a comment or a line break after the block scalar indicator, but found %s", char_description(peek())));
			return;
		}
		block_header_line = line;
		scan_line_break();

		int min_indent = indent + 1;
		if (min_indent < 0) {
			min_indent = 0;
		}
		int block_indent = 0;
		LocalVector<char32_t> breaks;
		if (increment == 0) {
			// Auto-detect the indentation from the first non-empty line.
			int max_indent = 0;
			int max_indent_line = -1;
			while (true) {
				char32_t c = peek();
				if (c == ' ') {
					forward();
					if (column > max_indent) {
						max_indent = column;
						max_indent_line = line;
					}
				} else if (is_break(c)) {
					scan_line_break();
					breaks.push_back('\n');
				} else if (c == 0 && pos > line_start_pos && line != block_header_line) {
					breaks.push_back('\n'); // A last line of spaces without a line break.
					break;
				} else {
					break;
				}
			}
			if (peek() != 0 && !at_document_marker()) {
				block_indent = MAX(min_indent, column);
				if (column >= min_indent && max_indent > column && max_indent_line != line) {
					error_at(vformat("an empty line at the start of this block scalar has %d spaces, more than the %d spaces of the text below it; remove the extra spaces", max_indent, column), max_indent_line, 0);
					return;
				}
				if (peek() == '\t' && column < min_indent && rest_of_line_is_blank_or_comment()) {
					error("found a tab character in the indentation of a block scalar; use spaces");
					return;
				}
			} else {
				block_indent = MAX(min_indent, max_indent);
			}
		} else {
			block_indent = min_indent + increment - 1;
			if (!scan_block_scalar_breaks(block_indent, breaks)) {
				return;
			}
		}

		LocalVector<char32_t> chunks;
		bool has_line_break = false;
		while (column == block_indent && peek() != 0 && !(block_indent == 0 && at_document_marker())) {
			bool leading_non_space = !is_blank(peek());
			for (uint32_t i = 0; i < breaks.size(); i++) {
				chunks.push_back(breaks[i]);
			}
			breaks.clear();
			int length = 0;
			while (pos + length < len && !is_break(src[pos + length])) {
				length++;
			}
			for (int i = 0; i < length; i++) {
				chunks.push_back(src[pos + i]);
			}
			forward(length);
			// The end of the file also ends the last line.
			has_line_break = scan_line_break() || pos >= len;
			if (!scan_block_scalar_breaks(block_indent, breaks)) {
				return;
			}
			if (column == block_indent && peek() != 0 && !(block_indent == 0 && at_document_marker())) {
				if (p_folded && has_line_break && leading_non_space && !is_blank(peek())) {
					if (breaks.is_empty()) {
						chunks.push_back(' ');
					}
				} else if (has_line_break) {
					chunks.push_back('\n');
				}
			} else {
				break;
			}
		}
		if (chomping != -1 && has_line_break) {
			chunks.push_back('\n');
		}
		if (chomping == 1) {
			for (uint32_t i = 0; i < breaks.size(); i++) {
				chunks.push_back(breaks[i]);
			}
		}

		// A non-empty line that is less indented than the text but more
		// indented than the parent is an indentation mistake.
		if (peek() != 0 && !is_break(peek()) && peek() != '#' && column > indent && column < block_indent && !at_document_marker()) {
			error(vformat("bad indentation in block scalar: this line is at column %d but the text above starts at column %d", column + 1, block_indent + 1));
			return;
		}

		Token t;
		t.type = TK_SCALAR;
		t.style = p_folded ? STYLE_FOLDED : STYLE_LITERAL;
		t.line = start_line;
		t.column = start_column;
		t.value = String::utf32_unchecked(Span(chunks.ptr(), chunks.size()));
		add_token(t);
	}

	void fetch_flow_scalar(bool p_double) {
		save_possible_simple_key();
		if (err->failed) {
			return;
		}
		allow_simple_key = false;

		int start_line = line;
		int start_column = column;
		char32_t quote = p_double ? '"' : '\'';
		forward();
		LocalVector<char32_t> chunks;

		while (true) {
			// Non-space characters.
			while (true) {
				char32_t c = peek();
				if (c == 0 || is_blank(c) || is_break(c)) {
					break;
				}
				if (!p_double && c == '\'') {
					if (peek(1) == '\'') {
						chunks.push_back('\'');
						forward(2);
						continue;
					}
					break;
				}
				if (p_double && c == '"') {
					break;
				}
				if (p_double && c == '\\') {
					forward();
					char32_t e = peek();
					char32_t rep = 0;
					bool simple = true;
					switch (e) {
						case '0':
							rep = 0;
							break;
						case 'a':
							rep = 7;
							break;
						case 'b':
							rep = 8;
							break;
						case 't':
						case '\t':
							rep = 9;
							break;
						case 'n':
							rep = 10;
							break;
						case 'v':
							rep = 11;
							break;
						case 'f':
							rep = 12;
							break;
						case 'r':
							rep = 13;
							break;
						case 'e':
							rep = 27;
							break;
						case ' ':
							rep = ' ';
							break;
						case '"':
							rep = '"';
							break;
						case '/':
							rep = '/';
							break;
						case '\\':
							rep = '\\';
							break;
						case 'N':
							rep = 0x85;
							break;
						case '_':
							rep = 0xA0;
							break;
						case 'L':
							rep = 0x2028;
							break;
						case 'P':
							rep = 0x2029;
							break;
						default:
							simple = false;
							break;
					}
					if (simple) {
						chunks.push_back(rep);
						forward();
						continue;
					}
					if (e == 'x' || e == 'u' || e == 'U') {
						int n = e == 'x' ? 2 : (e == 'u' ? 4 : 8);
						forward();
						uint32_t code = 0;
						for (int i = 0; i < n; i++) {
							if (!is_hex(peek(i))) {
								error(vformat("expected %d hexadecimal digits after '\\%s' in a double-quoted string", n, String::chr(e)));
								return;
							}
							code = code * 16 + hex_value(peek(i));
						}
						forward(n);
						if (code >= 0xD800 && code <= 0xDBFF && peek() == '\\' && peek(1) == 'u') {
							// UTF-16 surrogate pair.
							uint32_t low = 0;
							bool ok = true;
							for (int i = 0; i < 4; i++) {
								if (!is_hex(peek(2 + i))) {
									ok = false;
									break;
								}
								low = low * 16 + hex_value(peek(2 + i));
							}
							if (ok && low >= 0xDC00 && low <= 0xDFFF) {
								forward(6);
								code = 0x10000 + ((code - 0xD800) << 10) + (low - 0xDC00);
							}
						}
						if (code > 0x10FFFF || (code >= 0xD800 && code <= 0xDFFF)) {
							error(vformat("invalid Unicode escape: U+%X is not a valid character", code));
							return;
						}
						chunks.push_back((char32_t)code);
						continue;
					}
					if (is_break(e)) {
						// Escaped line break: join lines without a space.
						scan_line_break();
						while (true) {
							if (at_document_marker()) {
								error("found a document marker ('---' or '...') inside a quoted string; the closing quote is probably missing");
								return;
							}
							while (is_blank(peek())) {
								forward();
							}
							if (is_break(peek())) {
								scan_line_break();
								chunks.push_back('\n');
							} else {
								break;
							}
						}
						continue;
					}
					if (e == 0) {
						break;
					}
					error(vformat("unknown escape sequence '\\%s' in a double-quoted string (use '\\\\' for a backslash)", String::chr(e)));
					return;
				}
				chunks.push_back(c);
				forward();
			}

			if (peek() == quote) {
				forward();
				break;
			}

			// Whitespace and line folding.
			int ws_start = pos;
			while (is_blank(peek())) {
				forward();
			}
			int ws_end = pos;
			char32_t c = peek();
			if (c == 0) {
				error_at(vformat("this quoted string is never closed: expected a closing %s before the end of the file", p_double ? "'\"'" : "\"'\""), start_line, start_column);
				return;
			}
			if (is_break(c)) {
				scan_line_break();
				int break_count = 0;
				while (true) {
					if (at_document_marker()) {
						error_at(vformat("this quoted string is never closed: expected a closing %s before the document marker on line %d", p_double ? "'\"'" : "\"'\"", line + 1), start_line, start_column);
						return;
					}
					while (is_blank(peek())) {
						forward();
					}
					if (is_break(peek())) {
						scan_line_break();
						break_count++;
					} else {
						break;
					}
				}
				if (peek() == 0) {
					error_at(vformat("this quoted string is never closed: expected a closing %s before the end of the file", p_double ? "'\"'" : "\"'\""), start_line, start_column);
					return;
				}
				if (flow_level == 0 && indent >= 0 && leading_spaces_of_line() <= indent) {
					error(vformat("this line continues a quoted string and must be indented more than its key (at least %d spaces), or the closing quote is missing", indent + 1));
					return;
				}
				if (break_count == 0) {
					chunks.push_back(' ');
				} else {
					for (int i = 0; i < break_count; i++) {
						chunks.push_back('\n');
					}
				}
			} else {
				for (int i = ws_start; i < ws_end; i++) {
					chunks.push_back(src[i]);
				}
			}
		}

		Token t;
		t.type = TK_SCALAR;
		t.style = p_double ? STYLE_DOUBLE_QUOTED : STYLE_SINGLE_QUOTED;
		t.line = start_line;
		t.column = start_column;
		t.value = String::utf32(Span(chunks.ptr(), chunks.size()));
		add_token(t);
	}

	bool check_plain() const {
		char32_t c = peek();
		switch (c) {
			case 0:
			case ' ':
			case '\t':
			case '\r':
			case '\n':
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
				return false;
			case '-':
			case '?':
			case ':': {
				char32_t n = peek(1);
				if (is_blankz(n)) {
					return false;
				}
				if (flow_level > 0 && is_flow_indicator(n)) {
					return false;
				}
				return true;
			}
			default:
				return true;
		}
	}

	void fetch_plain() {
		save_possible_simple_key();
		if (err->failed) {
			return;
		}
		allow_simple_key = false;

		int start_line = line;
		int start_column = column;
		int min_indent = indent + 1;
		LocalVector<char32_t> chunks;
		LocalVector<char32_t> spaces;

		while (true) {
			if (peek() == '#') {
				break;
			}
			int length = 0;
			while (true) {
				char32_t c = peek(length);
				if (is_blankz(c)) {
					break;
				}
				if (c == ':') {
					char32_t n = peek(length + 1);
					if (is_blankz(n) || (flow_level > 0 && is_flow_indicator(n))) {
						break;
					}
				}
				if (flow_level > 0 && is_flow_indicator(c)) {
					break;
				}
				length++;
			}
			if (length == 0) {
				break;
			}
			allow_simple_key = false;
			for (uint32_t i = 0; i < spaces.size(); i++) {
				chunks.push_back(spaces[i]);
			}
			spaces.clear();
			for (int i = 0; i < length; i++) {
				chunks.push_back(src[pos + i]);
			}
			forward(length);

			// Spaces / line breaks after the chunk.
			int ws_start = pos;
			while (is_blank(peek())) {
				forward();
			}
			int ws_end = pos;
			if (is_break(peek())) {
				scan_line_break();
				allow_simple_key = true;
				if (at_document_marker()) {
					break;
				}
				int break_count = 0;
				bool marker = false;
				while (true) {
					char32_t c = peek();
					if (c == ' ' || (c == '\t' && (flow_level > 0 || column >= min_indent || !only_spaces_since_line_start()))) {
						forward();
					} else if (c == '\t') {
						// A tab before the indentation is reached: only valid on an empty line.
						if (rest_of_line_is_blank_or_comment()) {
							forward();
						} else {
							break;
						}
					} else if (is_break(c)) {
						scan_line_break();
						break_count++;
						if (at_document_marker()) {
							marker = true;
							break;
						}
					} else {
						break;
					}
				}
				if (marker) {
					break;
				}
				if (break_count == 0) {
					spaces.push_back(' ');
				} else {
					for (int i = 0; i < break_count; i++) {
						spaces.push_back('\n');
					}
				}
			} else {
				for (int i = ws_start; i < ws_end; i++) {
					spaces.push_back(src[i]);
				}
				if (ws_start == ws_end) {
					break; // No whitespace: the scalar ends at an indicator.
				}
			}
			if (peek() == '#' || (flow_level == 0 && column < min_indent)) {
				break;
			}
			if (peek() == 0) {
				break;
			}
		}

		Token t;
		t.type = TK_SCALAR;
		t.style = STYLE_PLAIN;
		t.line = start_line;
		t.column = start_column;
		t.value = String::utf32_unchecked(Span(chunks.ptr(), chunks.size()));
		add_token(t);
	}

	bool check_value() const {
		char32_t n = peek(1);
		if (is_blankz(n)) {
			return true;
		}
		if (flow_level > 0) {
			if (is_flow_indicator(n)) {
				return true;
			}
			// JSON-like keys: "a":b, [x]:y
			if (last_token_type == TK_FLOW_SEQUENCE_END || last_token_type == TK_FLOW_MAPPING_END) {
				return true;
			}
			if (last_token_type == TK_SCALAR && (last_token_style == STYLE_SINGLE_QUOTED || last_token_style == STYLE_DOUBLE_QUOTED)) {
				return true;
			}
		}
		return false;
	}

	void fetch_more_tokens() {
		scan_to_next_token();
		if (err->failed) {
			return;
		}
		stale_possible_simple_keys();
		if (err->failed) {
			return;
		}

		fetch_popped_indent = -1;
		fetch_popped_kind = INDENT_NONE;
		unwind_indent(column);
		fetch_enclosing_indent = indent;
		fetch_enclosing_kind = indent_kind;

		char32_t c = peek();
		if (pos >= len) {
			fetch_stream_end();
			return;
		}
		if (flow_level > 0 && indent >= 0 && c != ']' && c != '}' && only_blanks_since_line_start() && leading_spaces_of_line() <= indent) {
			error(vformat("this line is inside [ ] or { } and must be indented more than the line that opened it (at least %d spaces)", indent + 1));
			return;
		}
		if (c == 0) {
			error("found a NUL character, which is not allowed in YAML text");
			return;
		}
		if (column == 0) {
			if (c == '%') {
				fetch_directive();
				return;
			}
			if (c == '-' && at_document_marker()) {
				fetch_document_indicator(TK_DOCUMENT_START);
				return;
			}
			if (c == '.' && at_document_marker()) {
				fetch_document_indicator(TK_DOCUMENT_END);
				return;
			}
		}
		switch (c) {
			case '[':
				fetch_flow_collection_start(TK_FLOW_SEQUENCE_START);
				return;
			case '{':
				fetch_flow_collection_start(TK_FLOW_MAPPING_START);
				return;
			case ']':
				if (flow_level == 0) {
					error("found ']' without a matching '['");
					return;
				}
				fetch_flow_collection_end(TK_FLOW_SEQUENCE_END);
				return;
			case '}':
				if (flow_level == 0) {
					error("found '}' without a matching '{'");
					return;
				}
				fetch_flow_collection_end(TK_FLOW_MAPPING_END);
				return;
			case ',':
				if (flow_level == 0) {
					break; // Plain scalar check below handles the error.
				}
				fetch_flow_entry();
				return;
			case '-':
				if (is_blankz(peek(1))) {
					fetch_block_entry();
					return;
				}
				break;
			case '?':
				if (is_blankz(peek(1)) || (flow_level > 0 && is_flow_indicator(peek(1)))) {
					fetch_key();
					return;
				}
				break;
			case ':':
				if (check_value()) {
					fetch_value();
					return;
				}
				break;
			case '*':
				fetch_anchor_or_alias(TK_ALIAS);
				return;
			case '&':
				fetch_anchor_or_alias(TK_ANCHOR);
				return;
			case '!':
				fetch_tag();
				return;
			case '|':
				if (flow_level == 0) {
					fetch_block_scalar(false);
					return;
				}
				break;
			case '>':
				if (flow_level == 0) {
					fetch_block_scalar(true);
					return;
				}
				break;
			case '\'':
				fetch_flow_scalar(false);
				return;
			case '"':
				fetch_flow_scalar(true);
				return;
			default:
				break;
		}
		if (check_plain()) {
			fetch_plain();
			return;
		}
		if (c == '\t') {
			error("found a tab character used for indentation; YAML indentation must use spaces");
			return;
		}
		if (c == '@' || c == '`') {
			error(vformat("%s is reserved in YAML and can't start a value; put the value in quotes", char_description(c)));
			return;
		}
		if (c == ',' && flow_level == 0) {
			error("found ',' outside of [ ] or { }; put the value in quotes if the comma is part of the text");
			return;
		}
		error(vformat("found %s, which can't start a value here", char_description(c)));
	}

	bool need_more_tokens() {
		if (stream_end_produced) {
			return false;
		}
		if (head >= tokens.size()) {
			return true;
		}
		stale_possible_simple_keys();
		return next_possible_simple_key() == tokens_taken;
	}

public:
	Scanner(const String &p_text, ErrorState *p_err) {
		src = p_text.ptr();
		len = p_text.length();
		err = p_err;
		simple_keys.resize(1);
	}

	// Returns the next token without consuming it, or nullptr on error.
	const Token *peek_token() {
		if (err->failed) {
			return nullptr;
		}
		if (!stream_start_produced) {
			fetch_stream_start();
		}
		while (need_more_tokens()) {
			fetch_more_tokens();
			if (err->failed) {
				return nullptr;
			}
		}
		if (head >= tokens.size()) {
			return nullptr;
		}
		return &tokens[head];
	}

	void next_token() {
		if (head < tokens.size()) {
			head++;
			tokens_taken++;
			if (head == tokens.size()) {
				tokens.clear();
				head = 0;
			}
		}
	}
};

/* ---------------------------------------------------------------------- */
/* Node tree                                                               */
/* ---------------------------------------------------------------------- */

enum NodeKind : uint8_t {
	NODE_SCALAR,
	NODE_SEQUENCE,
	NODE_MAPPING,
	NODE_ALIAS,
};

struct Node {
	NodeKind kind = NODE_SCALAR;
	ScalarStyle style = STYLE_PLAIN;
	bool empty = false; // Implicit empty scalar (e.g. "key:" with no value).
	int line = 0;
	int column = 0;
	String tag; // Resolved tag, "" when there is none, "!" for the non-specific tag.
	String value; // Scalar text, or alias name.
	int alias_target = -1;
	LocalVector<int> children; // Sequence items, or key, value, key, value...
};

/* ---------------------------------------------------------------------- */
/* Parser: tokens -> nodes                                                 */
/* ---------------------------------------------------------------------- */

class Parser {
	Scanner *scanner = nullptr;
	ErrorState *err = nullptr;
	const ParseOptions *options = nullptr;

	HashMap<String, String> tag_handles;
	HashMap<String, int> anchors;
	HashSet<String> anchors_in_progress;

	const Token *peek() {
		return scanner->peek_token();
	}

	bool check(TokenType p_type) {
		const Token *t = peek();
		return t && t->type == p_type;
	}

	void error_at_token(const String &p_message, const Token *p_token) {
		if (p_token) {
			err->set(p_message, p_token->line, p_token->column);
		} else {
			err->set(p_message, -1, -1);
		}
	}

	int new_node(NodeKind p_kind, int p_line, int p_column) {
		Node n;
		n.kind = p_kind;
		n.line = p_line;
		n.column = p_column;
		nodes.push_back(n);
		return (int)nodes.size() - 1;
	}

	int empty_scalar(int p_line, int p_column) {
		int idx = new_node(NODE_SCALAR, p_line, p_column);
		nodes[idx].empty = true;
		return idx;
	}

	String resolve_tag(const Token &p_token) {
		if (p_token.verbatim) {
			return p_token.suffix;
		}
		if (p_token.value.is_empty()) {
			return "!"; // Non-specific.
		}
		const String *prefix = tag_handles.getptr(p_token.value);
		if (!prefix) {
			error_at_token(vformat("undefined tag handle '%s' (declare it with a %%TAG directive)", p_token.value), &p_token);
			return String();
		}
		return *prefix + p_token.suffix;
	}

	static bool is_subsequence(const String &p_needle, const String &p_haystack) {
		int j = 0;
		for (int i = 0; i < p_haystack.length() && j < p_needle.length(); i++) {
			if (p_haystack[i] == p_needle[j]) {
				j++;
			}
		}
		return j == p_needle.length();
	}

	String suggest_anchor(const String &p_name) const {
		String best;
		float best_score = 0.0f;
		for (const KeyValue<String, int> &E : anchors) {
			float score = p_name.similarity(E.key);
			// Typos that drop letters ("rivl" for "rival_defaults") still match.
			bool close = score > 0.5f || (p_name.length() >= 3 && p_name[0] == E.key[0] && is_subsequence(p_name, E.key));
			if (close && (best.is_empty() || score > best_score)) {
				best_score = score;
				best = E.key;
			}
		}
		return best;
	}

	String indentation_error(const Token &p_token) {
		bool is_seq = p_token.type == TK_BLOCK_SEQUENCE_START || p_token.type == TK_BLOCK_ENTRY;
		IndentKind wanted = is_seq ? INDENT_SEQUENCE : INDENT_MAPPING;
		int ref = -1;
		if (p_token.popped_kind == wanted && p_token.popped_indent > p_token.column) {
			ref = p_token.popped_indent;
		} else if (p_token.enclosing_kind == wanted && p_token.enclosing_indent != p_token.column) {
			ref = p_token.enclosing_indent;
		} else if (p_token.popped_indent > p_token.column) {
			ref = p_token.popped_indent;
			wanted = p_token.popped_kind;
		}
		String what = is_seq ? "this '-'" : "this key";
		if (ref >= 0) {
			return vformat("bad indentation: %s is at column %d but the %s above starts at column %d", what, p_token.column + 1, wanted == INDENT_SEQUENCE ? "list" : "keys", ref + 1);
		}
		return vformat("bad indentation: %s at column %d doesn't line up with the lines above it", what, p_token.column + 1);
	}

	void unexpected_in_block(const Token *p_token, bool p_in_sequence, const Node &p_collection) {
		if (!p_token) {
			return;
		}
		if (p_token->type == TK_BLOCK_SEQUENCE_START || p_token->type == TK_BLOCK_MAPPING_START) {
			error_at_token(indentation_error(*p_token), p_token);
			return;
		}
		if (p_in_sequence) {
			if (p_token->type == TK_KEY) {
				error_at_token(vformat("expected another '-' item of the list that starts on line %d, but found a key at the same indentation (indent the key under a '-', or check the indentation)", p_collection.line + 1), p_token);
			} else {
				error_at_token(vformat("expected another '-' item of the list that starts on line %d, but found %s", p_collection.line + 1, token_description(*p_token)), p_token);
			}
		} else {
			if (p_token->type == TK_BLOCK_ENTRY) {
				error_at_token(vformat("expected a key of the mapping that starts on line %d, but found a '-' list item at the same indentation (a list under a key must be indented, or start the line with 'key:')", p_collection.line + 1), p_token);
			} else if (p_token->type == TK_SCALAR) {
				error_at_token(vformat("expected a 'key: value' line of the mapping that starts on line %d, but found %s without a ':'", p_collection.line + 1, token_description(*p_token)), p_token);
			} else {
				error_at_token(vformat("expected a key of the mapping that starts on line %d, but found %s", p_collection.line + 1, token_description(*p_token)), p_token);
			}
		}
	}

	int parse_node(bool p_block, bool p_indentless_sequence, int p_depth) {
		const Token *t = peek();
		if (!t) {
			return -1;
		}
		if (p_depth > options->max_depth) {
			error_at_token(vformat("the document is nested too deeply (max_depth is %d)", options->max_depth), t);
			return -1;
		}

		if (t->type == TK_ALIAS) {
			String name = t->value;
			int idx = new_node(NODE_ALIAS, t->line, t->column);
			nodes[idx].value = name;
			if (anchors_in_progress.has(name)) {
				error_at_token(vformat("the alias '*%s' is used inside its own anchor; recursive structures are not supported", name), t);
				return -1;
			}
			const int *target = anchors.getptr(name);
			if (!target) {
				String suggestion = suggest_anchor(name);
				if (!suggestion.is_empty()) {
					error_at_token(vformat("unknown alias '*%s' (did you mean '*%s'?)", name, suggestion), t);
				} else {
					error_at_token(vformat("unknown alias '*%s' (no anchor '&%s' is defined before this point)", name, name), t);
				}
				return -1;
			}
			nodes[idx].alias_target = *target;
			scanner->next_token();
			return idx;
		}

		String anchor;
		String tag;
		bool has_anchor = false;
		bool has_tag = false;
		int start_line = t->line;
		int start_column = t->column;
		int prop_line = -1;
		while (t && (t->type == TK_ANCHOR || t->type == TK_TAG)) {
			if (t->type == TK_ANCHOR) {
				if (has_anchor) {
					error_at_token("a value can only have one anchor", t);
					return -1;
				}
				has_anchor = true;
				anchor = t->value;
			} else {
				if (has_tag) {
					error_at_token("a value can only have one tag", t);
					return -1;
				}
				has_tag = true;
				tag = resolve_tag(*t);
				if (err->failed) {
					return -1;
				}
			}
			prop_line = t->line;
			scanner->next_token();
			t = peek();
		}
		if (!t) {
			return -1;
		}
		if (has_anchor) {
			anchors_in_progress.insert(anchor);
		}

		int idx = -1;
		if (p_block && p_indentless_sequence && t->type == TK_BLOCK_ENTRY) {
			idx = parse_indentless_sequence(p_depth);
		} else if (t->type == TK_SCALAR) {
			idx = new_node(NODE_SCALAR, t->line, t->column);
			nodes[idx].style = t->style;
			nodes[idx].value = t->value;
			scanner->next_token();
		} else if (t->type == TK_FLOW_SEQUENCE_START) {
			idx = parse_flow_sequence(p_depth);
		} else if (t->type == TK_FLOW_MAPPING_START) {
			idx = parse_flow_mapping(p_depth);
		} else if (p_block && t->type == TK_BLOCK_SEQUENCE_START) {
			idx = parse_block_sequence(p_depth);
		} else if (p_block && t->type == TK_BLOCK_MAPPING_START) {
			idx = parse_block_mapping(p_depth);
		} else if (has_anchor || has_tag) {
			idx = empty_scalar(start_line, start_column);
		} else {
			error_at_token(vformat("expected a value (text, a list or a mapping), but found %s", token_description(*t)), t);
			return -1;
		}
		(void)prop_line;
		if (idx < 0 || err->failed) {
			return -1;
		}
		if (has_tag) {
			nodes[idx].tag = tag;
		}
		if (has_anchor) {
			anchors_in_progress.erase(anchor);
			anchors[anchor] = idx;
		}
		if (has_anchor || has_tag) {
			nodes[idx].line = start_line;
			nodes[idx].column = start_column;
		}
		return idx;
	}

	int parse_block_sequence(int p_depth) {
		const Token *t = peek();
		int idx = new_node(NODE_SEQUENCE, t->line, t->column);
		scanner->next_token(); // BLOCK-SEQUENCE-START
		while (true) {
			t = peek();
			if (!t) {
				return -1;
			}
			if (t->type == TK_BLOCK_ENTRY) {
				int l = t->line;
				int c = t->column;
				scanner->next_token();
				t = peek();
				if (!t) {
					return -1;
				}
				int child;
				if (t->type == TK_BLOCK_ENTRY || t->type == TK_BLOCK_END) {
					child = empty_scalar(l, c);
				} else {
					child = parse_node(true, false, p_depth + 1);
					if (child < 0) {
						return -1;
					}
				}
				nodes[idx].children.push_back(child);
			} else if (t->type == TK_BLOCK_END) {
				scanner->next_token();
				return idx;
			} else {
				unexpected_in_block(t, true, nodes[idx]);
				return -1;
			}
		}
	}

	int parse_indentless_sequence(int p_depth) {
		const Token *t = peek();
		int idx = new_node(NODE_SEQUENCE, t->line, t->column);
		while (true) {
			t = peek();
			if (!t) {
				return -1;
			}
			if (t->type != TK_BLOCK_ENTRY) {
				return idx;
			}
			int l = t->line;
			int c = t->column;
			scanner->next_token();
			t = peek();
			if (!t) {
				return -1;
			}
			int child;
			if (t->type == TK_BLOCK_ENTRY || t->type == TK_KEY || t->type == TK_VALUE || t->type == TK_BLOCK_END) {
				child = empty_scalar(l, c);
			} else {
				child = parse_node(true, false, p_depth + 1);
				if (child < 0) {
					return -1;
				}
			}
			nodes[idx].children.push_back(child);
		}
	}

	int parse_block_mapping(int p_depth) {
		const Token *t = peek();
		int idx = new_node(NODE_MAPPING, t->line, t->column);
		scanner->next_token(); // BLOCK-MAPPING-START
		while (true) {
			t = peek();
			if (!t) {
				return -1;
			}
			int key = -1;
			int value = -1;
			if (t->type == TK_KEY) {
				int l = t->line;
				int c = t->column;
				scanner->next_token();
				t = peek();
				if (!t) {
					return -1;
				}
				if (t->type != TK_KEY && t->type != TK_VALUE && t->type != TK_BLOCK_END) {
					key = parse_node(true, true, p_depth + 1);
					if (key < 0) {
						return -1;
					}
				} else {
					key = empty_scalar(l, c);
				}
				t = peek();
				if (!t) {
					return -1;
				}
				if (t->type == TK_VALUE) {
					int vl = t->line;
					int vc = t->column;
					scanner->next_token();
					t = peek();
					if (!t) {
						return -1;
					}
					if (t->type != TK_KEY && t->type != TK_VALUE && t->type != TK_BLOCK_END) {
						value = parse_node(true, true, p_depth + 1);
						if (value < 0) {
							return -1;
						}
					} else {
						value = empty_scalar(vl, vc);
					}
				} else {
					value = empty_scalar(t->line, t->column);
				}
			} else if (t->type == TK_VALUE) {
				key = empty_scalar(t->line, t->column);
				int vl = t->line;
				int vc = t->column;
				scanner->next_token();
				t = peek();
				if (!t) {
					return -1;
				}
				if (t->type != TK_KEY && t->type != TK_VALUE && t->type != TK_BLOCK_END) {
					value = parse_node(true, true, p_depth + 1);
					if (value < 0) {
						return -1;
					}
				} else {
					value = empty_scalar(vl, vc);
				}
			} else if (t->type == TK_BLOCK_END) {
				scanner->next_token();
				return idx;
			} else {
				unexpected_in_block(t, false, nodes[idx]);
				return -1;
			}
			nodes[idx].children.push_back(key);
			nodes[idx].children.push_back(value);
		}
	}

	int parse_flow_sequence(int p_depth) {
		const Token *t = peek();
		int idx = new_node(NODE_SEQUENCE, t->line, t->column);
		int start_line = t->line;
		scanner->next_token(); // '['
		bool first = true;
		while (true) {
			t = peek();
			if (!t) {
				return -1;
			}
			if (t->type == TK_FLOW_SEQUENCE_END) {
				scanner->next_token();
				return idx;
			}
			if (!first) {
				if (t->type != TK_FLOW_ENTRY) {
					if (t->type == TK_STREAM_END || t->type == TK_DOCUMENT_START || t->type == TK_DOCUMENT_END) {
						error_at_token(vformat("the list opened with '[' on line %d is never closed (expected ']')", start_line + 1), t);
					} else {
						error_at_token(vformat("expected ',' or ']' in the list that starts on line %d, but found %s", start_line + 1, token_description(*t)), t);
					}
					return -1;
				}
				scanner->next_token();
				t = peek();
				if (!t) {
					return -1;
				}
				if (t->type == TK_FLOW_SEQUENCE_END) {
					scanner->next_token();
					return idx;
				}
			}
			first = false;
			if (t->type == TK_FLOW_ENTRY) {
				error_at_token("found an empty item in a [ ] list (two commas in a row?)", t);
				return -1;
			}
			int child;
			if (t->type == TK_KEY || t->type == TK_VALUE) {
				// Single pair mapping: [a: b]
				child = new_node(NODE_MAPPING, t->line, t->column);
				int key;
				int value;
				if (t->type == TK_KEY) {
					int l = t->line;
					int c = t->column;
					scanner->next_token();
					t = peek();
					if (!t) {
						return -1;
					}
					if (t->type != TK_VALUE && t->type != TK_FLOW_ENTRY && t->type != TK_FLOW_SEQUENCE_END) {
						key = parse_node(false, false, p_depth + 2);
						if (key < 0) {
							return -1;
						}
					} else {
						key = empty_scalar(l, c);
					}
				} else {
					key = empty_scalar(t->line, t->column);
				}
				t = peek();
				if (!t) {
					return -1;
				}
				if (t->type == TK_VALUE) {
					int l = t->line;
					int c = t->column;
					scanner->next_token();
					t = peek();
					if (!t) {
						return -1;
					}
					if (t->type != TK_FLOW_ENTRY && t->type != TK_FLOW_SEQUENCE_END) {
						value = parse_node(false, false, p_depth + 2);
						if (value < 0) {
							return -1;
						}
					} else {
						value = empty_scalar(l, c);
					}
				} else {
					value = empty_scalar(t->line, t->column);
				}
				nodes[child].children.push_back(key);
				nodes[child].children.push_back(value);
			} else {
				child = parse_node(false, false, p_depth + 1);
				if (child < 0) {
					return -1;
				}
			}
			nodes[idx].children.push_back(child);
		}
	}

	int parse_flow_mapping(int p_depth) {
		const Token *t = peek();
		int idx = new_node(NODE_MAPPING, t->line, t->column);
		int start_line = t->line;
		scanner->next_token(); // '{'
		bool first = true;
		while (true) {
			t = peek();
			if (!t) {
				return -1;
			}
			if (t->type == TK_FLOW_MAPPING_END) {
				scanner->next_token();
				return idx;
			}
			if (!first) {
				if (t->type != TK_FLOW_ENTRY) {
					if (t->type == TK_STREAM_END || t->type == TK_DOCUMENT_START || t->type == TK_DOCUMENT_END) {
						error_at_token(vformat("the mapping opened with '{' on line %d is never closed (expected '}')", start_line + 1), t);
					} else {
						error_at_token(vformat("expected ',' or '}' in the mapping that starts on line %d, but found %s", start_line + 1, token_description(*t)), t);
					}
					return -1;
				}
				scanner->next_token();
				t = peek();
				if (!t) {
					return -1;
				}
				if (t->type == TK_FLOW_MAPPING_END) {
					scanner->next_token();
					return idx;
				}
			}
			first = false;
			if (t->type == TK_FLOW_ENTRY) {
				error_at_token("found an empty entry in a { } mapping (two commas in a row?)", t);
				return -1;
			}
			int key;
			int value;
			if (t->type == TK_KEY) {
				int l = t->line;
				int c = t->column;
				scanner->next_token();
				t = peek();
				if (!t) {
					return -1;
				}
				if (t->type != TK_VALUE && t->type != TK_FLOW_ENTRY && t->type != TK_FLOW_MAPPING_END) {
					key = parse_node(false, false, p_depth + 1);
					if (key < 0) {
						return -1;
					}
				} else {
					key = empty_scalar(l, c);
				}
				t = peek();
				if (!t) {
					return -1;
				}
				if (t->type == TK_VALUE) {
					int vl = t->line;
					int vc = t->column;
					scanner->next_token();
					t = peek();
					if (!t) {
						return -1;
					}
					if (t->type != TK_FLOW_ENTRY && t->type != TK_FLOW_MAPPING_END) {
						value = parse_node(false, false, p_depth + 1);
						if (value < 0) {
							return -1;
						}
					} else {
						value = empty_scalar(vl, vc);
					}
				} else {
					value = empty_scalar(t->line, t->column);
				}
			} else if (t->type == TK_VALUE) {
				key = empty_scalar(t->line, t->column);
				int vl = t->line;
				int vc = t->column;
				scanner->next_token();
				t = peek();
				if (!t) {
					return -1;
				}
				if (t->type != TK_FLOW_ENTRY && t->type != TK_FLOW_MAPPING_END) {
					value = parse_node(false, false, p_depth + 1);
					if (value < 0) {
						return -1;
					}
				} else {
					value = empty_scalar(vl, vc);
				}
			} else {
				key = parse_node(false, false, p_depth + 1);
				if (key < 0) {
					return -1;
				}
				t = peek();
				if (!t) {
					return -1;
				}
				value = empty_scalar(t->line, t->column);
			}
			nodes[idx].children.push_back(key);
			nodes[idx].children.push_back(value);
		}
	}

	void reset_document_state() {
		tag_handles.clear();
		tag_handles["!"] = "!";
		tag_handles["!!"] = TAG_PREFIX_CORE;
		anchors.clear();
		anchors_in_progress.clear();
	}

public:
	LocalVector<Node> nodes;

	Parser(Scanner *p_scanner, ErrorState *p_err, const ParseOptions *p_options) {
		scanner = p_scanner;
		err = p_err;
		options = p_options;
	}

	// Parses the next document. Returns false at the end of the stream.
	// r_root is -1 for an empty document.
	bool parse_document(int &r_root) {
		r_root = -1;
		nodes.clear();
		reset_document_state();

		const Token *t = peek();
		if (!t) {
			return false;
		}
		if (t->type == TK_STREAM_START) {
			scanner->next_token();
			t = peek();
			if (!t) {
				return false;
			}
		}
		// Stray document end markers.
		while (t && t->type == TK_DOCUMENT_END) {
			scanner->next_token();
			t = peek();
		}
		if (!t) {
			return false;
		}
		if (t->type == TK_STREAM_END) {
			return false;
		}

		bool has_directives = false;
		bool seen_version = false;
		while (t && (t->type == TK_VERSION_DIRECTIVE || t->type == TK_TAG_DIRECTIVE)) {
			has_directives = true;
			if (t->type == TK_VERSION_DIRECTIVE) {
				if (seen_version) {
					error_at_token("duplicate %YAML directive", t);
					return false;
				}
				seen_version = true;
			} else {
				tag_handles[t->value] = t->suffix;
			}
			scanner->next_token();
			t = peek();
		}
		if (!t) {
			return false;
		}

		bool explicit_start = false;
		if (t->type == TK_DOCUMENT_START) {
			explicit_start = true;
			scanner->next_token();
			t = peek();
			if (!t) {
				return false;
			}
		} else if (has_directives) {
			error_at_token(vformat("expected '---' after the directives, but found %s", token_description(*t)), t);
			return false;
		}

		if (t->type == TK_DOCUMENT_START || t->type == TK_DOCUMENT_END || t->type == TK_STREAM_END || t->type == TK_VERSION_DIRECTIVE || t->type == TK_TAG_DIRECTIVE) {
			r_root = -1; // Empty document ("---" followed by nothing).
		} else {
			r_root = parse_node(true, false, 1);
			if (r_root < 0 || err->failed) {
				return false;
			}
		}
		(void)explicit_start;

		t = peek();
		if (!t) {
			return false;
		}
		if (t->type == TK_DOCUMENT_END) {
			scanner->next_token();
		} else if (t->type != TK_DOCUMENT_START && t->type != TK_STREAM_END) {
			if (t->type == TK_BLOCK_SEQUENCE_START || t->type == TK_BLOCK_MAPPING_START) {
				error_at_token(indentation_error(*t), t);
			} else if (t->type == TK_VERSION_DIRECTIVE || t->type == TK_TAG_DIRECTIVE) {
				error_at_token("a directive must be preceded by '...' when it follows a document", t);
			} else {
				error_at_token(vformat("expected the end of the document, but found %s (check the indentation of this line)", token_description(*t)), t);
			}
			return false;
		}
		return true;
	}
};

/* ---------------------------------------------------------------------- */
/* Construction: nodes -> Variant                                          */
/* ---------------------------------------------------------------------- */

class Constructor {
	const LocalVector<Node> *nodes = nullptr;
	ErrorState *err = nullptr;
	const ParseOptions *options = nullptr;
	int alias_level = 0;
	int64_t alias_expansion = 0;

	void error_at_node(const String &p_message, const Node &p_node) {
		err->set(p_message, p_node.line, p_node.column);
	}

	static bool is_digits(const String &s, int from, int to, int base) {
		if (from >= to) {
			return false;
		}
		for (int i = from; i < to; i++) {
			char32_t c = s[i];
			bool ok = false;
			if (base == 10) {
				ok = c >= '0' && c <= '9';
			} else if (base == 8) {
				ok = c >= '0' && c <= '7';
			} else {
				ok = is_hex(c);
			}
			if (!ok) {
				return false;
			}
		}
		return true;
	}

	// Parses an integer in [from, to). Returns false on overflow.
	static bool parse_int_digits(const String &s, int from, int to, int base, bool negative, int64_t &r_value) {
		uint64_t limit = negative ? (uint64_t)INT64_MAX + 1 : (uint64_t)INT64_MAX;
		uint64_t v = 0;
		for (int i = from; i < to; i++) {
			uint64_t d = (uint64_t)hex_value(s[i]);
			if (v > (limit - d) / (uint64_t)base) {
				return false;
			}
			v = v * base + d;
		}
		if (negative) {
			r_value = v == (uint64_t)INT64_MAX + 1 ? INT64_MIN : -(int64_t)v;
		} else {
			r_value = (int64_t)v;
		}
		return true;
	}

	enum IntResult {
		INT_NO,
		INT_OK,
		INT_OVERFLOW,
	};

	static IntResult resolve_int_core(const String &s, int64_t &r_value) {
		int n = s.length();
		if (n == 0) {
			return INT_NO;
		}
		if (n > 2 && s[0] == '0' && (s[1] == 'x' || s[1] == 'o')) {
			int base = s[1] == 'x' ? 16 : 8;
			if (!is_digits(s, 2, n, base)) {
				return INT_NO;
			}
			return parse_int_digits(s, 2, n, base, false, r_value) ? INT_OK : INT_OVERFLOW;
		}
		int start = 0;
		bool negative = false;
		if (s[0] == '-' || s[0] == '+') {
			negative = s[0] == '-';
			start = 1;
		}
		if (!is_digits(s, start, n, 10)) {
			return INT_NO;
		}
		return parse_int_digits(s, start, n, 10, negative, r_value) ? INT_OK : INT_OVERFLOW;
	}

	static IntResult resolve_int_json(const String &s, int64_t &r_value) {
		int n = s.length();
		int start = 0;
		bool negative = false;
		if (n > 0 && s[0] == '-') {
			negative = true;
			start = 1;
		}
		if (!is_digits(s, start, n, 10)) {
			return INT_NO;
		}
		if (s[start] == '0' && n - start > 1) {
			return INT_NO;
		}
		return parse_int_digits(s, start, n, 10, negative, r_value) ? INT_OK : INT_OVERFLOW;
	}

	static bool resolve_float_core(const String &s, double &r_value) {
		int n = s.length();
		if (n == 0) {
			return false;
		}
		int i = 0;
		bool negative = false;
		if (s[0] == '-' || s[0] == '+') {
			negative = s[0] == '-';
			i = 1;
		}
		String rest = s.substr(i);
		if (rest == ".inf" || rest == ".Inf" || rest == ".INF") {
			r_value = negative ? -Math::INF : Math::INF;
			return true;
		}
		if (i == 0 && (rest == ".nan" || rest == ".NaN" || rest == ".NAN")) {
			r_value = Math::NaN;
			return true;
		}
		// [0-9]+ ( . [0-9]* )? | . [0-9]+   then  ( [eE] [-+]? [0-9]+ )?
		int int_digits = 0;
		while (i < n && s[i] >= '0' && s[i] <= '9') {
			i++;
			int_digits++;
		}
		int frac_digits = 0;
		bool dot = false;
		if (i < n && s[i] == '.') {
			dot = true;
			i++;
			while (i < n && s[i] >= '0' && s[i] <= '9') {
				i++;
				frac_digits++;
			}
		}
		if (int_digits == 0 && frac_digits == 0) {
			return false;
		}
		if (int_digits == 0 && !dot) {
			return false;
		}
		bool exp = false;
		if (i < n && (s[i] == 'e' || s[i] == 'E')) {
			exp = true;
			i++;
			if (i < n && (s[i] == '-' || s[i] == '+')) {
				i++;
			}
			int exp_digits = 0;
			while (i < n && s[i] >= '0' && s[i] <= '9') {
				i++;
				exp_digits++;
			}
			if (exp_digits == 0) {
				return false;
			}
		}
		if (i != n) {
			return false;
		}
		if (!dot && !exp) {
			return false; // That's an int.
		}
		String num = s;
		if (num[0] == '+') {
			num = num.substr(1);
		}
		r_value = num.to_float();
		return true;
	}

	static bool resolve_float_json(const String &s, double &r_value) {
		int n = s.length();
		int i = 0;
		if (i < n && s[i] == '-') {
			i++;
		}
		int start = i;
		while (i < n && s[i] >= '0' && s[i] <= '9') {
			i++;
		}
		if (i == start || (s[start] == '0' && i - start > 1)) {
			return false;
		}
		bool dot = false;
		bool exp = false;
		if (i < n && s[i] == '.') {
			dot = true;
			i++;
			while (i < n && s[i] >= '0' && s[i] <= '9') {
				i++;
			}
		}
		if (i < n && (s[i] == 'e' || s[i] == 'E')) {
			exp = true;
			i++;
			if (i < n && (s[i] == '-' || s[i] == '+')) {
				i++;
			}
			int d = i;
			while (i < n && s[i] >= '0' && s[i] <= '9') {
				i++;
			}
			if (i == d) {
				return false;
			}
		}
		if (i != n || (!dot && !exp)) {
			return false;
		}
		r_value = s.to_float();
		return true;
	}

	static bool is_null_core(const String &s) {
		return s.is_empty() || s == "~" || s == "null" || s == "Null" || s == "NULL";
	}

	static int bool_core(const String &s) {
		if (s == "true" || s == "True" || s == "TRUE") {
			return 1;
		}
		if (s == "false" || s == "False" || s == "FALSE") {
			return 0;
		}
		return -1;
	}

	Variant resolve_plain(const Node &p_node) {
		const String &s = p_node.value;
		switch (options->schema) {
			case SCHEMA_FAILSAFE:
				return s;
			case SCHEMA_JSON: {
				if (p_node.empty || s == "null") {
					return Variant();
				}
				if (s == "true") {
					return true;
				}
				if (s == "false") {
					return false;
				}
				int64_t iv = 0;
				IntResult ir = resolve_int_json(s, iv);
				if (ir == INT_OK) {
					return iv;
				}
				if (ir == INT_OVERFLOW) {
					error_at_node(vformat("the integer %s is too large (integers must fit in 64 bits)", s), p_node);
					return Variant();
				}
				double fv = 0;
				if (resolve_float_json(s, fv)) {
					return fv;
				}
				error_at_node(vformat("%s is not a valid JSON-schema value (null, true, false, a number, or a quoted string)", quote_for_message(s)), p_node);
				return Variant();
			}
			case SCHEMA_CORE:
			default: {
				if (p_node.empty || is_null_core(s)) {
					return Variant();
				}
				int b = bool_core(s);
				if (b >= 0) {
					return b == 1;
				}
				char32_t c0 = s[0];
				if ((c0 >= '0' && c0 <= '9') || c0 == '-' || c0 == '+' || c0 == '.') {
					int64_t iv = 0;
					IntResult ir = resolve_int_core(s, iv);
					if (ir == INT_OK) {
						return iv;
					}
					if (ir == INT_OVERFLOW) {
						error_at_node(vformat("the integer %s is too large (integers must fit in 64 bits); quote it to keep it as text", s), p_node);
						return Variant();
					}
					double fv = 0;
					if (resolve_float_core(s, fv)) {
						return fv;
					}
				}
				return s;
			}
		}
	}

	Variant construct_core_scalar_tag(const Node &p_node, const String &p_name, bool &r_handled) {
		r_handled = true;
		const String &s = p_node.value;
		if (p_name == "str") {
			return s;
		}
		if (p_name == "null") {
			if (is_null_core(s) || p_node.empty) {
				return Variant();
			}
			error_at_node(vformat("%s is not a valid !!null value", quote_for_message(s)), p_node);
			return Variant();
		}
		if (p_name == "bool") {
			int b = bool_core(s);
			if (b < 0) {
				error_at_node(vformat("%s is not a valid !!bool value (use true or false)", quote_for_message(s)), p_node);
				return Variant();
			}
			return b == 1;
		}
		if (p_name == "int") {
			int64_t iv = 0;
			IntResult ir = resolve_int_core(s.strip_edges(), iv);
			if (ir == INT_OK) {
				return iv;
			}
			if (ir == INT_OVERFLOW) {
				error_at_node(vformat("the integer %s is too large (integers must fit in 64 bits)", s), p_node);
			} else {
				error_at_node(vformat("%s is not a valid !!int value", quote_for_message(s)), p_node);
			}
			return Variant();
		}
		if (p_name == "float") {
			String t = s.strip_edges();
			double fv = 0;
			if (resolve_float_core(t, fv)) {
				return fv;
			}
			int64_t iv = 0;
			if (resolve_int_core(t, iv) == INT_OK) {
				return (double)iv;
			}
			if (t.is_valid_float()) {
				return t.to_float();
			}
			error_at_node(vformat("%s is not a valid !!float value", quote_for_message(s)), p_node);
			return Variant();
		}
		if (p_name == "binary") {
			CharString ascii;
			String clean;
			for (int i = 0; i < s.length(); i++) {
				char32_t c = s[i];
				if (is_blankz(c)) {
					continue;
				}
				const bool base64_char = (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '+' || c == '/' || c == '=';
				if (!base64_char) {
					error_at_node(vformat("invalid character %s in !!binary value (expected base64 text)", char_description(c)), p_node);
					return Variant();
				}
				clean += c;
			}
			ascii = clean.ascii();
			PackedByteArray out;
			if (ascii.length() == 0) {
				return out;
			}
			size_t max_len = (size_t)ascii.length() / 4 * 3 + 4;
			out.resize(max_len);
			size_t written = 0;
			Error e = CryptoCore::b64_decode(out.ptrw(), max_len, &written, (const uint8_t *)ascii.get_data(), ascii.length());
			if (e != OK) {
				error_at_node("invalid base64 data in !!binary value", p_node);
				return Variant();
			}
			out.resize(written);
			return out;
		}
		if (p_name == "timestamp") {
			return s;
		}
		r_handled = false;
		return Variant();
	}

	bool is_godot_tag(const String &p_tag) const {
		if (!options->godot_tags) {
			return false;
		}
		return p_tag == "!Vector2" || p_tag == "!Vector2i" || p_tag == "!Vector3" || p_tag == "!Vector3i" || p_tag == "!Vector4" || p_tag == "!Vector4i" || p_tag == "!Rect2" || p_tag == "!Rect2i" || p_tag == "!Color" || p_tag == "!Res" || p_tag == "!NodePath" || p_tag == "!StringName";
	}

	bool is_known_core_tag(const String &p_tag) const {
		if (!p_tag.begins_with(TAG_PREFIX_CORE)) {
			return false;
		}
		String name = p_tag.substr(strlen(TAG_PREFIX_CORE));
		return name == "str" || name == "int" || name == "float" || name == "bool" || name == "null" || name == "binary" || name == "timestamp" || name == "seq" || name == "map" || name == "set" || name == "omap" || name == "pairs" || name == "merge" || name == "value";
	}

	bool numbers_from(const Variant &p_value, int p_min, int p_max, bool p_ints_only, double *r_out, int &r_count) {
		if (p_value.get_type() != Variant::ARRAY) {
			return false;
		}
		Array a = p_value;
		if (a.size() < p_min || a.size() > p_max) {
			return false;
		}
		for (int i = 0; i < a.size(); i++) {
			Variant::Type t = a[i].get_type();
			if (t == Variant::INT) {
				r_out[i] = (double)(int64_t)a[i];
			} else if (t == Variant::FLOAT && !p_ints_only) {
				r_out[i] = (double)a[i];
			} else {
				return false;
			}
		}
		r_count = a.size();
		return true;
	}

	Variant construct_godot(const Node &p_node, const String &p_tag, const Variant &p_value) {
		String name = p_tag.substr(1);
		double v[4] = { 0, 0, 0, 0 };
		int count = 0;
		struct Shape {
			const char *name;
			int size;
			bool ints;
		};
		static const Shape shapes[] = {
			{ "Vector2", 2, false },
			{ "Vector2i", 2, true },
			{ "Vector3", 3, false },
			{ "Vector3i", 3, true },
			{ "Vector4", 4, false },
			{ "Vector4i", 4, true },
			{ "Rect2", 4, false },
			{ "Rect2i", 4, true },
		};
		for (const Shape &shape : shapes) {
			if (name != shape.name) {
				continue;
			}
			if (!numbers_from(p_value, shape.size, shape.size, shape.ints, v, count)) {
				String got;
				if (p_value.get_type() == Variant::ARRAY) {
					got = vformat("a list of %d item(s)", ((Array)p_value).size());
				} else {
					got = Variant::get_type_name(p_value.get_type()).to_lower();
				}
				error_at_node(vformat("%s expects a list of %d %s, like %s, but got %s", p_tag, shape.size, shape.ints ? "integers" : "numbers", shape.size == 2 ? "[1, 2]" : (shape.size == 3 ? "[1, 2, 3]" : "[1, 2, 3, 4]"), got), p_node);
				return Variant();
			}
			if (name == "Vector2") {
				return Vector2(v[0], v[1]);
			}
			if (name == "Vector2i") {
				return Vector2i((int32_t)v[0], (int32_t)v[1]);
			}
			if (name == "Vector3") {
				return Vector3(v[0], v[1], v[2]);
			}
			if (name == "Vector3i") {
				return Vector3i((int32_t)v[0], (int32_t)v[1], (int32_t)v[2]);
			}
			if (name == "Vector4") {
				return Vector4(v[0], v[1], v[2], v[3]);
			}
			if (name == "Vector4i") {
				return Vector4i((int32_t)v[0], (int32_t)v[1], (int32_t)v[2], (int32_t)v[3]);
			}
			if (name == "Rect2") {
				return Rect2(v[0], v[1], v[2], v[3]);
			}
			return Rect2i((int32_t)v[0], (int32_t)v[1], (int32_t)v[2], (int32_t)v[3]);
		}
		if (name == "Color") {
			if (p_value.get_type() == Variant::STRING) {
				String s = p_value;
				if (Color::html_is_valid(s)) {
					return Color::html(s);
				}
				Color named = Color::from_string(s, Color(-1, -1, -1, -1));
				if (named.a != -1) {
					return named;
				}
				error_at_node(vformat("!Color expects a colour like \"#e8643c\", a colour name, or [r, g, b(, a)], but got %s", quote_for_message(s)), p_node);
				return Variant();
			}
			if (!numbers_from(p_value, 3, 4, false, v, count)) {
				error_at_node("!Color expects a colour like \"#e8643c\", a colour name, or a list of 3 or 4 numbers [r, g, b(, a)]", p_node);
				return Variant();
			}
			return Color(v[0], v[1], v[2], count == 4 ? v[3] : 1.0);
		}
		if (name == "Res" || name == "NodePath" || name == "StringName") {
			if (p_value.get_type() != Variant::STRING) {
				error_at_node(vformat("%s expects a text value, like %s \"%s\"", p_tag, p_tag, name == "Res" ? "res://icon.svg" : "path"), p_node);
				return Variant();
			}
			String s = p_value;
			if (name == "NodePath") {
				return NodePath(s);
			}
			if (name == "StringName") {
				return StringName(s);
			}
			if (s.is_empty()) {
				error_at_node("!Res needs a resource path, like !Res \"res://icon.svg\"", p_node);
				return Variant();
			}
			// Only project resources: YAML may come from players or mods, so it
			// must not be able to load files from user:// or the file system.
			const bool project_path = (s.begins_with("res://") || s.begins_with("uid://")) && s.find("..") < 0 && s.find_char('\\') < 0;
			if (!project_path) {
				error_at_node(vformat("!Res can only load project resources (paths starting with res:// or uid://, without \"..\"), not %s", quote_for_message(s)), p_node);
				return Variant();
			}
			Error load_err = OK;
			Ref<Resource> res = ResourceLoader::load(s, "", ResourceFormatLoader::CACHE_MODE_REUSE, &load_err);
			if (res.is_null()) {
				error_at_node(vformat("!Res could not load the resource '%s'", s), p_node);
				return Variant();
			}
			return res;
		}
		return p_value;
	}

	Variant wrap_unknown(const Node &p_node, const String &p_tag, const Variant &p_value) {
		switch (options->unknown_tags) {
			case UNKNOWN_TAGS_IGNORE:
				return p_value;
			case UNKNOWN_TAGS_ERROR:
				error_at_node(vformat("unknown tag '%s'", p_tag), p_node);
				return Variant();
			case UNKNOWN_TAGS_WRAP:
			default: {
				Dictionary d;
				d["__tag"] = p_tag;
				d["value"] = p_value;
				return d;
			}
		}
	}

	bool count_node(const Node &p_node) {
		if (alias_level > 0) {
			alias_expansion++;
			if (alias_expansion > options->max_alias_expansion) {
				error_at_node(vformat("aliases expand to too many values (max_alias_expansion is %d); this looks like a \"billion laughs\" alias bomb", options->max_alias_expansion), p_node);
				return false;
			}
		}
		return true;
	}

	Variant construct_untagged(int p_idx, int p_depth);

	// Adds the keys of p_source (a mapping or a list of mappings) that are not
	// in r_target yet, so an earlier mapping in a merge list wins.
	void merge_into(Dictionary &r_target, const Variant &p_source, const Node &p_node) {
		if (p_source.get_type() == Variant::DICTIONARY) {
			Dictionary src = p_source;
			for (const KeyValue<Variant, Variant> &kv : src) {
				if (!r_target.has(kv.key)) {
					r_target[kv.key] = kv.value;
				}
			}
			return;
		}
		if (p_source.get_type() == Variant::ARRAY) {
			Array list = p_source;
			for (int i = 0; i < list.size(); i++) {
				if (list[i].get_type() != Variant::DICTIONARY) {
					error_at_node("the merge key '<<' expects a mapping or a list of mappings (like '<<: [*a, *b]')", p_node);
					return;
				}
				merge_into(r_target, list[i], p_node);
				if (err->failed) {
					return;
				}
			}
			return;
		}
		error_at_node("the merge key '<<' expects a mapping or a list of mappings (like '<<: *defaults')", p_node);
	}

	bool is_merge_key(const Node &p_key_node) const {
		if (!options->merge_keys || options->schema == SCHEMA_FAILSAFE) {
			return false;
		}
		if (p_key_node.kind != NODE_SCALAR || p_key_node.value != "<<") {
			return false;
		}
		if (p_key_node.tag == String(TAG_PREFIX_CORE) + "merge") {
			return true;
		}
		return p_key_node.tag.is_empty() && p_key_node.style == STYLE_PLAIN;
	}

	Variant construct_mapping(int p_idx, int p_depth) {
		const Node &node = (*nodes)[p_idx];
		Dictionary dict;

		// Merge keys (only with the merge_keys option): the merged keys come
		// first, in merge-list order; the mapping's own keys follow. An own key
		// that was also merged keeps the merged position but takes the own value.
		if (options->merge_keys) {
			for (uint32_t i = 0; i + 1 < node.children.size(); i += 2) {
				const Node &key_node = (*nodes)[node.children[i]];
				if (!is_merge_key(key_node)) {
					continue;
				}
				int value_idx = node.children[i + 1];
				Variant source = construct(value_idx, p_depth + 1);
				if (err->failed) {
					return Variant();
				}
				merge_into(dict, source, (*nodes)[value_idx]);
				if (err->failed) {
					return Variant();
				}
			}
		}

		Dictionary own_lines; // Own key -> 1-based line of its first definition.
		for (uint32_t i = 0; i + 1 < node.children.size(); i += 2) {
			int key_idx = node.children[i];
			int value_idx = node.children[i + 1];
			const Node &key_node = (*nodes)[key_idx];
			if (is_merge_key(key_node)) {
				continue;
			}
			Variant key = construct(key_idx, p_depth + 1);
			if (err->failed) {
				return Variant();
			}
			if (own_lines.has(key)) {
				if (!options->allow_duplicate_keys) {
					String key_text = key.get_type() == Variant::STRING ? String(key) : key.stringify();
					error_at_node(vformat("duplicate key %s (first defined on line %d)", quote_for_message(key_text), (int)own_lines[key]), key_node);
					return Variant();
				}
			} else {
				own_lines[key] = key_node.line + 1;
			}
			Variant value = construct(value_idx, p_depth + 1);
			if (err->failed) {
				return Variant();
			}
			dict[key] = value;
		}
		return dict;
	}

	Variant construct_sequence(int p_idx, int p_depth) {
		const Node &node = (*nodes)[p_idx];
		Array arr;
		arr.resize(node.children.size());
		for (uint32_t i = 0; i < node.children.size(); i++) {
			arr[i] = construct(node.children[i], p_depth + 1);
			if (err->failed) {
				return Variant();
			}
		}
		return arr;
	}

public:
	Constructor(const LocalVector<Node> *p_nodes, ErrorState *p_err, const ParseOptions *p_options) {
		nodes = p_nodes;
		err = p_err;
		options = p_options;
	}

	Variant construct(int p_idx, int p_depth) {
		if (p_idx < 0) {
			return Variant();
		}
		const Node &node = (*nodes)[p_idx];
		if (p_depth > options->max_depth) {
			error_at_node(vformat("the data is nested too deeply (max_depth is %d)", options->max_depth), node);
			return Variant();
		}
		if (!count_node(node)) {
			return Variant();
		}
		if (node.kind == NODE_ALIAS) {
			alias_level++;
			Variant v = construct(node.alias_target, p_depth);
			alias_level--;
			return v;
		}

		const String &tag = node.tag;
		if (tag.is_empty() || tag == "!") {
			if (node.kind == NODE_SCALAR) {
				if (tag.is_empty() && node.style == STYLE_PLAIN) {
					return resolve_plain(node);
				}
				return node.value;
			}
			return node.kind == NODE_MAPPING ? construct_mapping(p_idx, p_depth) : construct_sequence(p_idx, p_depth);
		}

		if (tag.begins_with(TAG_PREFIX_CORE)) {
			String name = tag.substr(strlen(TAG_PREFIX_CORE));
			if (node.kind == NODE_SCALAR) {
				bool handled = false;
				Variant v = construct_core_scalar_tag(node, name, handled);
				if (handled) {
					return v;
				}
				if (name == "seq" || name == "map" || name == "set" || name == "omap" || name == "pairs") {
					if (node.empty && (name == "seq" || name == "set" || name == "omap" || name == "pairs")) {
						return name == "set" ? Variant(Dictionary()) : Variant(Array());
					}
					error_at_node(vformat("the tag !!%s needs a %s, not a single value", name, name == "seq" || name == "omap" || name == "pairs" ? "list" : "mapping"), node);
					return Variant();
				}
			} else if (node.kind == NODE_MAPPING) {
				if (name == "map") {
					return construct_mapping(p_idx, p_depth);
				}
				if (name == "set") {
					// A YAML set is a mapping whose values are all null.
					return construct_mapping(p_idx, p_depth);
				}
				if (name == "str" || name == "int" || name == "float" || name == "bool" || name == "null" || name == "binary" || name == "seq" || name == "omap" || name == "pairs") {
					error_at_node(vformat("the tag !!%s can't be used on a mapping", name), node);
					return Variant();
				}
			} else if (node.kind == NODE_SEQUENCE) {
				if (name == "seq") {
					return construct_sequence(p_idx, p_depth);
				}
				if (name == "omap" || name == "pairs") {
					// Kept as the YAML representation: a list of one-entry mappings.
					Array out;
					Dictionary seen;
					for (uint32_t i = 0; i < node.children.size(); i++) {
						int child_idx = node.children[i];
						const Node *child = &(*nodes)[child_idx];
						while (child->kind == NODE_ALIAS && child->alias_target >= 0) {
							child = &(*nodes)[child->alias_target];
						}
						Variant item = construct(child_idx, p_depth + 1);
						if (err->failed) {
							return Variant();
						}
						if (item.get_type() != Variant::DICTIONARY || ((Dictionary)item).size() != 1) {
							error_at_node(vformat("each item of a !!%s list must be a single 'key: value' pair", name), *child);
							return Variant();
						}
						Dictionary pair = item;
						Variant k = pair.keys()[0];
						if (name == "omap" && !options->allow_duplicate_keys && seen.has(k)) {
							error_at_node(vformat("duplicate key %s in !!omap", quote_for_message(k.stringify())), *child);
							return Variant();
						}
						seen[k] = true;
						out.push_back(pair);
					}
					return out;
				}
				if (name == "str" || name == "int" || name == "float" || name == "bool" || name == "null" || name == "binary" || name == "map" || name == "set") {
					error_at_node(vformat("the tag !!%s can't be used on a list", name), node);
					return Variant();
				}
			}
		}

		// Godot tags and unknown tags: build the untagged value first.
		Variant inner = construct_untagged(p_idx, p_depth);
		if (err->failed) {
			return Variant();
		}
		if (is_godot_tag(tag)) {
			return construct_godot(node, tag, inner);
		}
		if (is_known_core_tag(tag)) {
			return inner; // e.g. !!merge or !!value outside their usual place.
		}
		return wrap_unknown(node, tag, inner);
	}
};

Variant Constructor::construct_untagged(int p_idx, int p_depth) {
	const Node &node = (*nodes)[p_idx];
	if (node.kind == NODE_SCALAR) {
		if (node.style == STYLE_PLAIN && options->unknown_tags == UNKNOWN_TAGS_IGNORE && !is_godot_tag(node.tag)) {
			return resolve_plain(node);
		}
		if (node.style == STYLE_PLAIN && options->unknown_tags == UNKNOWN_TAGS_WRAP && !is_godot_tag(node.tag)) {
			return resolve_plain(node);
		}
		return node.value;
	}
	if (node.kind == NODE_MAPPING) {
		return construct_mapping(p_idx, p_depth);
	}
	return construct_sequence(p_idx, p_depth);
}

/* ---------------------------------------------------------------------- */
/* Public API                                                              */
/* ---------------------------------------------------------------------- */

bool ParseOptions::from_dictionary(const Dictionary &p_options, String &r_error) {
	for (const KeyValue<Variant, Variant> &kv : p_options) {
		String key = kv.key;
		const Variant &v = kv.value;
		if (key == "schema") {
			String s = String(v).to_lower();
			if (s == "core") {
				schema = SCHEMA_CORE;
			} else if (s == "json") {
				schema = SCHEMA_JSON;
			} else if (s == "failsafe") {
				schema = SCHEMA_FAILSAFE;
			} else {
				r_error = vformat("invalid option schema = '%s' (expected \"core\", \"json\" or \"failsafe\")", String(v));
				return false;
			}
		} else if (key == "allow_duplicate_keys") {
			allow_duplicate_keys = v;
		} else if (key == "godot_tags") {
			godot_tags = v;
		} else if (key == "merge_keys") {
			merge_keys = v;
		} else if (key == "unknown_tags") {
			String s = String(v).to_lower();
			if (s == "wrap") {
				unknown_tags = UNKNOWN_TAGS_WRAP;
			} else if (s == "ignore") {
				unknown_tags = UNKNOWN_TAGS_IGNORE;
			} else if (s == "error") {
				unknown_tags = UNKNOWN_TAGS_ERROR;
			} else {
				r_error = vformat("invalid option unknown_tags = '%s' (expected \"wrap\", \"ignore\" or \"error\")", String(v));
				return false;
			}
		} else if (key == "max_depth") {
			max_depth = MAX(1, (int)v);
		} else if (key == "max_alias_expansion") {
			max_alias_expansion = MAX((int64_t)0, (int64_t)v);
		} else if (key == "source_path") {
			source_path = v;
		}
		// Unknown keys are ignored so options can be shared with stringify().
	}
	return true;
}

Dictionary ParseOptions::to_dictionary() const {
	Dictionary d;
	d["schema"] = schema == SCHEMA_JSON ? "json" : (schema == SCHEMA_FAILSAFE ? "failsafe" : "core");
	d["allow_duplicate_keys"] = allow_duplicate_keys;
	d["godot_tags"] = godot_tags;
	d["merge_keys"] = merge_keys;
	d["unknown_tags"] = unknown_tags == UNKNOWN_TAGS_IGNORE ? "ignore" : (unknown_tags == UNKNOWN_TAGS_ERROR ? "error" : "wrap");
	d["max_depth"] = max_depth;
	d["max_alias_expansion"] = max_alias_expansion;
	d["source_path"] = source_path;
	return d;
}

String format_error(const String &p_source_path, int p_line, int p_column, const String &p_message) {
	String prefix;
	if (!p_source_path.is_empty()) {
		prefix = p_source_path + ":";
	}
	if (p_line > 0) {
		prefix += itos(p_line) + ":";
		if (p_column > 0) {
			prefix += itos(p_column) + ":";
		}
	}
	if (prefix.is_empty()) {
		return p_message;
	}
	return prefix + " " + p_message;
}

void parse(const String &p_text, const ParseOptions &p_options, ParseOutput &r_output) {
	r_output = ParseOutput();

	ErrorState err;

	// YAML only allows printable characters in the text itself; control
	// characters must be written as escapes in a double-quoted string. (NUL
	// is also the scanner's end-of-input sentinel.)
	{
		const char32_t *s = p_text.ptr();
		int n = p_text.length();
		int line = 0;
		int col = 0;
		for (int i = 0; i < n; i++) {
			const char32_t c = s[i];
			if (!is_printable(c)) {
				String escape = c <= 0xFF ? vformat("\\x%02X", (int)c) : vformat("\\u%04X", (int)c);
				if (c == 0) {
					err.set("found a NUL character, which YAML doesn't allow in its text; write it as \\0 inside a double-quoted string", line, col);
				} else {
					err.set(vformat("found the control character U+%04X, which YAML doesn't allow in its text; write it as %s inside a double-quoted string", (int)c, escape), line, col);
				}
				break;
			}
			if (c == '\n' || (c == '\r' && (i + 1 >= n || s[i + 1] != '\n'))) {
				line++;
				col = 0;
			} else if (c != 0xFEFF && c != '\r') {
				col++;
			}
		}
	}

	if (!err.failed) {
		Scanner scanner(p_text, &err);
		Parser parser(&scanner, &err, &p_options);
		while (!err.failed) {
			int root = -1;
			bool more = parser.parse_document(root);
			if (err.failed || !more) {
				break;
			}
			Constructor constructor(&parser.nodes, &err, &p_options);
			Variant value = constructor.construct(root, 1);
			if (err.failed) {
				break;
			}
			r_output.documents.push_back(value);
		}
	}

	if (err.failed) {
		r_output.ok = false;
		r_output.documents.clear();
		r_output.error_message = err.message;
		r_output.error_line = err.line >= 0 ? err.line + 1 : 0;
		r_output.error_column = err.column >= 0 ? err.column + 1 : 0;
	}
}

} // namespace YAMLImpl
