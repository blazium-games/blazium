/**************************************************************************/
/*  cocos_script.cpp                                                      */
/**************************************************************************/
/*                         This file is part of:                          */
/*                             BLAZIUM ENGINE                             */
/*                          https://blazium.app                           */
/**************************************************************************/
/* Copyright (c) 2024-present Blazium Engine contributors.                */
/* Copyright (c) 2014-present Godot Engine contributors (see AUTHORS.md). */
/* Copyright (c) 2007-2014 Juan Linietsky, Ariel Manzur.                  */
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

#include "cocos_script.h"

#include "core/io/file_access.h"
#include "core/object/class_db.h"
#include "core/os/os.h"
#include "core/templates/local_vector.h"

namespace {

// ---------------------------------------------------------------------------
// Tokens
// ---------------------------------------------------------------------------

struct Tok {
	enum Type {
		IDENT,
		NUM,
		STR,
		TEMPLATE,
		PUNCT,
		END,
	};
	Type type = END;
	String s;
	int line = 0;
	int start = 0; // Offsets in the source, for TODO comments.
	int end = 0;
};

// The tokens of a source, with an END token last. Reading past it (code that
// stops in the middle) gives END again.
class Toks {
	LocalVector<Tok> tokens;

public:
	void push_back(const Tok &p_token) { tokens.push_back(p_token); }
	uint32_t size() const { return tokens.size(); }
	const Tok &operator[](int p_index) const { return tokens[p_index < 0 || uint32_t(p_index) >= tokens.size() ? tokens.size() - 1 : p_index]; }
};

// Deeper nesting only comes from damaged or generated code, and would overflow
// the stack. It stays as a TODO.
const int MAX_EXPRESSION_DEPTH = 200;
const int MAX_STATEMENT_DEPTH = 100;
const int MAX_TEMPLATE_DEPTH = 8;

bool _is_ident_start(char32_t c) {
	return is_ascii_alphabet_char(c) || c == '_' || c == '$' || c > 127;
}

bool _is_ident_char(char32_t c) {
	return _is_ident_start(c) || is_digit(c);
}

Toks _tokenize(const String &src) {
	Toks out;
	static const char *puncts[] = { ">>>=", "===", "!==", "**=", "<<=", ">>=", ">>>", "...", "&&=", "||=", "?"
																										   "?=",
		"=>", "==", "!=", "<=", ">=", "&&", "||", "??", "?.", "++", "--", "+=", "-=", "*=", "/=", "%=", "&=", "|=", "^=", "**", "<<", ">>", nullptr };
	const int len = src.length();
	int i = 0;
	int line = 1;
	while (i < len) {
		const char32_t c = src[i];
		if (c == '\n') {
			line++;
			i++;
			continue;
		}
		if (is_whitespace(c)) {
			i++;
			continue;
		}
		if (c == '/' && i + 1 < len && src[i + 1] == '/') {
			while (i < len && src[i] != '\n') {
				i++;
			}
			continue;
		}
		if (c == '/' && i + 1 < len && src[i + 1] == '*') {
			i += 2;
			while (i + 1 < len && !(src[i] == '*' && src[i + 1] == '/')) {
				if (src[i] == '\n') {
					line++;
				}
				i++;
			}
			i += 2;
			continue;
		}
		Tok t;
		t.line = line;
		t.start = i;
		if (_is_ident_start(c)) {
			int j = i;
			while (j < len && _is_ident_char(src[j])) {
				j++;
			}
			t.type = Tok::IDENT;
			t.s = src.substr(i, j - i);
			i = j;
		} else if (is_digit(c) || (c == '.' && i + 1 < len && is_digit(src[i + 1]))) {
			int j = i;
			if (c == '0' && j + 1 < len && (src[j + 1] == 'x' || src[j + 1] == 'X')) {
				j += 2;
				while (j < len && (is_hex_digit(src[j]) || src[j] == '_')) {
					j++;
				}
			} else {
				while (j < len && (is_digit(src[j]) || src[j] == '.' || src[j] == '_' || src[j] == 'e' || src[j] == 'E' || ((src[j] == '-' || src[j] == '+') && (src[j - 1] == 'e' || src[j - 1] == 'E')))) {
					j++;
				}
			}
			t.type = Tok::NUM;
			t.s = src.substr(i, j - i).replace("_", "");
			i = j;
		} else if (c == '"' || c == '\'' || c == '`') {
			int j = i + 1;
			String val;
			bool has_subst = false;
			while (j < len && src[j] != c) {
				if (src[j] == '\\' && j + 1 < len) {
					val += String::chr(src[j]);
					val += String::chr(src[j + 1]);
					j += 2;
					continue;
				}
				if (c == '`' && src[j] == '$' && j + 1 < len && src[j + 1] == '{') {
					has_subst = true;
				}
				if (src[j] == '\n') {
					line++;
				}
				val += String::chr(src[j]);
				j++;
			}
			t.type = (c == '`' && has_subst) ? Tok::TEMPLATE : Tok::STR;
			t.s = val;
			i = j + 1;
		} else {
			t.type = Tok::PUNCT;
			bool matched = false;
			for (int k = 0; puncts[k]; k++) {
				const String p = puncts[k];
				if (src.substr(i, p.length()) == p) {
					t.s = p;
					i += p.length();
					matched = true;
					break;
				}
			}
			if (!matched) {
				t.s = String::chr(c);
				i++;
			}
		}
		t.end = i;
		out.push_back(t);
	}
	Tok end;
	end.type = Tok::END;
	end.line = line + 1;
	end.start = end.end = len;
	out.push_back(end);
	return out;
}

// ---------------------------------------------------------------------------
// Expressions
// ---------------------------------------------------------------------------

// Why the current statement could not be translated. Only shown (as
// "[why: ...]" on its TODO line) when COCOS_TS_DEBUG is set in the environment.
static thread_local String fail_reason;

struct Expr {
	enum Kind {
		IDENT,
		NUM,
		STR,
		THIS,
		NULLV,
		BOOL,
		ARRAY,
		OBJECT, // Unsupported literal (kept for error reporting).
		CALL,
		MEMBER,
		INDEX,
		UNARY,
		BINARY,
		TERNARY,
		NEW,
		ASSIGN,
		POSTFIX,
		PREFIX,
		OPTCHAIN, // a?.b.c(): kids = [a, the whole chain with "?." read as "."].
		LAMBDA, // Arrow function: params, and a body token range or kids[0].
		TEMPLATE, // `text ${expr}`: s is the raw text between the backticks.
		BAD,
	};
	Kind kind = BAD;
	String s; // Name / literal / operator.
	LocalVector<int> kids;
	int depth = 1; // Of the tree below, with this node.
	LocalVector<String> params; // LAMBDA parameters; OBJECT keys.
	int from = -1, to = -1; // LAMBDA body tokens (a block's inside, or an expression).
	bool block = false; // LAMBDA body is "{ ... }".
};

struct Parser {
	const Toks &t;
	int pos;
	int end_pos; // Exclusive.
	LocalVector<Expr> nodes;
	bool failed = false;
	int nesting = 0;

	Parser(const Toks &p_t, int p_start, int p_end) :
			t(p_t), pos(p_start), end_pos(p_end) {}

	const Tok &peek(int o = 0) const {
		const int i = pos + o;
		return i < end_pos ? t[i] : t[t.size() - 1];
	}
	bool at(const char *p) const {
		const Tok &k = peek();
		return (k.type == Tok::PUNCT || k.type == Tok::IDENT) && k.s == p;
	}
	bool accept(const char *p) {
		if (at(p)) {
			pos++;
			return true;
		}
		return false;
	}
	int add(Expr::Kind k, const String &s = String()) {
		Expr e;
		e.kind = k;
		e.s = s;
		nodes.push_back(e);
		return nodes.size() - 1;
	}
	void add_kid(int p_node, int p_kid) {
		nodes[p_node].kids.push_back(p_kid);
		nodes[p_node].depth = MAX(nodes[p_node].depth, nodes[p_kid].depth + 1);
		if (nodes[p_node].depth > MAX_EXPRESSION_DEPTH) {
			failed = true;
		}
	}
	int fail() {
		if (!failed && fail_reason.is_empty()) {
			fail_reason = "parse at '" + peek().s + "'";
		}
		failed = true;
		return add(Expr::BAD);
	}

	// TypeScript type after "as" / "<...>": skipped.
	void skip_type() {
		int depth = 0;
		while (pos < end_pos) {
			const String &s = peek().s;
			if (s == "<" || s == "(" || s == "[" || s == "{") {
				depth++;
			} else if (s == ">" || s == ")" || s == "]" || s == "}") {
				if (depth == 0) {
					return;
				}
				depth--;
			} else if (depth == 0 && peek().type == Tok::PUNCT && s != "." && s != "|" && s != "&") {
				return;
			}
			pos++;
		}
	}

	// "(a, b: T, c?)" after the "(": the names; false on defaults/destructuring.
	bool lambda_params(LocalVector<String> &r_params) {
		while (!failed && !accept(")")) {
			accept("...");
			if (peek().type != Tok::IDENT) {
				return false;
			}
			r_params.push_back(peek().s);
			pos++;
			accept("?");
			if (accept(":")) {
				skip_type();
			}
			if (!at(")") && !accept(",")) {
				return false;
			}
		}
		return !failed;
	}

	// "(...): T => body": is there a "=>" after the return type at j (":")?
	bool _arrow_after_type(int j) const {
		int depth = 0;
		for (int q = j + 1; q < end_pos; q++) {
			const String &s = t[q].s;
			if (s == "(" || s == "[" || s == "{" || s == "<") {
				depth++;
			} else if (s == ")" || s == "]" || s == "}" || s == ">") {
				if (--depth < 0) {
					return false;
				}
			} else if (depth == 0 && s == "=>") {
				return true;
			} else if (depth == 0 && t[q].type == Tok::PUNCT && s != "." && s != "|" && s != "&") {
				return false;
			}
		}
		return false;
	}

	int arrow_body(const LocalVector<String> &p_params) {
		const int n = add(Expr::LAMBDA);
		nodes[n].params = p_params;
		if (at("{")) {
			int depth = 0;
			int j = pos;
			for (; j < end_pos; j++) {
				if (t[j].type != Tok::PUNCT) {
					continue;
				}
				if (t[j].s == "{" || t[j].s == "(" || t[j].s == "[") {
					depth++;
				} else if (t[j].s == "}" || t[j].s == ")" || t[j].s == "]") {
					depth--;
					if (depth == 0) {
						break;
					}
				}
			}
			if (j >= end_pos || t[j].s != "}") {
				return fail();
			}
			nodes[n].block = true;
			nodes[n].from = pos + 1;
			nodes[n].to = j;
			pos = j + 1;
			return n;
		}
		const int from = pos;
		const int body = assignment();
		nodes[n].from = from;
		nodes[n].to = pos;
		add_kid(n, body);
		return n;
	}

	int args(LocalVector<int> &r_args) {
		// After '('.
		if (accept(")")) {
			return 0;
		}
		while (!failed) {
			r_args.push_back(assignment());
			if (accept(")")) {
				break;
			}
			if (!accept(",")) {
				fail();
				break;
			}
		}
		return r_args.size();
	}

	int primary() {
		const Tok &k = peek();
		if (k.type == Tok::NUM) {
			pos++;
			return add(Expr::NUM, k.s);
		}
		if (k.type == Tok::STR) {
			pos++;
			return add(Expr::STR, k.s);
		}
		if (k.type == Tok::TEMPLATE) {
			pos++;
			return add(Expr::TEMPLATE, k.s);
		}
		if (k.type == Tok::IDENT) {
			if (k.s == "this") {
				pos++;
				return add(Expr::THIS);
			}
			if (k.s == "null" || k.s == "undefined") {
				pos++;
				return add(Expr::NULLV);
			}
			if (k.s == "true" || k.s == "false") {
				pos++;
				return add(Expr::BOOL, k.s);
			}
			if (k.s == "async" && (peek(1).s == "(" || peek(1).s == "function" || (peek(1).type == Tok::IDENT && peek(2).s == "=>"))) {
				pos++; // "async" arrow/function: GDScript functions may simply await.
				return primary();
			}
			if (k.s == "function") {
				// Function expression: "function [name](params) [: T] { ... }".
				pos++;
				if (peek().type == Tok::IDENT) {
					pos++;
				}
				if (!accept("(")) {
					return fail();
				}
				LocalVector<String> ps;
				if (!lambda_params(ps)) {
					return fail();
				}
				if (accept(":")) {
					skip_type();
				}
				if (!at("{")) {
					return fail();
				}
				return arrow_body(ps);
			}
			if (k.s == "class" || k.s == "typeof" || k.s == "yield" || k.s == "delete" || k.s == "void") {
				return fail();
			}
			if (k.s == "new") {
				pos++;
				const Tok &name = peek();
				if (name.type != Tok::IDENT) {
					return fail();
				}
				pos++;
				String full = name.s;
				while (at(".") && peek(1).type == Tok::IDENT) {
					full += "." + peek(1).s;
					pos += 2;
				}
				if (at("<")) {
					int depth = 0;
					while (pos < end_pos) {
						const String &tk = peek().s;
						depth += tk == "<" ? 1 : (tk == ">" ? -1 : (tk == ">>" ? -2 : 0));
						pos++;
						if (depth <= 0) {
							break;
						}
					}
				}
				const int n = add(Expr::NEW, full);
				if (accept("(")) {
					LocalVector<int> a;
					args(a);
					for (int kid : a) {
						add_kid(n, kid);
					}
				}
				return n;
			}
			// math.Vec3 / cc.Quat: the class itself.
			if ((k.s == "math" || k.s == "cc") && peek(1).s == "." && peek(2).type == Tok::IDENT && !peek(2).s.is_empty() && is_ascii_upper_case(peek(2).s[0])) {
				pos += 3;
				return add(Expr::IDENT, t[pos - 1].s);
			}
			// Arrow function "x => ...".
			if (peek(1).s == "=>") {
				LocalVector<String> ps;
				ps.push_back(k.s);
				pos += 2;
				return arrow_body(ps);
			}
			pos++;
			return add(Expr::IDENT, k.s);
		}
		if (accept("(")) {
			// "(a, b) => ..." arrow functions are unsupported.
			int depth = 1;
			int j = pos;
			while (j < end_pos && depth > 0) {
				if (t[j].s == "(") {
					depth++;
				} else if (t[j].s == ")") {
					depth--;
				}
				j++;
			}
			if (j < end_pos && (t[j].s == "=>" || (t[j].s == ":" && _arrow_after_type(j)))) {
				// "(a: T, b) => ...": plain parameters only (no defaults/destructuring).
				LocalVector<String> ps;
				if (!lambda_params(ps)) {
					return fail();
				}
				if (accept(":")) {
					skip_type(); // Return type.
				}
				if (!accept("=>")) {
					return fail();
				}
				return arrow_body(ps);
			}
			const int inner = expression();
			if (!accept(")")) {
				return fail();
			}
			return inner;
		}
		if (accept("[")) {
			const int n = add(Expr::ARRAY);
			LocalVector<int> items;
			if (!accept("]")) {
				while (!failed) {
					if (at("...")) {
						return fail();
					}
					items.push_back(assignment());
					if (accept("]")) {
						break;
					}
					if (!accept(",")) {
						return fail();
					}
					if (accept("]")) {
						break; // Trailing comma.
					}
				}
			}
			for (int kid : items) {
				add_kid(n, kid);
			}
			return n;
		}
		if (accept("{")) {
			// Object literal -> Dictionary: { a: 1, "b": x, c } (no spreads,
			// methods or computed keys).
			const int o = add(Expr::OBJECT);
			while (!failed && !accept("}")) {
				const Tok &key = peek();
				if (key.type != Tok::IDENT && key.type != Tok::STR && key.type != Tok::NUM) {
					return fail();
				}
				pos++;
				int value;
				if (accept(":")) {
					value = assignment();
				} else if (key.type == Tok::IDENT && (at(",") || at("}"))) {
					value = add(Expr::IDENT, key.s); // Shorthand { a }.
				} else {
					return fail();
				}
				nodes[o].params.push_back(key.s);
				add_kid(o, value);
				if (!at("}") && !accept(",")) {
					return fail();
				}
			}
			return o;
		}
		return fail();
	}

	int postfix() {
		int e = primary();
		int opt_base = -1;
		while (!failed) {
			if (at("?.") && opt_base < 0 && peek(1).type == Tok::IDENT) {
				opt_base = e; // a?.b: read as a.b, guarded by "if a" when emitted.
				pos++;
				const int m = add(Expr::MEMBER, peek().s);
				pos++;
				add_kid(m, e);
				e = m;
			} else if (accept(".")) {
				const Tok &name = peek();
				if (name.type != Tok::IDENT) {
					return fail();
				}
				pos++;
				const int m = add(Expr::MEMBER, name.s);
				add_kid(m, e);
				e = m;
			} else if (at("?.")) {
				return fail();
			} else if (at("!") && (peek(1).type == Tok::PUNCT || peek(1).type == Tok::END)) {
				pos++; // Non-null assertion "x!".
			} else if (accept("[")) {
				const int idx = expression();
				if (!accept("]")) {
					return fail();
				}
				const int m = add(Expr::INDEX);
				add_kid(m, e);
				add_kid(m, idx);
				e = m;
			} else if (accept("(")) {
				const int c = add(Expr::CALL);
				add_kid(c, e);
				LocalVector<int> a;
				args(a);
				for (int x : a) {
					add_kid(c, x);
				}
				e = c;
			} else if (at("<") && peek(1).type == Tok::IDENT && (peek(2).s == ">") && peek(3).s == "(") {
				pos += 3; // getComponent<Label>(...) generic call.
			} else if (at("++") || at("--")) {
				const int p = add(Expr::POSTFIX, peek().s);
				pos++;
				add_kid(p, e);
				e = p;
			} else if (at("as")) {
				pos++;
				skip_type();
			} else {
				break;
			}
		}
		if (opt_base >= 0 && !failed) {
			const int o = add(Expr::OPTCHAIN);
			add_kid(o, opt_base);
			add_kid(o, e);
			return o;
		}
		return e;
	}

	int unary() {
		if (nesting >= MAX_EXPRESSION_DEPTH) {
			return fail();
		}
		nesting++;
		const int e = _unary();
		nesting--;
		return e;
	}

	int _unary() {
		if (peek().type == Tok::IDENT && peek().s == "await") {
			pos++;
			const int u = add(Expr::UNARY, "await");
			const int operand = unary();
			add_kid(u, operand);
			return u;
		}
		if (at("!") || at("-") || at("+") || at("~")) {
			const String op = peek().s;
			pos++;
			const int u = add(Expr::UNARY, op);
			const int operand = unary(); // May grow `nodes`: take no reference before this.
			add_kid(u, operand);
			return u;
		}
		if (at("++") || at("--")) {
			const String op = peek().s;
			pos++;
			const int u = add(Expr::PREFIX, op);
			const int operand = unary();
			add_kid(u, operand);
			return u;
		}
		if (at("<") && peek(1).type == Tok::IDENT) {
			// "<Type>expr" cast.
			pos++;
			skip_type();
			if (!accept(">")) {
				return fail();
			}
			return unary();
		}
		return postfix();
	}

	static int prec(const String &op) {
		if (op == "**") {
			return 11;
		}
		if (op == "*" || op == "/" || op == "%") {
			return 10;
		}
		if (op == "+" || op == "-") {
			return 9;
		}
		if (op == "<<" || op == ">>" || op == ">>>") {
			return 8;
		}
		if (op == "<" || op == ">" || op == "<=" || op == ">=" || op == "instanceof" || op == "in") {
			return 7;
		}
		if (op == "==" || op == "!=" || op == "===" || op == "!==") {
			return 6;
		}
		if (op == "&") {
			return 5;
		}
		if (op == "^") {
			return 4;
		}
		if (op == "|") {
			return 3;
		}
		if (op == "&&") {
			return 2;
		}
		if (op == "||" || op == "??") {
			return 1;
		}
		return -1;
	}

	int binary(int min_prec) {
		int lhs = unary();
		while (!failed) {
			const Tok &k = peek();
			if (k.type != Tok::PUNCT && !(k.type == Tok::IDENT && (k.s == "instanceof" || k.s == "in"))) {
				break;
			}
			const int p = prec(k.s);
			if (p < 0 || p < min_prec) {
				break;
			}
			const String op = k.s;
			pos++;
			const int rhs = binary(op == "**" ? p : p + 1);
			const int b = add(Expr::BINARY, op);
			add_kid(b, lhs);
			add_kid(b, rhs);
			lhs = b;
		}
		return lhs;
	}

	int conditional() {
		const int c = binary(0);
		if (accept("?")) {
			const int a = assignment();
			if (!accept(":")) {
				return fail();
			}
			const int b = assignment();
			const int tn = add(Expr::TERNARY);
			add_kid(tn, c);
			add_kid(tn, a);
			add_kid(tn, b);
			return tn;
		}
		return c;
	}

	int assignment() {
		if (nesting >= MAX_EXPRESSION_DEPTH) {
			return fail();
		}
		nesting++;
		const int e = _assignment();
		nesting--;
		return e;
	}

	int _assignment() {
		const int lhs = conditional();
		const Tok &k = peek();
		if (k.type == Tok::PUNCT && (k.s == "=" || k.s == "+=" || k.s == "-=" || k.s == "*=" || k.s == "/=" || k.s == "%=" || k.s == "|=" || k.s == "&=" || k.s == "^=" || k.s == "<<=" || k.s == ">>=" || k.s == "**=")) {
			const String op = k.s;
			pos++;
			const int rhs = assignment();
			const int a = add(Expr::ASSIGN, op);
			add_kid(a, lhs);
			add_kid(a, rhs);
			return a;
		}
		return lhs;
	}

	int expression() {
		const int e = assignment();
		if (at(",")) {
			return fail(); // Comma expressions.
		}
		return e;
	}
};

// ---------------------------------------------------------------------------
// Emitting GDScript
// ---------------------------------------------------------------------------

const char *GD_KEYWORDS[] = { "if", "elif", "else", "for", "while", "match", "break", "continue", "pass", "return", "class", "class_name", "extends", "is", "in", "as", "self", "signal", "func", "static", "const", "enum", "var", "breakpoint", "preload", "await", "yield", "assert", "void", "not", "and", "or", "super", "when", "PI", "TAU", "INF", "NAN", "node", "CC", "trait", "namespace", nullptr };

bool _is_gd_keyword(const String &s) {
	for (int i = 0; GD_KEYWORDS[i]; i++) {
		if (s == GD_KEYWORDS[i]) {
			return true;
		}
	}
	return false;
}

// Names the generated script must not redeclare: members of the node classes
// a component's script can end up attached to.
const HashSet<String> &_reserved_members() {
	static HashSet<String> names;
	if (names.is_empty()) {
		for (const char *cls : { "Node", "CanvasItem", "Node2D", "Control", "Node3D", "Object" }) {
			List<PropertyInfo> props;
			ClassDB::get_property_list(cls, &props, false);
			for (const PropertyInfo &pi : props) {
				names.insert(pi.name);
			}
			List<MethodInfo> methods;
			ClassDB::get_method_list(cls, &methods, false);
			for (const MethodInfo &mi : methods) {
				names.insert(mi.name);
			}
			List<MethodInfo> sigs;
			ClassDB::get_signal_list(cls, &sigs, false);
			for (const MethodInfo &mi : sigs) {
				names.insert(mi.name);
			}
		}
		for (const char *extra : { "update", "lateUpdate", "onLoad", "start", "onEnable", "onDisable", "onDestroy" }) {
			names.erase(extra); // Lifecycle names are fine (Node has none of them).
		}
	}
	return names;
}

struct Ctx {
	HashMap<String, String> members; // TS member/method name -> GDScript name.
	HashMap<String, String> member_types; // TS member name -> TS type text.
	HashSet<String> methods;
	HashSet<String> enums;
	LocalVector<HashMap<String, String>> scopes; // TS local -> GDScript local.
	HashMap<String, String> local_types; // GDScript local -> TS type (best effort).
	HashMap<String, String> imports; // Name imported from another .ts -> GDScript expression.
	HashMap<String, String> module_names; // Module-level function/variable -> GDScript name.
	String class_name; // The component class (for "ClassName.staticMember").
	HashMap<String, String> namespaces; // TS "module X {}" name -> prefix of its flattened functions.
	bool ui_script = false; // The script works with UI (new Node() makes a Control).
	// Translates an arrow function's body (set while translating method bodies).
	void *translator = nullptr;
	int depth = 0; // Indentation of the statement being emitted.
	int nesting = 0; // Of the statements, and lambdas in them.
	int template_depth = 0;
	// Translates the code of a "${...}", which has tokens of its own.
	bool (*template_code)(void *p_translator, const String &p_code, Ctx &r_ctx, String &r_out) = nullptr;
	String (*lambda_body)(void *p_translator, int p_from, int p_to, bool p_block, int p_depth, bool &r_ok) = nullptr;

	String local(const String &p_ts) const {
		for (int64_t i = int64_t(scopes.size()) - 1; i >= 0; i--) {
			if (const String *g = scopes[i].getptr(p_ts)) {
				return *g;
			}
		}
		return String();
	}
	String declare(const String &p_ts) {
		String g = p_ts;
		while (_is_gd_keyword(g) || members.has(g) || _reserved_members().has(g)) {
			g += "_";
		}
		scopes[scopes.size() - 1][p_ts] = g;
		return g;
	}
};

const char *_math_fn(const String &p_name) {
	static const char *map[][2] = {
		{ "abs", "abs" },
		{ "floor", "floor" },
		{ "ceil", "ceil" },
		{ "round", "round" },
		{ "sqrt", "sqrt" },
		{ "pow", "pow" },
		{ "sin", "sin" },
		{ "cos", "cos" },
		{ "tan", "tan" },
		{ "asin", "asin" },
		{ "acos", "acos" },
		{ "atan", "atan" },
		{ "atan2", "atan2" },
		{ "log", "log" },
		{ "exp", "exp" },
		{ "sign", "sign" },
		{ "min", "min" },
		{ "max", "max" },
		{ "trunc", "int" },
	};
	for (const auto &m : map) {
		if (p_name == m[0]) {
			return m[1];
		}
	}
	return nullptr;
}

String _quote(const String &p_ts_string) {
	// TS escapes are close enough to GDScript's; normalize the quote style.
	String s = p_ts_string.replace("\\'", "'").replace("\"", "\\\"");
	s = s.replace("\\\\\"", "\\\""); // Already-escaped double quotes.
	return "\"" + s + "\"";
}

// Cocos node methods that are distinctive enough to rewrite on any receiver.
bool _is_component_method(const String &m) {
	return m == "getComponent" || m == "getComponentInChildren" || m == "getComponents" || m == "getComponentsInChildren" || m == "addComponent";
}

bool _is_node_method(const String &m) {
	static const char *names[] = { "rotate", "setParent", "getParent", "getChildren", "translate", "setPosition", "getPosition", "setScale", "getScale", "setRotationFromEuler", "addChild", "removeFromParent", "destroy", "getChildByName", "setSiblingIndex", "getWorldPosition", "setWorldPosition", "removeAllChildren", "setRotation", "getRotation", "lookAt", "setWorldRotation", "getWorldRotation", "getWorldScale", "setWorldScale", "getChildByPath", "insertChild", "getSiblingIndex", "isChildOf", "setWorldRotationFromEuler", nullptr };
	for (int i = 0; names[i]; i++) {
		if (m == names[i]) {
			return true;
		}
	}
	return _is_component_method(m);
}

String _decorator_type(const String &p_args, bool &r_array);

// A TS type annotation reduced to a class name: "Label | null" -> "Label".
String _simple_type(const String &p_ts) {
	String ts = p_ts.strip_edges();
	if (ts.ends_with("[]") || ts.begins_with("Array<") || ts.contains("{") || ts.contains("(")) {
		return String();
	}
	return ts.get_slicec('|', 0).strip_edges().trim_prefix("cc.").trim_prefix("dragonBones.");
}

// Cocos component property -> GDScript, by component type. "%s" is the
// object; in setters "%v" is the value.
struct ComponentProp {
	const char *type;
	const char *prop;
	const char *get;
	const char *set;
};
const ComponentProp *_component_prop(const String &p_type_in, const String &p_prop) {
	String p_type = p_type_in;
	if (p_type.ends_with("Component") && p_type != "Component") {
		p_type = p_type.trim_suffix("Component");
	}
	if (p_type == "Model") {
		p_type = "MeshRenderer";
	}
	static const ComponentProp props[] = {
		{ "ProgressBar", "progress", "CC.progress_of(%s)", "CC.set_progress(%s, %v)" },
		{ "Slider", "progress", "CC.progress_of(%s)", "CC.set_progress(%s, %v)" },
		{ "Toggle", "isChecked", "CC.is_checked(%s)", "CC.set_checked(%s, %v)" },
		{ "Button", "interactable", "(not %s.disabled)", "%s.disabled = not (%v)" },
		{ "Toggle", "interactable", "(not %s.disabled)", "%s.disabled = not (%v)" },
		{ "Label", "color", "%s.modulate", "%s.modulate = %v" },
		{ "Sprite", "color", "%s.modulate", "%s.modulate = %v" },
		{ "Label", "fontSize", "CC.get_font_size(%s)", "CC.set_font_size(%s, %v)" },
		{ "UITransform", "contentSize", "%s.size", "%s.size = %v" },
		{ "UITransform", "width", "%s.size.x", "%s.size.x = %v" },
		{ "UITransform", "height", "%s.size.y", "%s.size.y = %v" },
		{ "UITransform", "anchorPoint", "CC.get_anchor(%s)", "CC.set_anchor(%s, %v)" },
		{ "UIOpacity", "opacity", "CC.get_opacity(%s)", "CC.set_opacity(%s, %v)" },
		{ "AudioSource", "volume", "%s.volume_linear", "%s.volume_linear = %v" },
		{ "AudioSource", "clip", "%s.stream", "%s.stream = %v" },
		{ "AudioSource", "playing", "%s.playing", "%s.playing = %v" },
		{ "RigidBody", "linearDamping", "%s.linear_damp", "%s.linear_damp = %v" },
		{ "RigidBody", "angularDamping", "%s.angular_damp", "%s.angular_damp = %v" },
		{ "RigidBody", "mass", "%s.mass", "%s.mass = %v" },
		{ "RigidBody2D", "linearVelocity", "CC.get_linear_velocity(%s)", "CC.set_linear_velocity(%s, %v)" },
		{ "RigidBody2D", "angularVelocity", "CC.get_angular_velocity(%s)", "CC.set_angular_velocity(%s, %v)" },
		{ "RigidBody2D", "gravityScale", "%s.gravity_scale", "%s.gravity_scale = %v" },
		{ "Camera", "fov", "%s.fov", "%s.fov = %v" },
		{ "SphereLight", "size", "%s.light_size", "%s.light_size = %v" },
		{ "SphereLight", "luminance", "(%s.light_energy * 1700.0)", "%s.light_energy = (%v) / 1700.0" },
		{ "SpotLight", "luminance", "(%s.light_energy * 1700.0)", "%s.light_energy = (%v) / 1700.0" },
		{ "DirectionalLight", "illuminance", "(%s.light_energy * 65000.0)", "%s.light_energy = (%v) / 65000.0" },
		{ "SphereLight", "range", "%s.omni_range", "%s.omni_range = %v" },
		{ "PointLight", "range", "%s.omni_range", "%s.omni_range = %v" },
		{ "SpotLight", "size", "%s.light_size", "%s.light_size = %v" },
		{ "SpotLight", "range", "%s.spot_range", "%s.spot_range = %v" },
		{ "SpotLight", "spotAngle", "rad_to_deg(%s.spot_angle) * 2.0", "%s.spot_angle = deg_to_rad(%v) / 2.0" },
		{ "ScrollView", "content", "CC.scroll_content(%s)", "" },
		{ "PageView", "content", "CC.scroll_content(%s)", "" },
		{ "AudioSource", "currentTime", "%s.get_playback_position()", "%s.seek(%v)" },
		{ "AudioSource", "duration", "(%s.stream.get_length() if %s.stream else 0.0)", "" },
		{ "Sprite", "enabled", "%s.visible", "%s.visible = %v" },
		{ "Label", "enabled", "%s.visible", "%s.visible = %v" },
		{ "RichText", "enabled", "%s.visible", "%s.visible = %v" },
		{ "MeshRenderer", "enabled", "%s.visible", "%s.visible = %v" },
		{ "SkinnedMeshRenderer", "enabled", "%s.visible", "%s.visible = %v" },
		{ "ParticleSystem", "enabled", "%s.emitting", "%s.emitting = %v" },
		{ "ParticleSystem2D", "enabled", "%s.emitting", "%s.emitting = %v" },
	};
	for (const ComponentProp &cp : props) {
		if (p_type == cp.type && p_prop == cp.prop) {
			return &cp;
		}
	}
	return nullptr;
}

// Cocos KeyCode.X values (the browser key codes).
int _cocos_key_code(const String &p_name) {
	if (p_name.begins_with("KEY_") && p_name.length() == 5 && is_ascii_upper_case(p_name[4])) {
		return p_name[4];
	}
	if (p_name.begins_with("DIGIT_") && p_name.length() == 7 && is_digit(p_name[6])) {
		return p_name[6];
	}
	if (p_name.begins_with("NUM_") && p_name.length() == 5 && is_digit(p_name[4])) {
		return 96 + (p_name[4] - '0');
	}
	static const struct {
		const char *name;
		int code;
	} keys[] = { { "SHIFT_LEFT", 16 }, { "SHIFT_RIGHT", 16 }, { "CTRL_LEFT", 17 }, { "CTRL_RIGHT", 17 }, { "ALT_LEFT", 18 }, { "ALT_RIGHT", 18 }, { "SPACE", 32 }, { "ENTER", 13 }, { "ESCAPE", 27 }, { "BACKSPACE", 8 }, { "TAB", 9 }, { "DELETE", 46 }, { "ARROW_LEFT", 37 }, { "ARROW_UP", 38 }, { "ARROW_RIGHT", 39 }, { "ARROW_DOWN", 40 } };
	for (const auto &k : keys) {
		if (p_name == k.name) {
			return k.code;
		}
	}
	return -1;
}

struct Emitter {
	Parser &p;
	Ctx &c;
	bool ok = true;

	Emitter(Parser &p_p, Ctx &p_c) :
			p(p_p), c(p_c) {}

	String fail() {
		ok = false;
		return String();
	}

	const Expr &n(int id) const { return p.nodes[id]; }

	bool is_this_node(int id) const {
		const Expr &e = n(id);
		return e.kind == Expr::MEMBER && e.s == "node" && n(e.kids[0]).kind == Expr::THIS;
	}

	// An expression that is safe to evaluate twice (a?.b becomes "a.b if a").
	bool is_pure(int id) const {
		const Expr &e = n(id);
		if (e.kind == Expr::IDENT || e.kind == Expr::THIS) {
			return true;
		}
		return e.kind == Expr::MEMBER && is_pure(e.kids[0]);
	}

	// Event type argument: Node.EventType.TOUCH_END -> "TOUCH_END", or a string.
	String event_type(int id) {
		const Expr &e = n(id);
		if (e.kind == Expr::MEMBER && n(e.kids[0]).kind == Expr::MEMBER && n(e.kids[0]).s == "EventType") {
			return "\"" + e.s + "\"";
		}
		if (e.kind == Expr::MEMBER && n(e.kids[0]).kind == Expr::IDENT && (n(e.kids[0]).s == "NodeEventType" || n(e.kids[0]).s == "SystemEventType" || n(e.kids[0]).s == "InputEventType")) {
			return "\"" + e.s + "\"";
		}
		return emit(id);
	}

	String args(const Expr &call, int from = 1) {
		String out;
		for (uint32_t i = from; i < call.kids.size(); i++) {
			if (!out.is_empty()) {
				out += ", ";
			}
			out += emit(call.kids[i]);
		}
		return out;
	}

	static String gd_member_name_of(const String &p_name) {
		return CocosScript::gd_member_name(p_name);
	}

	// A name that is not a local, an import or a module-level declaration.
	bool global(const String &p_name) const {
		return c.local(p_name).is_empty() && !c.imports.has(p_name) && !c.module_names.has(p_name);
	}

	// Best-effort Cocos type of an expression ("Label", "ProgressBar"...).
	String type_of(int id) {
		const Expr &e = n(id);
		if (e.kind == Expr::MEMBER && n(e.kids[0]).kind == Expr::THIS) {
			const String *ts = c.member_types.getptr(e.s);
			if (!ts) {
				return String();
			}
			if (ts->contains("{") || ts->contains("(") || (ts->begins_with("[") && !ts->ends_with("]"))) {
				bool arr = false;
				const String dt = _decorator_type(*ts, arr);
				return arr ? dt + "[]" : dt;
			}
			const String raw = ts->strip_edges().get_slicec('|', 0).strip_edges().trim_prefix("cc.").trim_prefix("dragonBones.");
			if (raw.ends_with("[]")) {
				return raw; // Element type via INDEX.
			}
			return _simple_type(*ts);
		}
		if (e.kind == Expr::INDEX) {
			const String at = type_of(e.kids[0]);
			return at.ends_with("[]") ? at.trim_suffix("[]").trim_prefix("cc.").trim_prefix("dragonBones.") : String();
		}
		if (e.kind == Expr::IDENT) {
			const String l = c.local(e.s);
			const String *ts = l.is_empty() ? nullptr : c.local_types.getptr(l);
			return ts ? *ts : String();
		}
		if (e.kind == Expr::CALL && n(e.kids[0]).kind == Expr::MEMBER && e.kids.size() == 2) {
			const String m = n(e.kids[0]).s;
			if (m == "getComponent" || m == "getComponentInChildren" || m == "addComponent") {
				const Expr &a = n(e.kids[1]);
				if (a.kind == Expr::IDENT || a.kind == Expr::STR || a.kind == Expr::MEMBER) {
					return a.s.trim_prefix("cc.").trim_prefix("dragonBones.");
				}
			}
		}
		if (e.kind == Expr::OPTCHAIN) {
			return type_of(e.kids[1]);
		}
		if (e.kind == Expr::STR || e.kind == Expr::TEMPLATE) {
			return "string";
		}
		if (e.kind == Expr::MEMBER && (e.s == "contentSize" || e.s == "windowSize")) {
			return "Size";
		}
		if (e.kind == Expr::CALL && n(e.kids[0]).kind == Expr::MEMBER) {
			const String m = n(e.kids[0]).s;
			if (m == "getVisibleSize" || m == "getVisibleSizeInPixel" || m == "getContentSize" || m == "getFrameSize" || m == "getDesignResolutionSize" || m == "getCanvasSize") {
				return "Size";
			}
		}
		if (e.kind == Expr::BINARY && e.s == "+" && (type_of(e.kids[0]) == "string" || type_of(e.kids[1]) == "string")) {
			return "string";
		}
		if (e.kind == Expr::MEMBER && (e.s == "string" || e.s == "name")) {
			return "string";
		}
		if (e.kind == Expr::CALL && n(e.kids[0]).kind == Expr::MEMBER) {
			const String m = n(e.kids[0]).s;
			if (m == "toFixed" || m == "toString" || m == "join" || m == "substring" || m == "substr" || m == "toUpperCase" || m == "toLowerCase" || m == "trim" || m == "padStart" || m == "padEnd" || m == "charAt") {
				return "string";
			}
		}
		if (e.kind == Expr::CALL && n(e.kids[0]).kind == Expr::IDENT && n(e.kids[0]).s == "String") {
			return "string";
		}
		return String();
	}

	static String _decorator_type_of(const String &p_args) {
		bool arr = false;
		const String t = _decorator_type(p_args, arr);
		return arr ? String() : t;
	}

	// A chain built on tween(target) (or a Tween-typed value).
	bool is_tween_chain(int id) {
		const Expr &e = n(id);
		if (e.kind == Expr::CALL) {
			const Expr &callee = n(e.kids[0]);
			if (callee.kind == Expr::IDENT && callee.s == "tween" && global("tween")) {
				return true;
			}
			if (callee.kind == Expr::MEMBER) {
				return is_tween_chain(callee.kids[0]);
			}
		}
		return type_of(id).begins_with("Tween");
	}

	// Value of a Cocos static "out" function (Vec3.add(out, a, b), Quat.fromEuler(out, x, y, z)...),
	// arguments after "out"; empty if unknown.
	String out_value(const String &p_cls, const String &m, const Expr &call) {
		const int argc = call.kids.size() - 1;
		auto a = [&](int k) { return emit(call.kids[k]); };
		const bool vec = p_cls == "Vec3" || p_cls == "Vec2" || p_cls == "Vec4";
		const String V = p_cls == "Vec2" ? "Vector2" : (p_cls == "Vec4" ? "Vector4" : "Vector3");
		if (vec) {
			if ((m == "add" || m == "subtract" || m == "multiply" || m == "divide") && argc == 3) {
				const char *op = m == "add" ? "+" : (m == "subtract" ? "-" : (m == "multiply" ? "*" : "/"));
				return "(" + a(2) + " " + op + " " + a(3) + ")";
			}
			if ((m == "multiplyScalar" || m == "scale") && argc == 3) {
				return "(" + a(2) + " * " + a(3) + ")";
			}
			if (m == "scaleAndAdd" && argc == 4) {
				return "(" + a(2) + " + " + a(3) + " * " + a(4) + ")";
			}
			if (m == "lerp" && argc == 4) {
				return a(2) + ".lerp(" + a(3) + ", " + a(4) + ")";
			}
			if (m == "normalize" && argc == 2) {
				return a(2) + ".normalized()";
			}
			if (m == "negate" && argc == 2) {
				return "-" + a(2);
			}
			if ((m == "copy" || m == "clone") && argc == 2) {
				return a(2);
			}
			if (m == "cross" && argc == 3 && V != "Vector4") {
				return a(2) + ".cross(" + a(3) + ")";
			}
			if ((m == "min" || m == "max") && argc == 3) {
				return a(2) + "." + m + "(" + a(3) + ")";
			}
			if ((m == "floor" || m == "ceil" || m == "round" || m == "abs") && argc == 2) {
				return a(2) + "." + m + "()";
			}
			if (m == "invert" && argc == 2) {
				return "(" + V + ".ONE / " + a(2) + ")";
			}
			if (m == "zero" && argc == 1) {
				return V + ".ZERO";
			}
			if (m == "set" && argc >= 3) {
				return V + "(" + args(call, 2) + ")";
			}
			if (m == "transformMat4" && argc == 3 && V == "Vector3") {
				return "(" + a(3) + " * " + a(2) + ")";
			}
			if (m == "transformMat4Normal" && argc == 3 && V == "Vector3") {
				return "(" + a(3) + ".basis * " + a(2) + ")";
			}
			if (m == "fromArray" && (argc == 2 || argc == 3) && V == "Vector4") {
				const String o = argc == 3 ? "int(" + a(3) + ")" : String("0");
				return "Vector4(" + a(2) + "[" + o + "], " + a(2) + "[" + o + " + 1], " + a(2) + "[" + o + " + 2], " + a(2) + "[" + o + " + 3])";
			}
			if (m == "fromArray" && (argc == 2 || argc == 3)) {
				const String o = argc == 3 ? "int(" + a(3) + ")" : String("0");
				return V == "Vector3" ? "Vector3(" + a(2) + "[" + o + "], " + a(2) + "[" + o + " + 1], " + a(2) + "[" + o + " + 2])" : "Vector2(" + a(2) + "[" + o + "], " + a(2) + "[" + o + " + 1])";
			}
			if (m == "transformQuat" && argc == 3 && V == "Vector3") {
				return "(" + a(3) + " * " + a(2) + ")";
			}
			if ((m == "rotateX" || m == "rotateY" || m == "rotateZ") && argc == 4 && V == "Vector3") {
				const char *axis = m == "rotateX" ? "Vector3.RIGHT" : (m == "rotateY" ? "Vector3.UP" : "Vector3.BACK");
				return "(" + a(3) + " + (" + a(2) + " - " + a(3) + ").rotated(" + axis + ", " + a(4) + "))";
			}
			return String();
		}
		if (p_cls == "Mat4") {
			if ((m == "invert" || m == "inverse") && argc == 2) {
				return a(2) + ".affine_inverse()";
			}
			if (m == "multiply" && argc == 3) {
				return "(" + a(2) + " * " + a(3) + ")";
			}
			if ((m == "copy" || m == "clone") && argc == 2) {
				return a(2);
			}
			if (m == "identity" && argc == 1) {
				return "Transform3D.IDENTITY";
			}
			if (m == "fromRT" && argc == 3) {
				return "Transform3D(Basis(" + a(2) + "), " + a(3) + ")";
			}
			if (m == "fromRTS" && argc == 4) {
				return "Transform3D(Basis(" + a(2) + ").scaled(" + a(4) + "), " + a(3) + ")";
			}
			if (m == "fromQuat" && argc == 2) {
				return "Transform3D(Basis(" + a(2) + "), Vector3.ZERO)";
			}
			if (m == "fromTranslation" && argc == 2) {
				return "Transform3D(Basis(), " + a(2) + ")";
			}
			if (m == "fromScaling" && argc == 2) {
				return "Transform3D(Basis.from_scale(" + a(2) + "), Vector3.ZERO)";
			}
			if (m == "getTranslation" && argc == 2) {
				return a(2) + ".origin";
			}
			if (m == "getRotation" && argc == 2) {
				return a(2) + ".basis.get_rotation_quaternion()";
			}
			if (m == "getScaling" && argc == 2) {
				return a(2) + ".basis.get_scale()";
			}
			if (m == "translate" && argc == 3) {
				return a(2) + ".translated_local(" + a(3) + ")";
			}
			if (m == "scale" && argc == 3) {
				return a(2) + ".scaled_local(" + a(3) + ")";
			}
			return String();
		}
		if (p_cls == "Quat") {
			if (m == "fromEuler" && argc == 4) {
				return "CC.quat_from_euler(" + args(call, 2) + ")";
			}
			if (m == "toEuler" && argc == 2) {
				return "CC.quat_to_euler(" + a(2) + ")";
			}
			if (m == "multiply" && argc == 3) {
				return "(" + a(2) + " * " + a(3) + ")";
			}
			if ((m == "slerp" || m == "lerp") && argc == 4) {
				return a(2) + ".slerp(" + a(3) + ", " + a(4) + ")";
			}
			if ((m == "invert" || m == "conjugate") && argc == 2) {
				return a(2) + ".inverse()";
			}
			if (m == "normalize" && argc == 2) {
				return a(2) + ".normalized()";
			}
			if ((m == "copy" || m == "clone") && argc == 2) {
				return a(2);
			}
			if (m == "identity" && argc == 1) {
				return "Quaternion.IDENTITY";
			}
			if (m == "fromAxisAngle" && argc == 3) {
				return "Quaternion(" + a(2) + ".normalized(), " + a(3) + ")";
			}
			if ((m == "rotateX" || m == "rotateY" || m == "rotateZ") && argc == 3) {
				const char *axis = m == "rotateX" ? "Vector3.RIGHT" : (m == "rotateY" ? "Vector3.UP" : "Vector3.BACK");
				return "(" + a(2) + " * Quaternion(" + axis + ", " + a(3) + "))";
			}
			if (m == "rotateAround" && argc == 4) {
				return "(Quaternion((" + a(3) + ").normalized(), " + a(4) + ") * " + a(2) + ")";
			}
			if (m == "rotationTo" && argc == 3) {
				return "CC.quat_rotation_to(" + a(2) + ", " + a(3) + ")";
			}
			if (m == "fromAngleZ" && argc == 2) {
				return "Quaternion(Vector3.BACK, deg_to_rad(" + a(2) + "))";
			}
			if (m == "fromViewUp" && (argc == 2 || argc == 3)) {
				return "CC.quat_look(" + args(call, 2) + ")";
			}
			if (m == "set" && argc == 5) {
				return "Quaternion(" + args(call, 2) + ")";
			}
			return String();
		}
		return String();
	}

	// A freshly created value used as an "out" argument: new Vec3(), v3(), new Quat().
	bool is_fresh(int id) const {
		const Expr &e = n(id);
		if (e.kind == Expr::NEW) {
			return true;
		}
		return e.kind == Expr::CALL && n(e.kids[0]).kind == Expr::IDENT && (n(e.kids[0]).s == "v3" || n(e.kids[0]).s == "v2" || n(e.kids[0]).s == "quat");
	}

	// `text ${expr} text` -> ("text" + str(expr) + " text").
	String template_string(const String &p_raw) {
		String out;
		int i = 0;
		const int len = p_raw.length();
		String lit;
		auto flush = [&]() {
			if (!lit.is_empty()) {
				out += (out.is_empty() ? "" : " + ") + _quote(lit.replace("\\`", "`"));
				lit = String();
			}
		};
		while (i < len) {
			if (p_raw[i] == '\\' && i + 1 < len) {
				lit += String::chr(p_raw[i]);
				lit += String::chr(p_raw[i + 1]);
				i += 2;
				continue;
			}
			if (p_raw[i] == '$' && i + 1 < len && p_raw[i + 1] == '{') {
				int depth = 1;
				int j = i + 2;
				while (j < len && depth > 0) {
					if (p_raw[j] == '{') {
						depth++;
					} else if (p_raw[j] == '}') {
						depth--;
					}
					j++;
				}
				if (depth != 0) {
					return fail();
				}
				String code;
				if (c.template_depth >= MAX_TEMPLATE_DEPTH || !c.template_code) {
					return fail();
				}
				c.template_depth++;
				const bool translated = c.template_code(c.translator, p_raw.substr(i + 2, j - i - 3), c, code);
				c.template_depth--;
				if (!translated) {
					return fail();
				}
				flush();
				out += (out.is_empty() ? "" : " + ") + String("str(") + code + ")";
				i = j;
				continue;
			}
			lit += String::chr(p_raw[i]);
			i++;
		}
		flush();
		return out.is_empty() ? String("\"\"") : "(" + out + ")";
	}

	// Type argument of getComponent(Label) / getComponent('Label').
	String type_name(int id) {
		const Expr &e = n(id);
		if (e.kind == Expr::IDENT || e.kind == Expr::STR) {
			return e.s;
		}
		if (e.kind == Expr::MEMBER) {
			return e.s; // cc.Label
		}
		return fail();
	}

	// Cocos Node methods (and component lookups) called on obj.
	String emit_node_method(const String &m, const String &obj, const Expr &call) {
		const int argc = call.kids.size() - 1;
		if (m == "setPosition") {
			return "CC.set_position(" + obj + (argc ? ", " + args(call) : String()) + ")";
		}
		if (m == "getPosition" && argc == 0) {
			return "CC.get_position(" + obj + ")";
		}
		if (m == "setScale") {
			return "CC.set_scale(" + obj + (argc ? ", " + args(call) : String()) + ")";
		}
		if (m == "getScale" && argc == 0) {
			return "CC.get_scale(" + obj + ")";
		}
		if (m == "setRotationFromEuler") {
			return "CC.set_euler(" + obj + (argc ? ", " + args(call) : String()) + ")";
		}
		if (m == "getWorldPosition" && argc == 0) {
			return "CC.get_world_position(" + obj + ")";
		}
		if (m == "setWorldPosition") {
			return "CC.set_world_position(" + obj + ", " + args(call) + ")";
		}
		if (m == "getComponent" && argc == 1) {
			return "CC.get_component(" + obj + ", \"" + type_name(call.kids[1]) + "\")";
		}
		if (m == "getComponentInChildren" && argc == 1) {
			return "CC.get_component_in_children(" + obj + ", \"" + type_name(call.kids[1]) + "\")";
		}
		if (m == "addChild" && argc == 1) {
			return obj + ".add_child(" + args(call) + ")";
		}
		if (m == "removeFromParent") {
			return "CC.remove_from_parent(" + obj + ")";
		}
		if (m == "destroy") {
			return "CC.destroy(" + obj + ")"; // Nodes are freed; assets are freed when unreferenced.
		}
		if (m == "getChildByName" && argc == 1) {
			return obj + ".get_node_or_null(NodePath(" + args(call) + "))";
		}
		if (m == "setSiblingIndex" && argc == 1) {
			return "CC.set_sibling_index(" + obj + ", " + args(call) + ")";
		}
		if (m == "removeAllChildren") {
			return "CC.remove_all_children(" + obj + ")";
		}
		if ((m == "setRotation" || m == "setWorldRotation") && argc >= 1) {
			return String(m == "setRotation" ? "CC.set_rotation(" : "CC.set_world_rotation(") + obj + ", " + args(call) + ")";
		}
		if ((m == "getRotation" || m == "getWorldRotation" || m == "getWorldScale") && argc == 0) {
			return String(m == "getRotation" ? "CC.get_rotation(" : (m == "getWorldRotation" ? "CC.get_world_rotation(" : "CC.get_world_scale(")) + obj + ")";
		}
		if (m == "rotate" && argc >= 1) {
			return "CC.rotate(" + obj + ", " + args(call) + ")";
		}
		if (m == "translate" && argc >= 1) {
			return "CC.translate(" + obj + ", " + args(call) + ")";
		}
		if (m == "getParent" && argc == 0) {
			return "CC.get_parent(" + obj + ")";
		}
		if (m == "getChildren" && argc == 0) {
			return "CC.get_children(" + obj + ")";
		}
		if (m == "setParent" && argc >= 1) {
			return "CC.set_parent(" + obj + ", " + emit(call.kids[1]) + ")";
		}
		if (m == "setWorldScale" && argc >= 1) {
			return "CC.set_world_scale(" + obj + ", " + args(call) + ")";
		}
		if (m == "setWorldRotationFromEuler" && argc == 3) {
			return "CC.set_world_rotation(" + obj + ", CC.quat_from_euler(" + args(call) + "))";
		}
		if (m == "lookAt" && argc >= 1) {
			return "CC.look_at(" + obj + ", " + args(call) + ")";
		}
		if (m == "getChildByPath" && argc == 1) {
			return obj + ".get_node_or_null(NodePath(" + args(call) + "))";
		}
		if (m == "insertChild" && argc == 2) {
			return "CC.insert_child(" + obj + ", " + args(call) + ")";
		}
		if (m == "getSiblingIndex" && argc == 0) {
			return obj + ".get_index()";
		}
		if (m == "isChildOf" && argc == 1) {
			return "(" + emit(call.kids[1]) + ").is_ancestor_of(" + obj + ")";
		}
		if ((m == "getComponents" || m == "getComponentsInChildren") && argc == 1) {
			return String(m == "getComponents" ? "CC.get_components(" : "CC.get_components_in_children(") + obj + ", \"" + type_name(call.kids[1]) + "\")";
		}
		if (m == "addComponent" && argc == 1) {
			const Expr &ty = n(call.kids[1]);
			if (ty.kind == Expr::IDENT && c.imports.has(ty.s)) {
				return "CC.add_component(" + obj + ", " + c.imports[ty.s] + ")";
			}
			return "CC.add_component(" + obj + ", \"" + type_name(call.kids[1]) + "\")";
		}
		return fail();
	}

	// Arrow functions whose result is used, as opposed to the callbacks of events.
	HashSet<int> value_lambdas;

	static bool _uses_callback_result(const String &p_method) {
		for (const char *name : { "map", "flatMap", "filter", "find", "findIndex", "findLast", "some", "every", "sort", "reduce", "reduceRight" }) {
			if (p_method == name) {
				return true;
			}
		}
		return false;
	}

	String emit_call(int id) {
		const Expr &call = n(id);
		const Expr &callee = n(call.kids[0]);
		const int argc = call.kids.size() - 1;
		if (callee.kind == Expr::MEMBER && argc > 0 && _uses_callback_result(callee.s) && n(call.kids[1]).kind == Expr::LAMBDA) {
			value_lambdas.insert(call.kids[1]);
		}

		if (callee.kind == Expr::MEMBER) {
			const String m = callee.s;
			const int recv = callee.kids[0];
			const Expr &r = n(recv);

			if (r.kind != Expr::THIS && (type_of(recv) == "Graphics" || type_of(recv) == "GraphicsComponent")) {
				// Graphics calls: the drawing child of the node (made on first use).
				return "CC.graphics(" + (is_this_node(recv) ? String("node") : emit(recv)) + ")." + m + "(" + args(call) + ")";
			}
			if (r.kind != Expr::THIS && type_of(recv).begins_with("Map")) {
				// JS Map -> Dictionary.
				const String o = emit(recv);
				if (m == "set" && argc == 2) {
					return "CC.map_set(" + o + ", " + args(call) + ")";
				}
				if (m == "get" && argc == 1) {
					return o + ".get(" + args(call) + ")";
				}
				if (m == "has" && argc == 1) {
					return o + ".has(" + args(call) + ")";
				}
				if (m == "delete" && argc == 1) {
					return o + ".erase(" + args(call) + ")";
				}
				if (m == "clear" && argc == 0) {
					return o + ".clear()";
				}
				if ((m == "keys" || m == "values") && argc == 0) {
					return o + "." + m + "()";
				}
				if (m == "forEach" && argc == 1) {
					return "CC.map_for_each(" + o + ", " + args(call) + ")";
				}
			}
			if (m == "search" && argc == 1 && n(call.kids[1]).kind == Expr::STR) {
				return emit(recv) + ".find(" + args(call) + ")";
			}
			if (m == "fromHEX" && (argc == 1 || argc == 2)) {
				return "Color.html(" + emit(call.kids[argc]) + ")";
			}
			if (m == "toHEX" && argc <= 1) {
				return emit(recv) + ".to_html(false)";
			}
			if (m == "update" && argc == 0 && r.kind == Expr::MEMBER && (r.s == "_camera" || (r.s == "camera" && (type_of(r.kids[0]) == "Camera" || type_of(r.kids[0]) == "CameraComponent")))) {
				return "CC.noop()"; // Blazium updates camera matrices itself.
			}
			if ((m == "markAsDirty" || m == "markForUpdateRenderData") && argc <= 1) {
				return "CC.noop()"; // Render-data bookkeeping Blazium does itself.
			}
			if (r.kind == Expr::IDENT && (r.s == "console")) {
				if (m == "log" || m == "info" || m == "debug") {
					return argc > 1 ? "prints(" + args(call) + ")" : "print(" + args(call) + ")";
				}
				if (m == "warn") {
					return "push_warning(" + args(call) + ")";
				}
				if (m == "error") {
					return "push_error(" + args(call) + ")";
				}
				return fail();
			}
			if (r.kind == Expr::IDENT && r.s == "Math" && c.local("Math").is_empty()) {
				if (m == "random") {
					return "randf()";
				}
				if (const char *fn = _math_fn(m)) {
					if ((m == "min" || m == "max") && argc > 2) {
						// GDScript min/max take any number of arguments.
					}
					return String(fn) + "(" + args(call) + ")";
				}
				return fail();
			}
			if (r.kind == Expr::IDENT && (r.s == "Vec3" || r.s == "Vec2" || r.s == "Vec4" || r.s == "Mat4" || r.s == "Quat") && global(r.s) && argc >= 1 && is_fresh(call.kids[1])) {
				// Vec3.add(new Vec3(), a, b): the value itself.
				const String v = out_value(r.s, m, call);
				return v.is_empty() ? fail() : v;
			}
			if (r.kind == Expr::IDENT && (r.s == "Vec3" || r.s == "Vec2" || r.s == "Vec4") && global(r.s)) {
				if (m == "angle" && argc == 2) {
					return "(" + emit(call.kids[1]) + ").angle_to(" + emit(call.kids[2]) + ")";
				}
				if (m == "len" && argc == 1) {
					return "(" + emit(call.kids[1]) + ").length()";
				}
				if (m == "lengthSqr" && argc == 1) {
					return "(" + emit(call.kids[1]) + ").length_squared()";
				}
				if (m == "squaredDistance" && argc == 2) {
					return "(" + emit(call.kids[1]) + ").distance_squared_to(" + emit(call.kids[2]) + ")";
				}
				if (m == "toArray" && (argc == 2 || argc == 3)) {
					return "CC.vec_to_array(" + args(call) + ")";
				}
				if (m == "strictEquals" && argc == 2) {
					return "(" + emit(call.kids[1]) + " == " + emit(call.kids[2]) + ")";
				}
				if (m == "distance" && argc == 2) {
					return "(" + emit(call.kids[1]) + ").distance_to(" + emit(call.kids[2]) + ")";
				}
				if (m == "dot" && argc == 2) {
					return "(" + emit(call.kids[1]) + ").dot(" + emit(call.kids[2]) + ")";
				}
				if (m == "equals" && argc == 2) {
					return "(" + emit(call.kids[1]) + " == " + emit(call.kids[2]) + ")";
				}
				return fail(); // Out-parameter forms are statements, handled there.
			}
			if (r.kind == Expr::IDENT && global(r.s)) {
				const String ns = r.s;
				const String a = args(call);
				if (ns == "math") {
					if (m == "clamp" || m == "lerp" || m == "pingPong" || m == "inverseLerp") {
						return String(m == "pingPong" ? "pingpong" : (m == "inverseLerp" ? "inverse_lerp" : m.utf8().get_data())) + "(" + a + ")";
					}
					if (m == "clamp01" && argc == 1) {
						return "clampf(" + a + ", 0.0, 1.0)";
					}
					if (m == "toRadian" && argc == 1) {
						return "deg_to_rad(" + a + ")";
					}
					if (m == "toDegree" && argc == 1) {
						return "rad_to_deg(" + a + ")";
					}
					if (m == "random" && argc == 0) {
						return "randf()";
					}
					if (m == "randomRange" && argc == 2) {
						return "randf_range(" + a + ")";
					}
					if (m == "randomRangeInt" && argc == 2) {
						return "randi_range(" + emit(call.kids[1]) + ", (" + emit(call.kids[2]) + ") - 1)";
					}
					if ((m == "approx" || m == "equals") && argc >= 2) {
						return "is_equal_approx(" + emit(call.kids[1]) + ", " + emit(call.kids[2]) + ")";
					}
					if (m == "repeat" && argc == 2) {
						return "fposmod(" + a + ")";
					}
					if (m == "nextPow2" && argc == 1) {
						return "nearest_po2(" + a + ")";
					}
					return fail();
				}
				if (ns == "director") {
					if (m == "loadScene" && argc >= 1) {
						return "CC.load_scene(self, " + a + ")";
					}
					if (m == "preloadScene" && argc >= 1) {
						return "CC.preload_scene(self, " + a + ")";
					}
					if (m == "getScene" && argc == 0) {
						return "CC.get_scene(self)";
					}
					if (m == "getTotalFrames" && argc == 0) {
						return "Engine.get_process_frames()";
					}
					if (m == "getDeltaTime" && argc == 0) {
						return "get_process_delta_time()";
					}
					if (m == "getTotalTime" && argc == 0) {
						return "Time.get_ticks_msec()";
					}
					if ((m == "pause" || m == "resume") && argc == 0) {
						return String("CC.set_paused(self, ") + (m == "pause" ? "true" : "false") + ")";
					}
					if (m == "isPaused" && argc == 0) {
						return "get_tree().paused";
					}
					if (m == "addPersistRootNode" && argc == 1) {
						return "CC.persist(" + a + ")";
					}
					if ((m == "on" || m == "once" || m == "off") && argc >= 2) {
						const String fn = emit(call.kids[2]);
						if (m == "off") {
							return "CC.director_off(self, " + emit(call.kids[1]) + ", " + fn + ")";
						}
						return "CC.director_on(self, " + emit(call.kids[1]) + ", " + fn + (m == "once" ? ", true)" : ")");
					}
					return fail();
				}
				if (ns == "game") {
					if ((m == "pause" || m == "resume") && argc == 0) {
						return String("CC.set_paused(self, ") + (m == "pause" ? "true" : "false") + ")";
					}
					if (m == "isPaused" && argc == 0) {
						return "get_tree().paused";
					}
					if (m == "restart" && argc == 0) {
						return "get_tree().reload_current_scene()";
					}
					if (m == "end" && argc == 0) {
						return "get_tree().quit()";
					}
					if ((m == "addPersistRootNode" || m == "isPersistRootNode") && argc == 1) {
						return String(m == "addPersistRootNode" ? "CC.persist(" : "CC.is_persist(") + a + ")";
					}
					return fail();
				}
				if (ns == "sys" && m == "now" && argc == 0) {
					return "Time.get_ticks_msec()";
				}
				if (ns == "sys" && m == "hasFeature" && argc == 1) {
					return "true"; // Blazium supports every feature Cocos checks for (WebP, image bitmaps, workers...).
				}
				if (ns == "view" && m == "getCanvasSize" && argc == 0) {
					return "Vector2(DisplayServer.window_get_size())";
				}
				if (ns == "primitives" && argc <= 3) {
					static const char *kinds[] = { "box", "sphere", "plane", "quad", "cylinder", "cone", "capsule", "torus", nullptr };
					for (int k = 0; kinds[k]; k++) {
						if (m == kinds[k]) {
							return "CC.primitive(\"" + m + "\"" + (argc ? ", " + a : String()) + ")";
						}
					}
				}
				if (ns == "utils" && (m == "createMesh" || m == "createDynamicMesh") && argc >= 1) {
					return emit(call.kids[1]); // Primitives are already meshes.
				}
				if (ns == "assetManager") {
					if (m == "getBundle" && argc == 1) {
						return "CC.get_bundle(" + a + ")";
					}
					if (m == "loadBundle" && argc >= 1) {
						return "CC.load_bundle(" + a + ")";
					}
					if ((m == "releaseAsset" || m == "removeBundle" || m == "releaseUnusedAssets" || m == "releaseAll") && argc <= 1) {
						return "CC.noop()"; // Blazium frees resources when unreferenced.
					}
				}
				if (ns == "loader") {
					if ((m == "loadRes" || m == "getRes") && argc >= 1) {
						return "CC.bundle_load(CC.get_bundle(\"resources\"), " + a + ")";
					}
					if (m == "loadResDir" && argc >= 1) {
						return "CC.get_bundle(\"resources\").loadDir(" + a + ")";
					}
					if ((m == "releaseAsset" || m == "release" || m == "releaseRes") && argc <= 2) {
						return "CC.noop()";
					}
				}
				if (ns == "builtinResMgr" && m == "get" && argc == 1) {
					return "CC.builtin_res(" + a + ")";
				}
				if (ns == "view") {
					if ((m == "getVisibleSize" || m == "getVisibleSizeInPixel") && argc == 0) {
						return "CC.visible_size(self)";
					}
					if (m == "getDesignResolutionSize" && argc == 0) {
						return "CC.design_size()";
					}
					if (m == "getFrameSize" && argc == 0) {
						return "Vector2(DisplayServer.window_get_size())";
					}
					if (m == "getVisibleOrigin" && argc == 0) {
						return "Vector2.ZERO";
					}
					return fail();
				}
				if (ns == "JSON") {
					if (m == "parse" && argc == 1) {
						return "JSON.parse_string(" + a + ")";
					}
					if (m == "stringify" && argc >= 1) {
						return "JSON.stringify(" + emit(call.kids[1]) + ")";
					}
					return fail();
				}
				if (ns == "Object") {
					if (m == "keys" && argc == 1) {
						return "CC.keys(" + a + ")";
					}
					if (m == "values" && argc == 1) {
						return "CC.values(" + a + ")";
					}
					if (m == "assign" && argc >= 2) {
						return "CC.assign(" + a + ")";
					}
					return fail();
				}
				if (ns == "Array") {
					if (m == "isArray" && argc == 1) {
						return "(" + a + " is Array)";
					}
					if (m == "from" && argc == 1) {
						return "CC.array_from(" + a + ")";
					}
					return fail();
				}
				if (ns == "Date" && m == "now" && argc == 0) {
					return "int(Time.get_unix_time_from_system() * 1000.0)";
				}
				if (ns == "performance" && m == "now" && argc == 0) {
					return "(Time.get_ticks_usec() / 1000.0)";
				}
				if (ns == "Number") {
					if (m == "isNaN" && argc == 1) {
						return "is_nan(float(" + a + "))";
					}
					if (m == "isFinite" && argc == 1) {
						return "is_finite(float(" + a + "))";
					}
					if (m == "parseFloat" && argc == 1) {
						return "float(" + a + ")";
					}
					if (m == "parseInt" && argc >= 1) {
						return "int(" + emit(call.kids[1]) + ")";
					}
					if (m == "isInteger" && argc == 1) {
						return "CC.is_integer(" + a + ")";
					}
					return fail();
				}
				if (ns == "resources" && (m == "load") && argc >= 1) {
					// resources.load(path, [Type], [callback(err, asset)]).
					String cb = "Callable()";
					if (argc >= 2 && (n(call.kids[argc]).kind == Expr::LAMBDA || n(call.kids[argc]).kind == Expr::MEMBER)) {
						const Expr &last = n(call.kids[argc]);
						if (last.kind == Expr::LAMBDA || (last.kind == Expr::MEMBER && n(last.kids[0]).kind == Expr::THIS && c.methods.has(last.s))) {
							cb = emit(call.kids[argc]);
						}
					}
					return "CC.resources_load(" + emit(call.kids[1]) + ", " + cb + ")";
				}
				if (ns == "Tween" && m == "stopAllByTarget" && argc == 1) {
					return "CC.tween_stop_all(" + a + ")";
				}
			}
			if (r.kind == Expr::IDENT && c.local(r.s).is_empty() && c.namespaces.has(r.s)) {
				return c.namespaces[r.s] + gd_member_name_of(m) + "(" + args(call) + ")";
			}
			if (r.kind == Expr::IDENT && r.s == c.class_name && !c.class_name.is_empty() && global(r.s)) {
				if (c.methods.has(m)) {
					return c.members[m] + "(" + args(call) + ")";
				}
				return fail();
			}
			if (r.kind == Expr::THIS && _is_component_method(m) && m != "getComponent" && m != "getComponentInChildren") {
				return emit_node_method(m, String("node"), call);
			}
			if (r.kind == Expr::THIS) {
				if (m == "getComponent" && argc == 1) {
					return "CC.get_component(node, \"" + type_name(call.kids[1]) + "\")";
				}
				if (m == "getComponentInChildren" && argc == 1) {
					return "CC.get_component_in_children(node, \"" + type_name(call.kids[1]) + "\")";
				}
				if (m == "schedule" && argc >= 1) {
					return "CC.schedule(self, " + args(call) + ")";
				}
				if (m == "scheduleOnce" && argc >= 1) {
					return "CC.schedule_once(self, " + args(call) + ")";
				}
				if (m == "unscheduleAllCallbacks") {
					return "CC.unschedule_all(self)";
				}
				if (m == "unschedule" && argc == 1) {
					return "CC.unschedule(self, " + args(call) + ")";
				}
				if (c.methods.has(m)) {
					return c.members[m] + "(" + args(call) + ")";
				}
				return fail();
			}
			if (_is_node_method(m) && !is_tween_chain(recv)) {
				const String obj = is_this_node(recv) ? String("node") : emit(recv);
				return emit_node_method(m, obj, call);
			}
			if (m == "emit" && (is_this_node(recv))) {
				return "CC.emit(node" + (argc ? ", " + args(call) : String()) + ")";
			}
			if ((m == "play" || m == "stop" || m == "crossFade") && r.kind == Expr::MEMBER && n(r.kids[0]).kind == Expr::THIS) {
				const String *ts_type = c.member_types.getptr(r.s);
				if (ts_type && ts_type->contains("Animation")) {
					const String target = emit(recv);
					if (m == "stop") {
						return "CC.stop_animation(" + target + ")";
					}
					return "CC.play_animation(" + target + (argc ? ", " + emit(call.kids[1]) : String()) + ")";
				}
			}
			if (m == "equals" && argc == 1) {
				return "(" + emit(recv) + " == " + emit(call.kids[1]) + ")";
			}
			if (m == "clone" && argc == 0) {
				return emit(recv); // Vectors/colors are values in GDScript.
			}
			if (m == "length" && argc == 0) {
				return emit(recv) + ".length()";
			}
			if (m == "toString" && argc == 0) {
				return "str(" + emit(recv) + ")";
			}
			if (m == "push" && argc >= 1) {
				return emit(recv) + ".append(" + args(call) + ")";
			}
			if (m == "indexOf" && argc == 1) {
				return emit(recv) + ".find(" + args(call) + ")";
			}
			if (m == "includes" && argc == 1) {
				return emit(recv) + ".has(" + args(call) + ")";
			}
			if (m == "toFixed" && argc == 1) {
				return "(\"%.\" + str(" + emit(call.kids[1]) + ") + \"f\") % " + emit(recv);
			}
			if ((m == "on" || m == "once" || m == "off") && argc >= 2) {
				const String fn = emit(call.kids[2]);
				if (r.kind == Expr::IDENT && (r.s == "input" || r.s == "systemEvent") && c.local(r.s).is_empty()) {
					if (m == "off") {
						return "CC.input_off(self, " + event_type(call.kids[1]) + ", " + fn + ")";
					}
					return "CC.input_on(self, " + event_type(call.kids[1]) + ", " + fn + (m == "once" ? ", true)" : ")");
				}
				const String obj = is_this_node(recv) ? String("node") : emit(recv);
				if (m == "off") {
					return "CC.off(" + obj + ", " + event_type(call.kids[1]) + ", " + fn + ")";
				}
				return "CC.on(" + obj + ", " + event_type(call.kids[1]) + ", " + fn + (m == "once" ? ", true)" : ")");
			}
			if (m == "emit" && r.kind == Expr::INDEX && n(r.kids[0]).kind == Expr::MEMBER) {
				// button.clickEvents[0].emit([...]): what the control's own signal triggers.
				const Expr &list = n(r.kids[0]);
				if (list.s == "clickEvents" || list.s == "checkEvents" || list.s == "slideEvents" || list.s == "editingDidEnded" || list.s == "editingReturn" || list.s == "textChanged") {
					return "CC.fire_events(" + emit(list.kids[0]) + ", \"" + list.s + "\")";
				}
			}
			if (m == "emit" && argc >= 1 && argc <= 4) {
				const Expr::Kind k0 = n(call.kids[1]).kind;
				if (k0 == Expr::ARRAY || k0 == Expr::OBJECT || k0 == Expr::NUM || k0 == Expr::BOOL || k0 == Expr::NULLV) {
					return fail(); // Not an event name.
				}
				const String obj = is_this_node(recv) ? String("node") : emit(recv);
				return "CC.emit(" + obj + ", " + args(call) + ")";
			}
			if (m == "bind" && argc == 1 && n(call.kids[1]).kind == Expr::THIS) {
				return emit(recv); // GDScript method references are already bound.
			}
			// tween(target).to(...).call(...).start(): CC.tween builds the same chain.
			if (is_tween_chain(recv)) {
				const String name = m == "call" ? String("call_") : (m == "set" ? String("set_") : m);
				return emit(recv) + "." + name + "(" + args(call) + ")";
			}
			// Rigid bodies (3D and 2D; 2D converts Cocos' Y-up).
			{
				static const char *body_methods[][2] = { { "applyForce", "apply_force" }, { "applyForceToCenter", "apply_central_force" }, { "applyImpulse", "apply_impulse" }, { "applyLinearImpulse", "apply_impulse" }, { "applyLinearImpulseToCenter", "apply_central_impulse" }, { "applyTorque", "apply_torque" }, { "applyAngularImpulse", "apply_torque_impulse" }, { "setLinearVelocity", "set_linear_velocity" }, { "getLinearVelocity", "get_linear_velocity" }, { "setAngularVelocity", "set_angular_velocity" }, { "getAngularVelocity", "get_angular_velocity" }, { "wakeUp", "wake_up" }, { "sleep", "sleep" }, { "clearState", "clear_state" } };
				for (const auto &bm : body_methods) {
					if (m == bm[0]) {
						if (String(bm[0]).begins_with("get") && argc != 0) {
							return fail(); // getLinearVelocity(out): a statement.
						}
						return "CC." + String(bm[1]) + "(" + emit(recv) + (argc ? ", " + args(call) : String()) + ")";
					}
				}
			}
			// JavaScript arrays and strings.
			{
				const String o = emit(recv);
				const String a = args(call);
				if (m == "forEach" && argc == 1) {
					return "CC.for_each(" + o + ", " + a + ")";
				}
				if (m == "some" && argc == 1) {
					return o + ".any(" + a + ")";
				}
				if (m == "every" && argc == 1) {
					return o + ".all(" + a + ")";
				}
				if (m == "find" && argc == 1) {
					return "CC.array_find(" + o + ", " + a + ")";
				}
				if (m == "findIndex" && argc == 1) {
					return "CC.array_find_index(" + o + ", " + a + ")";
				}
				if (m == "splice" && argc >= 1) {
					return "CC.splice(" + o + ", " + a + ")";
				}
				if (m == "pop" && argc == 0) {
					return o + ".pop_back()";
				}
				if (m == "shift" && argc == 0) {
					return o + ".pop_front()";
				}
				if (m == "unshift" && argc == 1) {
					return o + ".push_front(" + a + ")";
				}
				if (m == "concat" && argc >= 1) {
					return "CC.concat(" + o + ", [" + a + "])";
				}
				if (m == "join" && argc <= 1) {
					return "CC.join(" + o + (argc ? ", " + a : String()) + ")";
				}
				if (m == "sort" && argc <= 1) {
					return "CC.sort(" + o + (argc ? ", " + a : String()) + ")";
				}
				if (m == "reverse" && argc == 0) {
					return "CC.reverse(" + o + ")";
				}
				if (m == "lastIndexOf" && argc == 1) {
					return o + ".rfind(" + a + ")";
				}
				if (m == "substring" && (argc == 1 || argc == 2)) {
					return "CC.substring(" + o + ", " + a + ")";
				}
				if ((m == "toUpperCase" || m == "toLowerCase" || m == "trim" || m == "trimStart" || m == "trimEnd") && argc == 0) {
					const char *gd = m == "toUpperCase" ? "to_upper()" : (m == "toLowerCase" ? "to_lower()" : (m == "trim" ? "strip_edges()" : (m == "trimStart" ? "strip_edges(true, false)" : "strip_edges(false, true)")));
					return o + "." + gd;
				}
				if ((m == "startsWith" || m == "endsWith") && argc == 1) {
					return o + (m == "startsWith" ? ".begins_with(" : ".ends_with(") + a + ")";
				}
				if (m == "charAt" && argc == 1) {
					return o + "[" + a + "]";
				}
				if (m == "charCodeAt" && argc == 1) {
					return o + ".unicode_at(" + a + ")";
				}
				if ((m == "padStart" || m == "padEnd") && argc == 2) {
					return "str(" + o + ")" + (m == "padStart" ? ".lpad(" : ".rpad(") + a + ")";
				}
				if (m == "hasOwnProperty" && argc == 1) {
					return o + ".has(" + a + ")";
				}
			}
			if (r.kind == Expr::MEMBER && r.s == "intersect" && n(r.kids[0]).kind == Expr::IDENT && n(r.kids[0]).s == "geometry" && global("geometry")) {
				static const char *tests[][2] = { { "rayAABB", "ray_aabb" }, { "raySphere", "ray_sphere" }, { "rayPlane", "ray_plane" }, { "rayModel", "ray_model" }, { "rayMesh", "ray_model" } };
				for (const auto &tst : tests) {
					if (m == tst[0]) {
						return String("CC.") + tst[1] + "(" + args(call) + ")";
					}
				}
				return fail();
			}
			if (m == "apply" && argc == 2 && r.kind == Expr::MEMBER && r.s == "push" && n(r.kids[0]).kind == Expr::MEMBER && n(r.kids[0]).s == "prototype" && n(n(r.kids[0]).kids[0]).kind == Expr::IDENT && n(n(r.kids[0]).kids[0]).s == "Array") {
				return emit(call.kids[1]) + ".append_array(" + emit(call.kids[2]) + ")"; // Array.prototype.push.apply(a, b)
			}
			if (r.kind == Expr::MEMBER && r.s == "Ray" && n(r.kids[0]).kind == Expr::IDENT && n(r.kids[0]).s == "geometry" && global("geometry")) {
				if (m == "fromPoints" && argc == 3) {
					return "CC.ray_from_points(" + args(call) + ")";
				}
				if (m == "create" && argc <= 6) {
					return "CC.new_ray(" + args(call) + ")";
				}
				return fail();
			}
			// Engine internals: materials, cameras, matrices.
			if (r.kind != Expr::THIS) {
				const String o = is_this_node(recv) ? String("node") : emit(recv);
				static const char *pages[][2] = { { "setCurrentPageIndex", "page_set_index" }, { "scrollToPage", "page_set_index" }, { "getCurrentPageIndex", "page_get_index" }, { "getPages", "page_list" }, { "addPage", "page_add" }, { "insertPage", "page_insert" }, { "removePage", "page_remove" }, { "removePageAtIndex", "page_remove_at" }, { "removeAllPages", "page_clear" } };
				for (const auto &pg : pages) {
					if (m == pg[0]) {
						return String("CC.") + pg[1] + "(" + o + (argc ? ", " + args(call) : String()) + ")";
					}
				}
				if ((m == "setProperty" || m == "getProperty") && argc >= (m == "setProperty" ? 2 : 1)) {
					return String(m == "setProperty" ? "CC.mat_set(" : "CC.mat_get(") + o + ", " + args(call) + ")";
				}
				if (m == "initialize" && argc == 1 && n(call.kids[1]).kind == Expr::OBJECT) {
					return "CC.mat_init(" + o + ", " + args(call) + ")";
				}
				if (m == "overridePipelineStates" && argc >= 1) {
					return "CC.mat_override_states(" + o + ", " + args(call) + ")";
				}
				if ((m == "getMaterial" || m == "getSharedMaterial" || m == "getMaterialInstance" || m == "getRenderMaterial") && argc <= 1) {
					return "CC.get_material(" + o + ", " + (argc ? args(call) : String("0")) + (m == "getMaterialInstance" ? ", false)" : ", true)");
				}
				if ((m == "setMaterial" || m == "setMaterialInstance" || m == "setSharedMaterial") && (argc == 1 || argc == 2)) {
					return "CC.set_material(" + o + ", " + args(call) + ")";
				}
				if (m == "screenPointToRay" && (argc == 2 || argc == 3)) {
					return "CC.screen_point_to_ray(" + o + ", " + args(call) + ")";
				}
				if ((m == "worldToScreen" || m == "screenToWorld") && argc == 1) {
					return String(m == "worldToScreen" ? "CC.world_to_screen(" : "CC.screen_to_world(") + o + ", " + args(call) + ")";
				}
				if (m == "convertToUINode" && argc == 2) {
					return "CC.convert_to_ui_node(" + o + ", " + args(call) + ")";
				}
				if (m == "getWorldMatrix" && argc == 0) {
					return "CC.world_matrix(" + o + ")";
				}
				if ((m == "pause" || m == "resume") && argc == 0 && (type_of(recv).begins_with("AudioSource") || type_of(recv).is_empty())) {
					return String("CC.audio_") + m + "(" + o + ")";
				}
				if (m == "reset" && argc == 1 && n(call.kids[1]).kind == Expr::OBJECT) {
					return "CC.reset_with(" + o + ", " + args(call) + ")";
				}
				if ((m == "getOriginalSize" || m == "getRect" || m == "getOffset" || m == "isRotated") && argc == 0) {
					const char *fn = m == "getOriginalSize" ? "original_size" : (m == "getRect" ? "rect" : (m == "getOffset" ? "offset" : "rotated"));
					return String("CC.frame_") + fn + "(" + o + ")";
				}
				if (m == "resize" && argc == 2) {
					return "CC.reset_with(" + o + ", {\"width\": " + emit(call.kids[1]) + ", \"height\": " + emit(call.kids[2]) + "})"; // renderTexture.resize(w, h)
				}
				if (m == "uploadData" && argc >= 1) {
					return "CC.texture_upload(" + o + ", " + args(call) + ")";
				}
				if (m == "readPixels" && argc <= 5) {
					return "CC.rt_read_pixels(" + o + (argc ? ", " + args(call) : String()) + ")";
				}
				if (m == "getGFXTexture" && argc == 0) {
					return "CC.rt_live(" + o + ")";
				}
				if (m == "updateMaterial" && argc == 0) {
					return "CC.noop()"; // Sprites pick up their new frame themselves.
				}
				if (m == "setContentSize" && (argc == 1 || argc == 2)) {
					return "CC.set_content_size(" + o + ", " + args(call) + ")";
				}
				if (m == "load" && argc >= 1 && argc <= 3) {
					return "CC.bundle_load(" + o + ", " + args(call) + ")"; // bundle.load(path, [Type], cb)
				}
				if ((m == "getScrollOffset" || m == "getMaxScrollOffset") && argc == 0) {
					return String(m == "getScrollOffset" ? "CC.scroll_offset(" : "CC.max_scroll_offset(") + o + ")";
				}
				if (m == "scrollToOffset" && argc >= 1) {
					return "CC.scroll_to_offset(" + o + ", " + args(call) + ")";
				}
				if (m == "onLoaded" && argc == 0) {
					return "CC.on_loaded(" + o + ")";
				}
				static const char *bits[] = { "setGroup", "getGroup", "addGroup", "removeGroup", "setMask", "getMask", "addMask", "removeMask", nullptr };
				for (int k = 0; bits[k]; k++) {
					if (m == bits[k] && argc == (m.begins_with("get") ? 0 : 1)) {
						return "CC.collision_bits(" + o + ", \"" + m + "\"" + (argc ? ", " + args(call) : String()) + ")";
					}
				}
			}
			// Cocos API with no mapping: keep the line as a TODO rather than emit
			// code that compiles but fails at runtime.
			static const char *cocos_api[] = { "set", "on", "off", "once", "emit", "getState", "schedule", "scheduleOnce", "unschedule", "runAction", "stopAllActions", "to", "by", "start", "union", "repeat", "repeatForever", "delay", "call", "sequence", "parallel", "getContentSize", "setContentSize", "convertToWorldSpaceAR", "convertToNodeSpaceAR", "setAnchorPoint", "lookAt", "setWorldRotation", "getWorldRotation", "setRotation", "getRotation", "applyForce", "applyForceToCenter", "applyTorque", "applyLinearImpulse", "applyLinearImpulseToCenter", "applyAngularImpulse", "setLinearVelocity", "getLinearVelocity", "setAngularVelocity", "getAngularVelocity", "loadScene", "preloadScene", "load", "loadDir", "getComponents", "addComponent", "pauseSystemEvents", "resumeSystemEvents", "setWorldPosition", "inverseTransformPoint", "setTextureRect", nullptr };
			for (int k = 0; cocos_api[k]; k++) {
				if (m == cocos_api[k]) {
					return fail();
				}
			}
			// A method of another script or a GDScript object: resolved at runtime.
			return emit(recv) + "." + m + "(" + args(call) + ")";
		}
		if (callee.kind == Expr::IDENT) {
			const String f = callee.s;
			if (!c.local(f).is_empty()) {
				return c.local(f) + ".call(" + args(call) + ")"; // A function held in a variable.
			}
			if (const String *imp = c.imports.getptr(f)) {
				return *imp + "(" + args(call) + ")";
			}
			if (const String *mod = c.module_names.getptr(f)) {
				return *mod + "(" + args(call) + ")";
			}
			if (f == "setTimeout" && (argc == 1 || argc == 2)) {
				return "CC.set_timeout(self, " + emit(call.kids[1]) + ", " + (argc == 2 ? emit(call.kids[2]) : String("0")) + ")";
			}
			if (f == "setInterval" && argc == 2) {
				return "CC.set_interval(self, " + args(call) + ")";
			}
			if ((f == "clearTimeout" || f == "clearInterval") && argc == 1) {
				return "CC.clear_timer(" + args(call) + ")";
			}
			if (f == "find" && (argc == 1 || argc == 2)) {
				return "CC.find(self, " + args(call) + ")";
			}
			if (f == "tween" && argc <= 1) {
				return "CC.tween(self" + (argc ? ", " + args(call) : String()) + ")";
			}
			if ((f == "clamp" || f == "lerp") && (argc == 3)) {
				return f + "(" + args(call) + ")";
			}
			if (f == "clamp01" && argc == 1) {
				return "clampf(" + args(call) + ", 0.0, 1.0)";
			}
			if (f == "toRadian" && argc == 1) {
				return "deg_to_rad(" + args(call) + ")";
			}
			if (f == "toDegree" && argc == 1) {
				return "rad_to_deg(" + args(call) + ")";
			}
			if (f == "randomRange" && argc == 2) {
				return "randf_range(" + args(call) + ")";
			}
			if (f == "randomRangeInt" && argc == 2) {
				return "randi_range(" + emit(call.kids[1]) + ", (" + emit(call.kids[2]) + ") - 1)";
			}
			if (f == "isNaN" && argc == 1) {
				return "is_nan(float(" + args(call) + "))";
			}
			if (f == "quat" && argc <= 4) {
				return argc == 0 ? String("Quaternion()") : "Quaternion(" + args(call) + ")";
			}
			if (f == "instantiate" && argc == 1) {
				return "CC.instantiate(" + args(call) + ")";
			}
			if (f == "parseInt" && argc >= 1) {
				return "int(" + emit(call.kids[1]) + ")";
			}
			if ((f == "parseFloat" || f == "Number") && argc == 1) {
				return "float(" + emit(call.kids[1]) + ")";
			}
			if (f == "String" && argc == 1) {
				return "str(" + emit(call.kids[1]) + ")";
			}
			if (f == "isValid" && argc >= 1) {
				return "is_instance_valid(" + emit(call.kids[1]) + ")";
			}
			if ((f == "v3" || f == "v2" || f == "color") && c.local(f).is_empty()) {
				const char *ctor = f == "v3" ? "Vector3" : (f == "v2" ? "Vector2" : "Color8");
				return String(ctor) + "(" + args(call) + ")";
			}
			return fail();
		}
		return fail();
	}

	String emit(int id) {
		const bool was_ok = ok;
		const String r = emit_node(id);
		if (was_ok && !ok && fail_reason.is_empty()) {
			const Expr &e = n(id);
			static const char *kinds[] = { "ident", "num", "str", "this", "null", "bool", "array", "object", "call", "member", "index", "unary", "binary", "ternary", "new", "assign", "postfix", "prefix", "optchain", "lambda", "template", "bad" };
			String what = String(kinds[MIN((int)e.kind, 21)]) + " " + e.s;
			if (e.kind == Expr::CALL && n(e.kids[0]).kind == Expr::MEMBER) {
				what += "." + n(e.kids[0]).s + "()";
			} else if (e.kind == Expr::CALL && n(e.kids[0]).kind == Expr::IDENT) {
				what += n(e.kids[0]).s + "()";
			}
			fail_reason = what.strip_edges();
		}
		return r;
	}

	String emit_node(int id) {
		if (!ok) {
			return String();
		}
		const Expr &e = n(id);
		switch (e.kind) {
			case Expr::NUM:
				return e.s;
			case Expr::STR:
				return _quote(e.s);
			case Expr::NULLV:
				return "null";
			case Expr::BOOL:
				return e.s;
			case Expr::THIS:
				return "self";
			case Expr::IDENT: {
				const String l = c.local(e.s);
				if (!l.is_empty()) {
					return l;
				}
				if (c.enums.has(e.s)) {
					return e.s;
				}
				if (e.s == "NaN") {
					return "NAN";
				}
				if (e.s == "Infinity") {
					return "INF";
				}
				if (const String *imp = c.imports.getptr(e.s)) {
					return *imp;
				}
				if (const String *mod = c.module_names.getptr(e.s)) {
					return *mod;
				}
				// Cocos engine singletons, through the runtime helper.
				static const char *singletons[][2] = { { "PhysicsSystem", "CC.physics_3d()" }, { "PhysicsSystem2D", "CC.physics_2d()" }, { "profiler", "CC.profiler()" }, { "screen", "CC.screen_info()" }, { "macro", "CC.macro()" }, { "localStorage", "CC.local_storage()" } };
				for (const auto &sg : singletons) {
					if (e.s == sg[0]) {
						return sg[1];
					}
				}
				return fail(); // Unknown global (a Cocos API, import, module...).
			}
			case Expr::OBJECT: {
				String out = "{";
				for (uint32_t i = 0; i < e.kids.size(); i++) {
					out += (i ? ", " : "") + _quote(e.params[i]) + ": " + emit(e.kids[i]);
				}
				return out + "}";
			}
			case Expr::TEMPLATE:
				return template_string(e.s);
			case Expr::ARRAY: {
				String out = "[";
				for (uint32_t i = 0; i < e.kids.size(); i++) {
					out += (i ? ", " : "") + emit(e.kids[i]);
				}
				return out + "]";
			}
			case Expr::NEW: {
				String a;
				for (uint32_t i = 0; i < e.kids.size(); i++) {
					a += (i ? ", " : "") + emit(e.kids[i]);
				}
				const String cls = e.s.trim_prefix("cc.").trim_prefix("math.");
				const bool single_number = e.kids.size() == 1 && (n(e.kids[0]).kind == Expr::NUM || (n(e.kids[0]).kind == Expr::UNARY && n(n(e.kids[0]).kids[0]).kind == Expr::NUM));
				if (cls == "Vec3") {
					if (e.kids.size() == 1 && !single_number) {
						return "Vector3(" + a + ")"; // Copy constructor.
					}
					for (uint32_t k = e.kids.size(); k > 0 && k < 3; k++) {
						a += ", 0";
					}
					return "Vector3(" + a + ")";
				}
				if (cls == "Vec2" || cls == "Size") {
					if (single_number) {
						a += ", 0"; // new Vec2(x): y defaults to 0.
					}
					return "Vector2(" + a + ")";
				}
				if (cls == "Color") {
					return e.kids.is_empty() ? String("Color.WHITE") : "Color8(" + a + ")";
				}
				if (cls == "Quat") {
					return e.kids.is_empty() ? String("Quaternion()") : "Quaternion(" + a + ")";
				}
				if (cls == "Vec4" && e.kids.size() == 4) {
					// new Vec4(c.x, c.y, c.z, c.w): a copy, also of a color (Cocos colors have x..w).
					bool same = true;
					String base;
					static const char *xyzw[] = { "x", "y", "z", "w" };
					for (int k = 0; k < 4 && same; k++) {
						const Expr &m = n(e.kids[k]);
						same = m.kind == Expr::MEMBER && m.s == xyzw[k] && is_pure(m.kids[0]);
						if (same) {
							const String b = emit(m.kids[0]);
							same = k == 0 || b == base;
							base = b;
						}
					}
					if (same) {
						return "CC.vec4(" + base + ")";
					}
				}
				if (cls == "Vec4") {
					if (e.kids.size() == 1 && !single_number) {
						return "Vector4(" + a + ")";
					}
					for (uint32_t k = e.kids.size(); k < 4; k++) {
						a += String(a.is_empty() ? "" : ", ") + "0";
					}
					return "Vector4(" + a + ")";
				}
				if (cls == "Mat4" && e.kids.is_empty()) {
					return "Transform3D()";
				}
				if (cls == "Material" && e.kids.is_empty()) {
					return "CC.new_material()";
				}
				if (cls == "Texture2D" && e.kids.is_empty()) {
					return "CC.new_texture()";
				}
				if (cls == "RenderTexture" && e.kids.is_empty()) {
					return "CC.new_render_texture()";
				}
				if (cls == "SpriteFrame" && e.kids.is_empty()) {
					return "CC.new_sprite_frame()";
				}
				if (cls == "Primitive" && e.kids.size() <= 1) {
					return "CC.primitive_of(" + a + ")";
				}
				if ((cls == "geometry.Ray" || cls == "Ray") && e.kids.size() <= 6) {
					return "CC.new_ray(" + a + ")";
				}
				if ((cls == "geometry.AABB" || cls == "AABB") && e.kids.size() == 6) {
					// center and half extents -> position and size.
					return "AABB(Vector3(" + emit(e.kids[0]) + ", " + emit(e.kids[1]) + ", " + emit(e.kids[2]) + ") - Vector3(" + emit(e.kids[3]) + ", " + emit(e.kids[4]) + ", " + emit(e.kids[5]) + "), Vector3(" + emit(e.kids[3]) + ", " + emit(e.kids[4]) + ", " + emit(e.kids[5]) + ") * 2)";
				}
				static const char *typed_arrays[] = { "Float32Array", "Float64Array", "Int8Array", "Int16Array", "Int32Array", "Uint8Array", "Uint16Array", "Uint32Array", "Uint8ClampedArray", nullptr };
				for (int k = 0; typed_arrays[k]; k++) {
					if (cls == typed_arrays[k] && e.kids.size() <= 1) {
						return "CC.new_array(" + a + ")";
					}
				}
				if (cls == "Node" && e.kids.size() <= 1) {
					return "CC.new_node(" + (e.kids.is_empty() ? String("\"\"") : a) + (c.ui_script ? ", true)" : ")");
				}
				if (cls == "Array" && e.kids.is_empty()) {
					return "[]";
				}
				if (cls == "Map" && e.kids.is_empty()) {
					return "{}";
				}
				return fail();
			}
			case Expr::MEMBER: {
				const int recv = e.kids[0];
				const Expr &r = n(recv);
				if (r.kind == Expr::THIS) {
					if (e.s == "node") {
						return "node";
					}
					if (const String *g = c.members.getptr(e.s)) {
						return *g;
					}
					if (e.s == "enabled") {
						return "is_processing()";
					}
					return fail();
				}
				if (r.kind == Expr::IDENT && r.s == c.class_name && !c.class_name.is_empty() && global(r.s)) {
					// ClassName.staticMember inside the class itself.
					if (const String *g = c.members.getptr(e.s)) {
						return *g;
					}
					return fail();
				}
				if (r.kind == Expr::IDENT && global(r.s)) {
					// Cocos constants.
					if (r.s == "Color") {
						static const char *colors[] = { "WHITE", "BLACK", "TRANSPARENT", "GRAY", "RED", "GREEN", "BLUE", "YELLOW", "CYAN", "MAGENTA", nullptr };
						for (int k = 0; colors[k]; k++) {
							if (e.s == colors[k]) {
								return "Color." + e.s;
							}
						}
						return fail();
					}
					if (r.s == "Quat" && e.s == "IDENTITY") {
						return "Quaternion.IDENTITY";
					}
					if (r.s == "math" && e.s == "PI") {
						return "PI";
					}
					if (r.s == "game") {
						if (e.s == "totalTime") {
							return "Time.get_ticks_msec()";
						}
						if (e.s == "frameRate") {
							return "Engine.max_fps";
						}
						if (e.s == "deltaTime") {
							return "get_process_delta_time()";
						}
						return fail();
					}
					if (r.s == "sys") {
						if (e.s == "isMobile") {
							return "OS.has_feature(\"mobile\")";
						}
						if (e.s == "isBrowser") {
							return "OS.has_feature(\"web\")";
						}
						if (e.s == "isNative") {
							return "(not OS.has_feature(\"web\"))";
						}
						if (e.s == "platform" || e.s == "os") {
							return "OS.get_name()";
						}
						if (e.s == "language" || e.s == "languageCode") {
							return "OS.get_locale_language()";
						}
						if (e.s == "localStorage") {
							return "CC.local_storage()";
						}
						return fail();
					}
					if (r.s == "screen") {
						if (e.s == "windowSize") {
							return "Vector2(DisplayServer.window_get_size())";
						}
						if (e.s == "devicePixelRatio") {
							return "DisplayServer.screen_get_scale()";
						}
						return fail();
					}
				}
				if (r.kind == Expr::MEMBER && (r.s == "Platform" || r.s == "OS") && n(r.kids[0]).kind == Expr::IDENT && n(r.kids[0]).s == "sys") {
					return "\"" + e.s + "\""; // sys.Platform.WECHAT_GAME: compared with OS.get_name().
				}
				if (r.kind == Expr::IDENT && r.s == "Math" && c.local("Math").is_empty()) {
					if (e.s == "PI") {
						return "PI";
					}
					if (e.s == "E") {
						return "exp(1.0)";
					}
					return fail();
				}
				if (r.kind == Expr::IDENT && (r.s == "Vec3" || r.s == "Vec2") && c.local(r.s).is_empty()) {
					const String v = r.s == "Vec3" ? "Vector3" : "Vector2";
					if (e.s == "ZERO" || e.s == "ONE") {
						return v + "." + e.s;
					}
					if (e.s == "UNIT_X") {
						return v + "(1, 0" + (v == "Vector3" ? ", 0)" : ")");
					}
					if (e.s == "UNIT_Y") {
						return v + "(0, 1" + (v == "Vector3" ? ", 0)" : ")");
					}
					if (e.s == "UNIT_Z" && v == "Vector3") {
						return "Vector3(0, 0, 1)";
					}
					if (e.s == "NEG_ONE") {
						return "-" + v + ".ONE";
					}
					if (e.s == "FORWARD" && v == "Vector3") {
						return "Vector3(0, 0, -1)";
					}
					if ((e.s == "UP" || e.s == "RIGHT") && v == "Vector3") {
						return "Vector3." + e.s;
					}
					return fail();
				}
				// Cocos engine internals.
				const auto is_global_ident = [&](int p_id, const char *p_name) {
					const Expr &x = n(p_id);
					return x.kind == Expr::IDENT && x.s == p_name && global(p_name);
				};
				if (r.kind == Expr::MEMBER && n(r.kids[0]).kind == Expr::IDENT && global(n(r.kids[0]).s) && (n(r.kids[0]).s == "Graphics" || n(r.kids[0]).s == "GraphicsComponent" || n(r.kids[0]).s == "Sprite" || n(r.kids[0]).s == "SpriteComponent")) {
					static const char *consts[][3] = {
						{ "LineCap", "BUTT", "0" },
						{ "LineCap", "ROUND", "1" },
						{ "LineCap", "SQUARE", "2" },
						{ "LineJoin", "BEVEL", "0" },
						{ "LineJoin", "ROUND", "1" },
						{ "LineJoin", "MITER", "2" },
						{ "Type", "SIMPLE", "0" },
						{ "Type", "SLICED", "1" },
						{ "Type", "TILED", "2" },
						{ "Type", "FILLED", "3" },
						{ "FillType", "HORIZONTAL", "0" },
						{ "FillType", "VERTICAL", "1" },
						{ "FillType", "RADIAL", "2" },
						{ "SizeMode", "CUSTOM", "0" },
						{ "SizeMode", "TRIMMED", "1" },
						{ "SizeMode", "RAW", "2" },
					};
					for (const auto &k : consts) {
						if (r.s == k[0] && e.s == k[1]) {
							return k[2];
						}
					}
				}
				if (r.kind == Expr::IDENT && global(r.s) && (r.s == "Graphics" || r.s == "GraphicsComponent") && (e.s == "LineCap" || e.s == "LineJoin")) {
					return e.s == "LineCap" ? "{\"BUTT\": 0, \"ROUND\": 1, \"SQUARE\": 2}" : "{\"BEVEL\": 0, \"ROUND\": 1, \"MITER\": 2}";
				}
				if (r.kind == Expr::IDENT && global(r.s) && (r.s == "Sprite" || r.s == "SpriteComponent") && (e.s == "Type" || e.s == "FillType" || e.s == "SizeMode")) {
					return e.s == "Type" ? "{\"SIMPLE\": 0, \"SLICED\": 1, \"TILED\": 2, \"FILLED\": 3}" : (e.s == "FillType" ? "{\"HORIZONTAL\": 0, \"VERTICAL\": 1, \"RADIAL\": 2}" : "{\"CUSTOM\": 0, \"TRIMMED\": 1, \"RAW\": 2}");
				}
				if (r.kind == Expr::MEMBER && r.s == "Type" && (is_global_ident(r.kids[0], "Mask") || is_global_ident(r.kids[0], "MaskComponent"))) {
					static const char *types[] = { "GRAPHICS_RECT", "GRAPHICS_ELLIPSE", "GRAPHICS_STENCIL", "SPRITE_STENCIL", nullptr };
					for (int k = 0; types[k]; k++) {
						if (e.s == types[k]) {
							return itos(k);
						}
					}
					return fail();
				}
				// Rigid body types as the 3D codes CC.set_type reads (DYNAMIC 1, STATIC 2, KINEMATIC 4).
				if ((r.kind == Expr::MEMBER && (r.s == "ERigidBodyType" || r.s == "ERigidBody2DType") && is_global_ident(r.kids[0], "physics")) || (r.kind == Expr::IDENT && (r.s == "ERigidBodyType" || r.s == "ERigidBody2DType") && global(r.s))) {
					static const char *types[][2] = { { "DYNAMIC", "1" }, { "STATIC", "2" }, { "KINEMATIC", "4" }, { "Dynamic", "1" }, { "Static", "2" }, { "Kinematic", "4" }, { "Animated", "4" } };
					for (const auto &k : types) {
						if (e.s == k[0]) {
							return k[1];
						}
					}
					return fail();
				}
				if (r.kind == Expr::IDENT && r.s == "Director" && global("Director") && e.s.begins_with("EVENT_")) {
					return "\"" + e.s.to_lower() + "\"";
				}
				if (r.kind == Expr::MEMBER && r.s == "PrimitiveType" && is_global_ident(r.kids[0], "Primitive")) {
					static const char *kinds[] = { "BOX", "SPHERE", "CYLINDER", "CONE", "CAPSULE", "TORUS", "PLANE", "QUAD", nullptr };
					for (int k = 0; kinds[k]; k++) {
						if (e.s == kinds[k]) {
							return itos(k);
						}
					}
					return fail();
				}
				if (is_global_ident(recv, "physics") && (e.s == "PhysicsSystem" || e.s == "PhysicsSystem2D")) {
					return e.s == "PhysicsSystem" ? "CC.physics_3d()" : "CC.physics_2d()";
				}
				if (r.kind == Expr::IDENT && global(r.s) && (r.s == "ERaycast2DType" || r.s == "EPhysics2DDrawFlags" || r.s == "Contact2DType")) {
					static const char *consts[][3] = {
						{ "ERaycast2DType", "Closest", "0" },
						{ "ERaycast2DType", "Any", "1" },
						{ "ERaycast2DType", "AllClosest", "2" },
						{ "ERaycast2DType", "All", "3" },
						{ "EPhysics2DDrawFlags", "None", "0" },
						{ "EPhysics2DDrawFlags", "Shape", "1" },
						{ "EPhysics2DDrawFlags", "Joint", "2" },
						{ "EPhysics2DDrawFlags", "Aabb", "4" },
						{ "EPhysics2DDrawFlags", "Pair", "8" },
						{ "EPhysics2DDrawFlags", "CenterOfMass", "16" },
						{ "EPhysics2DDrawFlags", "Particle", "32" },
						{ "EPhysics2DDrawFlags", "Controller", "64" },
						{ "EPhysics2DDrawFlags", "All", "63" },
						{ "Contact2DType", "BEGIN_CONTACT", "\"begin-contact\"" },
						{ "Contact2DType", "END_CONTACT", "\"end-contact\"" },
						{ "Contact2DType", "PRE_SOLVE", "\"pre-solve\"" },
						{ "Contact2DType", "POST_SOLVE", "\"post-solve\"" },
					};
					for (const auto &k : consts) {
						if (r.s == k[0] && e.s == k[1]) {
							return k[2];
						}
					}
					return fail();
				}
				// gfx.CullMode.FRONT and friends: the name, read by the material helpers.
				if ((r.kind == Expr::MEMBER && is_global_ident(r.kids[0], "gfx")) || (r.kind == Expr::IDENT && r.s.begins_with("GFX") && global(r.s))) {
					return "\"" + e.s + "\"";
				}
				if (r.kind == Expr::MEMBER && is_global_ident(r.kids[0], "sys") && (r.s == "Platform" || r.s == "Feature")) {
					return "\"" + e.s + "\"";
				}
				if (r.kind == Expr::MEMBER && is_global_ident(r.kids[0], "sys") && r.s == "OS") {
					static const char *oses[][2] = { { "WINDOWS", "Windows" }, { "IOS", "iOS" }, { "ANDROID", "Android" }, { "OSX", "OS X" }, { "LINUX", "Linux" }, { "OHOS", "OHOS" }, { "OPENHARMONY", "OpenHarmony" }, { "UNKNOWN", "Unknown" } };
					for (const auto &o : oses) {
						if (e.s == o[0]) {
							return String("\"") + o[1] + "\"";
						}
					}
					return fail();
				}
				if (is_global_ident(recv, "sys")) {
					static const char *sys_members[][2] = { { "platform", "CC.platform()" }, { "os", "CC.os_name()" }, { "isBrowser", "OS.has_feature(\"web\")" }, { "isMobile", "OS.has_feature(\"mobile\")" }, { "isNative", "(not OS.has_feature(\"web\"))" }, { "isLittleEndian", "true" }, { "language", "OS.get_locale_language()" }, { "languageCode", "OS.get_locale()" }, { "localStorage", "CC.local_storage()" } };
					for (const auto &sm : sys_members) {
						if (e.s == sm[0]) {
							return sm[1];
						}
					}
				}
				if (is_global_ident(recv, "director") && e.s == "root") {
					return "CC.director_root()";
				}
				if (is_global_ident(recv, "game")) {
					if (e.s == "canvas") {
						return "CC.screen_info()";
					}
					if (e.s == "totalTime") {
						return "Time.get_ticks_msec()";
					}
				}
				// DragonBones runtime names (the dragonbones module mirrors them).
				const auto is_db_ns = [&](int p_id) {
					const Expr &x = n(p_id);
					return x.kind == Expr::IDENT && x.s == "dragonBones" && c.local("dragonBones").is_empty();
				};
				if (is_db_ns(recv) && (e.s == "CCFactory" || e.s == "Factory")) {
					return "DragonBonesFactory";
				}
				if (r.kind == Expr::MEMBER && r.s == "EventObject" && is_db_ns(r.kids[0])) {
					static const char *events[][2] = { { "START", "start" }, { "LOOP_COMPLETE", "loopComplete" }, { "COMPLETE", "complete" }, { "FADE_IN", "fadeIn" }, { "FADE_IN_COMPLETE", "fadeInComplete" }, { "FADE_OUT", "fadeOut" }, { "FADE_OUT_COMPLETE", "fadeOutComplete" }, { "FRAME_EVENT", "frameEvent" }, { "SOUND_EVENT", "soundEvent" } };
					for (const auto &ev : events) {
						if (e.s == ev[0]) {
							return String("\"") + ev[1] + "\"";
						}
					}
					return fail();
				}
				if (r.kind == Expr::MEMBER && r.s == "AnimationFadeOutMode" && is_db_ns(r.kids[0])) {
					static const char *modes[] = { "None", "SameLayer", "SameGroup", "SameLayerAndGroup", "All", "Single", nullptr };
					for (int i = 0; modes[i]; i++) {
						if (e.s == modes[i]) {
							return itos(i);
						}
					}
					return fail();
				}
				if (r.kind == Expr::MEMBER && r.s == "AnimationCacheMode") {
					return e.s == "SHARED_CACHE" ? "1" : (e.s == "PRIVATE_CACHE" ? "2" : "0");
				}
				if (r.kind == Expr::IDENT && r.s == "KeyCode" && c.local("KeyCode").is_empty()) {
					const int code = _cocos_key_code(e.s);
					return code < 0 ? fail() : itos(code);
				}
				if (r.kind == Expr::MEMBER && r.s == "EventType") {
					return "\"" + e.s + "\"";
				}
				if (r.kind == Expr::IDENT && (r.s == "NodeEventType" || r.s == "SystemEventType" || r.s == "InputEventType") && global(r.s)) {
					return "\"" + e.s + "\"";
				}
				if (r.kind == Expr::IDENT && r.s == "Number" && c.local("Number").is_empty()) {
					if (e.s == "MAX_VALUE" || e.s == "MAX_SAFE_INTEGER") {
						return "INF";
					}
					return fail();
				}
				if (r.kind == Expr::IDENT && c.enums.has(r.s)) {
					return r.s + "." + e.s;
				}
				const bool node_recv = is_this_node(recv);
				const String obj = node_recv ? String("node") : emit(recv);
				if (e.s == "node" && !node_recv) {
					return "CC.node_of(" + obj + ")"; // component.node (a native node is its own node)
				}
				if (const ComponentProp *cp = _component_prop(type_of(recv), e.s)) {
					return String(cp->get).replace("%s", obj);
				}
				if (e.s == "worldRotation" || e.s == "worldScale" || (e.s == "rotation" && n(recv).kind != Expr::THIS)) {
					return String(e.s == "worldRotation" ? "CC.get_world_rotation(" : (e.s == "worldScale" ? "CC.get_world_scale(" : "CC.get_rotation(")) + obj + ")";
				}
				if (node_recv && e.s == "scene") {
					return "CC.get_scene(self)";
				}
				if (e.s == "contentSize") {
					return obj + ".size"; // UITransform: the Control itself.
				}
				if ((type_of(recv) == "Graphics" || type_of(recv) == "GraphicsComponent") && !node_recv) {
					return "CC.graphics(" + obj + ")." + e.s;
				}
				if (e.s == "camera" && !node_recv && (type_of(recv) == "Camera" || type_of(recv) == "CameraComponent")) {
					return obj; // The render camera is the Camera3D itself.
				}
				if (e.s == "model" && !node_recv && (type_of(recv).begins_with("MeshRenderer") || type_of(recv).begins_with("Model"))) {
					return obj; // The render model is the mesh node itself.
				}
				if ((e.s == "anchorX" || e.s == "anchorY") && !node_recv) {
					return "CC.get_anchor(" + obj + ")." + (e.s == "anchorX" ? "x" : "y");
				}
				if ((e.s == "insetTop" || e.s == "insetBottom" || e.s == "insetLeft" || e.s == "insetRight") && !node_recv) {
					return "CC.frame_inset(" + obj + ", \"" + e.s + "\")"; // Nine-slice borders; plain textures have none.
				}
				if ((e.s == "originalSize" || e.s == "rect" || e.s == "offset" || e.s == "rotated") && !node_recv) {
					return "CC.frame_" + e.s.to_snake_case() + "(" + obj + ")"; // SpriteFrame info, also for plain textures.
				}
				if (e.s == "targetTexture" && !node_recv) {
					return "CC.get_target_texture(" + obj + ")";
				}
				if (e.s == "matView" && !node_recv) {
					return "CC.view_matrix(" + obj + ")";
				}
				if ((e.s == "_uiProps" || e.s == "uiTransformComp" || e.s == "_camera") && !node_recv) {
					return obj; // UITransform and the render camera are the node itself.
				}
				const bool size_call = r.kind == Expr::CALL && n(r.kids[0]).kind == Expr::MEMBER && (n(r.kids[0]).s == "getCanvasSize" || n(r.kids[0]).s == "getVisibleSize" || n(r.kids[0]).s == "getVisibleSizeInPixel" || n(r.kids[0]).s == "getDesignResolutionSize" || n(r.kids[0]).s == "getFrameSize");
				if ((e.s == "width" || e.s == "height") && (type_of(recv) == "Size" || size_call)) {
					return obj + (e.s == "width" ? ".x" : ".y"); // Size -> Vector2.
				}
				if (e.s == "width" || e.s == "height") {
					return String(e.s == "width" ? "CC.get_width(" : "CC.get_height(") + obj + ")"; // Size, Rect, texture or UI node.
				}
				if (!node_recv && (e.s == "position" || e.s == "scale" || e.s == "angle")) {
					// Any Cocos node (the helpers fall back to plain properties).
					return "CC.get_" + e.s + "(" + obj + ")";
				}
				if (!node_recv && (e.s == "parent" || e.s == "children")) {
					return "CC.get_" + e.s + "(" + obj + ")";
				}
				if (e.s == "color") {
					return "CC.get_color(" + obj + ")";
				}
				if (!node_recv && (e.s == "material" || e.s == "sharedMaterial" || e.s == "customMaterial")) {
					return "CC.get_material(" + obj + (e.s == "sharedMaterial" ? ", 0, true)" : ")");
				}
				if (!node_recv && (e.s == "materials" || e.s == "sharedMaterials")) {
					return "CC.get_materials(" + obj + (e.s == "sharedMaterials" ? ", true)" : ")");
				}
				if (e.s == "passes" && !node_recv) {
					return "CC.mat_passes(" + obj + ")";
				}
				if (e.s == "worldMatrix") {
					return "CC.world_matrix(" + obj + ")";
				}
				if (e.s == "globals" && !node_recv) {
					return "CC.scene_globals(" + obj + ")";
				}
				if (e.s == "size" && type_of(recv).begins_with("Map")) {
					return obj + ".size()";
				}
				if (e.s == "graphics" && !node_recv && (type_of(recv) == "Mask" || type_of(recv) == "MaskComponent")) {
					return "CC.mask_graphics(" + obj + ")";
				}
				if (e.s == "useCCD" && !node_recv) {
					return obj + ".continuous_cd";
				}
				if (e.s == "toggleItems" && !node_recv) {
					return "CC.toggle_items(" + obj + ")";
				}
				if (e.s == "subMeshCount" && !node_recv) {
					return obj + ".get_surface_count()";
				}
				if (e.s == "texture" && !node_recv && !(type_of(recv) == "Graphics")) {
					return "CC.texture_of(" + obj + ")";
				}
				if (e.s == "uuid") {
					return "CC.uuid_of(" + obj + ")";
				}
				if (e.s == "isChecked" && !node_recv) {
					return "CC.is_checked(" + obj + ")";
				}
				if (e.s == "progress" && !node_recv) {
					return "CC.progress_of(" + obj + ")";
				}
				if (e.s == "allowSleep" && !node_recv && !obj.begins_with("CC.physics_")) {
					return obj + ".can_sleep";
				}
				if (e.s == "enabled") {
					return "CC.get_enabled(" + obj + ")";
				}
				if (e.s == "enabledContactListener") {
					return obj + ".contact_monitor";
				}
				if (e.s == "currentTime") {
					return "CC.get_current_time(" + obj + ")";
				}
				if (node_recv || e.s == "active" || e.s == "eulerAngles" || e.s == "worldPosition") {
					// Cocos node properties.
					if (e.s == "active") {
						return obj + ".visible";
					}
					if (e.s == "position") {
						return "CC.get_position(" + obj + ")";
					}
					if (e.s == "scale") {
						return "CC.get_scale(" + obj + ")";
					}
					if (e.s == "eulerAngles") {
						return "CC.get_euler(" + obj + ")";
					}
					if (e.s == "angle") {
						return "CC.get_angle(" + obj + ")";
					}
					if (e.s == "worldPosition") {
						return "CC.get_world_position(" + obj + ")";
					}
					if (e.s == "parent") {
						return obj + ".get_parent()";
					}
					if (e.s == "children") {
						return obj + ".get_children()";
					}
					if (e.s == "name") {
						return obj + ".name";
					}
					if (node_recv) {
						return fail();
					}
				}
				if (e.s == "length") {
					return "len(" + obj + ")";
				}
				if (e.s == "string") {
					return obj + ".text"; // Label / RichText / EditBox
				}
				if (e.s == "spriteFrame") {
					return obj + ".texture";
				}
				static const char *cocos_props[] = { "uiTransform", "anchorX", "anchorY", "worldMatrix", "layer", "linearVelocity", "angularVelocity", nullptr };
				for (int k = 0; cocos_props[k]; k++) {
					if (e.s == cocos_props[k]) {
						return fail();
					}
				}
				return obj + "." + e.s;
			}
			case Expr::OPTCHAIN: {
				if (!is_pure(e.kids[0])) {
					// a call()?.b: GDScript has no optional chaining and the base
					// can't be evaluated twice, so it is read as a plain access.
					return emit(e.kids[1]);
				}
				const String chain = emit(e.kids[1]);
				return "(" + chain + " if " + emit(e.kids[0]) + " else null)";
			}
			case Expr::LAMBDA: {
				c.scopes.push_back(HashMap<String, String>());
				String sig = "func(";
				for (uint32_t i = 0; i < e.params.size(); i++) {
					sig += (i ? ", " : "") + c.declare(e.params[i]) + " = null";
				}
				sig += "):";
				String res;
				const Expr *body = e.block ? nullptr : &n(e.kids[0]);
				const bool value_body = body && body->kind != Expr::ASSIGN && body->kind != Expr::POSTFIX && body->kind != Expr::PREFIX && ((body->kind != Expr::CALL && body->kind != Expr::OPTCHAIN) || value_lambdas.has(id));
				if (value_body) {
					res = sig + " return " + emit(e.kids[0]);
				} else if (c.lambda_body && c.translator) {
					// Statement body: a multi-line lambda, closed on the statement's
					// indentation so the call's remaining arguments can follow.
					bool body_ok = true;
					const int d = c.depth;
					const String text = c.lambda_body(c.translator, e.from, e.to, e.block, d, body_ok);
					if (!body_ok) {
						ok = false;
					}
					String ind;
					for (int i = 0; i < d; i++) {
						ind += "\t";
					}
					res = sig + "\n" + text + ind;
				} else {
					ok = false;
				}
				c.scopes.remove_at(c.scopes.size() - 1);
				return res;
			}
			case Expr::INDEX:
				return emit(e.kids[0]) + "[" + emit(e.kids[1]) + "]";
			case Expr::CALL:
				return emit_call(id);
			case Expr::UNARY: {
				const String v = emit(e.kids[0]);
				if (e.s == "await") {
					return "await " + v;
				}
				if (e.s == "!") {
					return "not (" + v + ")";
				}
				if (e.s == "~") {
					return "~" + v;
				}
				return e.s + v;
			}
			case Expr::TERNARY:
				return "(" + emit(e.kids[1]) + " if " + emit(e.kids[0]) + " else " + emit(e.kids[2]) + ")";
			case Expr::BINARY: {
				String op = e.s;
				if (op == "===") {
					op = "==";
				} else if (op == "!==") {
					op = "!=";
				} else if (op == "&&") {
					op = "and";
				} else if (op == "||") {
					op = "or";
				} else if (op == "**") {
					return "pow(" + emit(e.kids[0]) + ", " + emit(e.kids[1]) + ")";
				} else if (op == "??") {
					if (is_pure(e.kids[0])) {
						const String l = emit(e.kids[0]);
						return "(" + l + " if " + l + " != null else " + emit(e.kids[1]) + ")";
					}
					return "CC.coalesce(" + emit(e.kids[0]) + ", " + emit(e.kids[1]) + ")";
				} else if (op == "in") {
					return "(" + emit(e.kids[0]) + " in " + emit(e.kids[1]) + ")";
				} else if (op == "instanceof" || op == ">>>") {
					return fail();
				}
				if (op == "%" && !(n(e.kids[0]).kind == Expr::NUM && n(e.kids[1]).kind == Expr::NUM && n(e.kids[0]).s.is_valid_int() && n(e.kids[1]).s.is_valid_int())) {
					return "CC.mod(" + emit(e.kids[0]) + ", " + emit(e.kids[1]) + ")"; // JS % works on floats.
				}
				if (op == "|" || op == "&" || op == "^" || op == "<<" || op == ">>") {
					// JS bitwise operators work on any number (as 32-bit integers).
					auto as_int = [&](int k) { return (n(k).kind == Expr::NUM && n(k).s.is_valid_int()) ? emit(k) : "int(" + emit(k) + ")"; };
					return "(" + as_int(e.kids[0]) + " " + op + " " + as_int(e.kids[1]) + ")";
				}
				if (op == "+" && (type_of(e.kids[0]) == "string" || type_of(e.kids[1]) == "string")) {
					// String concatenation: GDScript needs both sides as strings.
					auto as_str = [&](int k) { return type_of(k) == "string" ? emit(k) : "str(" + emit(k) + ")"; };
					return "(" + as_str(e.kids[0]) + " + " + as_str(e.kids[1]) + ")";
				}
				return "(" + emit(e.kids[0]) + " " + op + " " + emit(e.kids[1]) + ")";
			}
			default:
				return fail(); // Assignments/increments inside expressions, literals...
		}
	}
};

// ---------------------------------------------------------------------------
// Statements
// ---------------------------------------------------------------------------

bool _continues_expression(const String &p_tok) {
	static const char *ops[] = { "+", "-", "*", "/", "%", "=", "==", "===", "!=", "!==", "<", ">", "<=", ">=", "&&", "||", "??", "?", ":", ",", ".", "(", "[", "{", "+=", "-=", "*=", "/=", "&", "|", "^", "=>", nullptr };
	for (int i = 0; ops[i]; i++) {
		if (p_tok == ops[i]) {
			return true;
		}
	}
	return false;
}

struct Translator {
	const String &src;
	const Toks &t;
	Ctx &c;
	CocosScript::Stats &stats;
	String out;
	int code_lines = 0; // Executable lines emitted (to know when "pass" is needed).

	Translator(const String &p_src, const Toks &p_t, Ctx &p_c, CocosScript::Stats &p_stats) :
			src(p_src), t(p_t), c(p_c), stats(p_stats) {}

	static String indent(int d) {
		String s;
		for (int i = 0; i < d; i++) {
			s += "\t";
		}
		return s;
	}

	void line(int d, const String &p_code) {
		out += indent(d) + p_code + "\n";
		code_lines++;
	}

	void todo(int d, int from, int to) {
		// The original TypeScript, one comment line per source line.
		if (from >= to) {
			return;
		}
		const String text = src.substr(t[from].start, t[to - 1].end - t[from].start);
		const Vector<String> lines = text.split("\n");
		for (int i = 0; i < lines.size(); i++) {
			const String l = lines[i].strip_edges();
			if (!l.is_empty()) {
				out += indent(d) + "# TODO(cocos): " + l + "\n";
			}
		}
	}

	int match_close(int i, int end) const {
		// t[i] is an opening bracket; returns the index of its partner.
		const String open = t[i].s;
		const String close = open == "(" ? ")" : (open == "[" ? "]" : "}");
		int depth = 0;
		for (int j = i; j < end; j++) {
			if (t[j].type != Tok::PUNCT) {
				continue;
			}
			if (t[j].s == "(" || t[j].s == "[" || t[j].s == "{") {
				depth++;
			} else if (t[j].s == ")" || t[j].s == "]" || t[j].s == "}") {
				depth--;
				if (depth == 0) {
					return t[j].s == close ? j : -1;
				}
			}
		}
		return -1;
	}

	// End (exclusive) of a simple statement starting at i; r_next is where the
	// following statement starts (after a ';' if there is one).
	int simple_end(int i, int end, int &r_next) const {
		int depth = 0;
		for (int j = i; j < end; j++) {
			const Tok &k = t[j];
			// Automatic semicolon insertion at a line break (checked before the
			// token is consumed, and never on a closing bracket).
			if (depth == 0 && j > i && t[j].line > t[j - 1].line && !_continues_expression(t[j - 1].s) && !(k.type == Tok::PUNCT && (_continues_expression(k.s) || k.s == ")" || k.s == "]" || k.s == "}") && k.s != "(" && k.s != "[")) {
				r_next = j;
				return j;
			}
			if (k.type == Tok::PUNCT) {
				if (k.s == "(" || k.s == "[" || k.s == "{") {
					depth++;
				} else if (k.s == ")" || k.s == "]" || k.s == "}") {
					if (depth == 0) {
						r_next = j;
						return j;
					}
					depth--;
				} else if (k.s == ";" && depth == 0) {
					r_next = j + 1;
					return j;
				}
			}
		}
		r_next = end;
		return end;
	}

	// End (exclusive) of any statement at i, without translating it.
	int statement_end(int i, int end, int p_nesting = 0) const {
		if (i >= end || p_nesting > MAX_STATEMENT_DEPTH * 10) {
			return end;
		}
		p_nesting++;
		const Tok &k = t[i];
		if (k.type == Tok::PUNCT && k.s == "{") {
			const int m = match_close(i, end);
			return m < 0 ? end : m + 1;
		}
		if (k.type == Tok::IDENT && (k.s == "if" || k.s == "for" || k.s == "while" || k.s == "switch" || k.s == "catch")) {
			int j = i + 1;
			if (j < end && t[j].s == "(") {
				const int m = match_close(j, end);
				j = m < 0 ? end : m + 1;
			}
			if (k.s == "switch") {
				return statement_end(j, end, p_nesting);
			}
			j = statement_end(j, end, p_nesting);
			if (k.s == "if" && j < end && t[j].s == "else") {
				return statement_end(j + 1, end, p_nesting);
			}
			return j;
		}
		if (k.type == Tok::IDENT && (k.s == "do" || k.s == "try" || k.s == "else" || k.s == "finally")) {
			int j = statement_end(i + 1, end, p_nesting);
			if (k.s == "do" && j < end && t[j].s == "while") {
				int next;
				simple_end(j, end, next);
				return next;
			}
			if (k.s == "try") {
				while (j < end && (t[j].s == "catch" || t[j].s == "finally")) {
					j = statement_end(j, end, p_nesting);
				}
			}
			return j;
		}
		if (k.type == Tok::IDENT && k.s == "function") {
			int j = i;
			while (j < end && t[j].s != "{") {
				j++;
			}
			const int m = j < end ? match_close(j, end) : -1;
			return m < 0 ? end : m + 1;
		}
		int next;
		simple_end(i, end, next);
		return next;
	}

	// Body of an arrow function, as GDScript lines at p_depth + 1.
	static String lambda_thunk(void *p_self, int p_from, int p_to, bool p_block, int p_depth, bool &r_ok) {
		Translator *self = static_cast<Translator *>(p_self);
		Translator sub(self->src, self->t, self->c, self->stats);
		void *prev = self->c.translator;
		const int prev_depth = self->c.depth;
		self->c.translator = &sub;
		if (p_block) {
			sub.block(p_from, p_to, p_depth + 1);
		} else {
			self->c.depth = p_depth + 1;
			if (!sub.expression_statement(p_from, p_to, p_depth + 1)) {
				r_ok = false;
			}
		}
		if (sub.code_lines == 0) {
			sub.line(p_depth + 1, "pass");
		}
		self->c.translator = prev;
		self->c.depth = prev_depth;
		return sub.out;
	}

	static bool template_thunk(void *p_self, const String &p_code, Ctx &r_ctx, String &r_out) {
		Translator *self = static_cast<Translator *>(p_self);
		const Toks toks = _tokenize(p_code);
		CocosScript::Stats unused;
		Translator sub(p_code, toks, r_ctx, self ? self->stats : unused);
		void *prev = r_ctx.translator;
		r_ctx.translator = self ? &sub : nullptr;
		const bool ok = sub.expr(0, toks.size() - 1, r_out);
		r_ctx.translator = prev;
		return ok;
	}

	bool expr(int from, int to, String &r_code) {
		Parser p(t, from, to);
		const int root = p.expression();
		if (p.failed || p.pos != to) {
			return false;
		}
		Emitter e(p, c);
		r_code = e.emit(root);
		return e.ok;
	}

	// Set by lvalue() for targets assigned through a pattern ("%v" = value).
	String set_pattern;

	// Assignable target: a local, a member, an element or a property.
	bool lvalue(Parser &p, int id, String &r_code, String &r_setter, String &r_setter_obj) {
		const Expr &e = p.nodes[id];
		Emitter em(p, c);
		set_pattern = String();
		if (e.kind == Expr::OPTCHAIN) {
			return lvalue(p, e.kids[1], r_code, r_setter, r_setter_obj); // a?.b = v
		}
		if (e.kind == Expr::MEMBER) {
			const int recv = e.kids[0];
			if (e.s == "enabledContactListener") {
				set_pattern = em.emit(recv) + ".contact_monitor = %v";
				return em.ok;
			}
			if (e.s == "currentTime" && p.nodes[recv].kind != Expr::THIS) {
				set_pattern = "CC.set_current_time(" + em.emit(recv) + ", %v)";
				return em.ok;
			}
			if (p.nodes[recv].kind == Expr::THIS && e.s == "enabled" && !c.members.has("enabled")) {
				set_pattern = "set_process(%v)";
				return true;
			}
			if (const ComponentProp *cp = _component_prop(em.type_of(recv), e.s); cp && cp->set[0]) {
				const String obj = em.emit(recv);
				set_pattern = String(cp->set).replace("%s", obj);
				r_code = String(cp->get).replace("%s", obj);
				return em.ok;
			}
			if ((em.type_of(recv) == "Graphics" || em.type_of(recv) == "GraphicsComponent") && p.nodes[recv].kind != Expr::THIS) {
				const String g = "CC.graphics(" + em.emit(recv) + ")." + e.s;
				set_pattern = g + " = %v";
				r_code = g;
				return em.ok;
			}
			if (e.s == "worldRotation" || (em.is_this_node(recv) && e.s == "rotation")) {
				set_pattern = String(e.s == "worldRotation" ? "CC.set_world_rotation(" : "CC.set_rotation(") + (em.is_this_node(recv) ? String("node") : em.emit(recv)) + ", %v)";
				return em.ok;
			}
		}
		if (e.kind == Expr::MEMBER) {
			const int recv = e.kids[0];
			const bool node_recv = em.is_this_node(recv);
			const String setters[][2] = { { "position", "CC.set_position" }, { "scale", "CC.set_scale" }, { "eulerAngles", "CC.set_euler" }, { "angle", "CC.set_angle" }, { "worldPosition", "CC.set_world_position" }, { "parent", "CC.set_parent" }, { "color", "CC.set_color" }, { "enabled", "CC.set_enabled" }, { "material", "CC.set_material" }, { "sharedMaterial", "CC.set_material" }, { "customMaterial", "CC.set_material" }, { "materials", "CC.set_materials" }, { "sharedMaterials", "CC.set_materials" }, { "isChecked", "CC.set_checked" }, { "allowSleep", "CC.set_allow_sleep" }, { "grayscale", "CC.set_grayscale" }, { "priority", "CC.set_priority" }, { "texture", "CC.set_texture" }, { "progress", "CC.set_progress" }, { "useCCD", "CC.set_ccd" }, { "targetTexture", "CC.set_target_texture" }, { "name", "CC.set_node_name" }, { "spriteFrame", "CC.set_texture" }, { "anchorX", "CC.set_anchor_x" }, { "anchorY", "CC.set_anchor_y" }, { "type", "CC.set_type" }, { "rotation", "CC.set_rotation" } };
			for (const auto &st : setters) {
				if (e.s == st[0] && p.nodes[recv].kind != Expr::THIS) {
					r_setter = st[1];
					r_setter_obj = node_recv ? String("node") : em.emit(recv);
					return em.ok;
				}
			}
		}
		if (e.kind != Expr::IDENT && e.kind != Expr::MEMBER && e.kind != Expr::INDEX) {
			return false;
		}
		r_code = em.emit(id);
		if (!em.ok) {
			return false;
		}
		// Values returned by the helpers (positions, scales...) are copies.
		if (r_code.begins_with("CC.get_") && !r_code.begins_with("CC.get_component") && !r_code.begins_with("CC.get_scene")) {
			return false;
		}
		// x/y/z of a computed vector would change a temporary.
		if (e.kind == Expr::MEMBER && e.s.length() == 1 && String("xyzwrgba").contains(e.s)) {
			const String recv_code = em.emit(e.kids[0]);
			if (recv_code.contains("(")) {
				return false;
			}
		}
		return !r_code.ends_with(")") || e.kind == Expr::INDEX;
	}

	// "lhs op= rhs" (rhs may itself be an assignment: a = b = v).
	bool assign_statement(Parser &p, int id, int d) {
		const Expr &e = p.nodes[id];
		Emitter em(p, c);
		if (e.s == "=" && p.nodes[e.kids[0]].kind == Expr::MEMBER && p.nodes[e.kids[0]].s == "length") {
			// arr.length = 0 / n
			const String obj = em.emit(p.nodes[e.kids[0]].kids[0]);
			const Expr &v = p.nodes[e.kids[1]];
			const String code = (v.kind == Expr::NUM && v.s == "0") ? obj + ".clear()" : obj + ".resize(" + em.emit(e.kids[1]) + ")";
			if (!em.ok) {
				return false;
			}
			line(d, code);
			return true;
		}
		const int rhs_id = e.kids[1];
		String rhs;
		if (p.nodes[rhs_id].kind == Expr::ASSIGN) {
			if (e.s != "=" || p.nodes[rhs_id].s != "=" || !assign_statement(p, rhs_id, d)) {
				return false;
			}
			rhs = em.emit(p.nodes[rhs_id].kids[0]); // Read back what was assigned.
		} else {
			rhs = em.emit(rhs_id);
		}
		String lhs, setter, setter_obj;
		if (!em.ok || !lvalue(p, e.kids[0], lhs, setter, setter_obj)) {
			return false;
		}
		if (!set_pattern.is_empty()) {
			const String pattern = set_pattern;
			if (e.s == "=") {
				line(d, pattern.replace("%v", rhs));
				return true;
			}
			if (lhs.is_empty()) {
				return false;
			}
			// a.b += v through a setter: set(get op v).
			line(d, pattern.replace("%v", "(" + lhs + " " + e.s.substr(0, e.s.length() - 1) + " " + rhs + ")"));
			return true;
		}
		if (!setter.is_empty()) {
			if (e.s != "=") {
				// a.angle += v: set(a, get(a) + v), if there is a getter.
				const String getter = setter.replace("CC.set_", "CC.get_") + "(";
				const String value = em.emit(e.kids[0]);
				if ((e.s != "+=" && e.s != "-=" && e.s != "*=" && e.s != "/=") || !em.ok || !em.is_pure(p.nodes[e.kids[0]].kids[0]) || !value.begins_with(getter)) {
					return false;
				}
				rhs = value + " " + e.s.substr(0, 1) + " (" + rhs + ")";
			}
			line(d, setter + "(" + setter_obj + ", " + rhs + ")");
			return true;
		}
		if (e.s == "%=") {
			line(d, lhs + " = CC.mod(" + lhs + ", " + rhs + ")");
			return true;
		}
		if (e.s == "|=" || e.s == "&=" || e.s == "^=" || e.s == "<<=" || e.s == ">>=") {
			// JS bitwise operators work on any number (as 32-bit integers).
			line(d, lhs + " = int(" + lhs + ") " + e.s.substr(0, e.s.length() - 1) + " int(" + rhs + ")");
			return true;
		}
		line(d, lhs + " " + e.s + " " + rhs);
		return true;
	}

	bool expression_statement(int from, int to, int d) {
		Parser p(t, from, to);
		const int root = p.expression();
		if (p.failed || p.pos != to) {
			return false;
		}
		const Expr &e = p.nodes[root];
		Emitter em(p, c);
		if (e.kind == Expr::OPTCHAIN && p.nodes[e.kids[1]].kind == Expr::ASSIGN) {
			return false;
		}
		if (e.kind == Expr::OPTCHAIN && !em.is_pure(e.kids[0]) && p.nodes[e.kids[1]].kind == Expr::CALL) {
			const String code = em.emit(root); // Plain call (see Emitter OPTCHAIN).
			if (!em.ok) {
				return false;
			}
			line(d, code);
			return true;
		}
		if (e.kind == Expr::OPTCHAIN) {
			// a?.b(): "if a:" then the call.
			if (!em.is_pure(e.kids[0]) || p.nodes[e.kids[1]].kind != Expr::CALL) {
				return false;
			}
			const String base = em.emit(e.kids[0]);
			const int prev_depth = c.depth;
			c.depth = d + 1;
			const String code = em.emit(e.kids[1]);
			c.depth = prev_depth;
			if (!em.ok) {
				return false;
			}
			line(d, "if " + base + ":");
			line(d + 1, code);
			return true;
		}
		if (e.kind == Expr::ASSIGN && e.s == "=") {
			// anim.getState('clip').speed = v
			const Expr &l = p.nodes[e.kids[0]];
			if (l.kind == Expr::MEMBER && l.s == "speed" && p.nodes[l.kids[0]].kind == Expr::CALL) {
				const Expr &call = p.nodes[l.kids[0]];
				const Expr &callee = p.nodes[call.kids[0]];
				if (callee.kind == Expr::MEMBER && callee.s == "getState" && call.kids.size() == 2) {
					const String code = "CC.set_clip_speed(" + em.emit(callee.kids[0]) + ", " + em.emit(call.kids[1]) + ", " + em.emit(e.kids[1]) + ")";
					if (!em.ok) {
						return false;
					}
					line(d, code);
					return true;
				}
			}
		}
		if (e.kind == Expr::ASSIGN) {
			return assign_statement(p, root, d);
		}
		if (e.kind == Expr::UNARY && e.s == "await") {
			const String code = em.emit(root);
			if (!em.ok) {
				return false;
			}
			line(d, code);
			return true;
		}
		if (e.kind == Expr::POSTFIX || e.kind == Expr::PREFIX) {
			String lhs, setter, setter_obj;
			if (!lvalue(p, e.kids[0], lhs, setter, setter_obj) || !setter.is_empty() || !set_pattern.is_empty()) {
				return false;
			}
			line(d, lhs + (e.s == "++" ? " += 1" : " -= 1"));
			return true;
		}
		if (e.kind == Expr::CALL) {
			const Expr &callee = p.nodes[e.kids[0]];
			const int argc = e.kids.size() - 1;
			if (callee.kind == Expr::MEMBER) {
				const Expr &r = p.nodes[callee.kids[0]];
				// Vec3.add(out, a, b) and friends write into their first argument.
				if (r.kind == Expr::IDENT && (r.s == "Vec3" || r.s == "Vec2" || r.s == "Vec4" || r.s == "Mat4" || r.s == "Quat") && em.global(r.s) && argc >= 1 && callee.s != "toArray") {
					String out_code, s1, s2;
					if (!lvalue(p, e.kids[1], out_code, s1, s2) || !s1.is_empty() || !set_pattern.is_empty()) {
						return false;
					}
					const String value = em.out_value(r.s, callee.s, e);
					if (value.is_empty() || !em.ok) {
						return false;
					}
					line(d, out_code + " = " + value);
					return true;
				}
				// node.getPosition(out), body.getLinearVelocity(out)...
				static const char *getters[][2] = { { "getPosition", "get_position" }, { "getScale", "get_scale" }, { "getWorldPosition", "get_world_position" }, { "getRotation", "get_rotation" }, { "getWorldRotation", "get_world_rotation" }, { "getWorldScale", "get_world_scale" }, { "getLinearVelocity", "get_linear_velocity" }, { "getAngularVelocity", "get_angular_velocity" }, { "getWorldMatrix", "world_matrix" } };
				for (const auto &g : getters) {
					if (callee.s == g[0] && argc == 1) {
						String out_code, s1, s2;
						if (!lvalue(p, e.kids[1], out_code, s1, s2) || !s1.is_empty() || !set_pattern.is_empty()) {
							return false;
						}
						const String obj = em.is_this_node(callee.kids[0]) ? String("node") : em.emit(callee.kids[0]);
						if (!em.ok) {
							return false;
						}
						line(d, out_code + " = CC." + g[1] + "(" + obj + ")");
						return true;
					}
				}
				// camera.worldToScreen(p, out), camera.convertToUINode(p, ui, out).
				if (((callee.s == "worldToScreen" || callee.s == "screenToWorld") && argc == 2) || (callee.s == "convertToUINode" && argc == 3)) {
					String out_code, s1, s2;
					if (!lvalue(p, e.kids[argc], out_code, s1, s2) || !s1.is_empty() || !set_pattern.is_empty()) {
						return false;
					}
					const String obj = em.emit(callee.kids[0]);
					String a;
					for (int k = 1; k < argc; k++) {
						a += ", " + em.emit(e.kids[k]);
					}
					if (!em.ok) {
						return false;
					}
					const char *fn = callee.s == "worldToScreen" ? "CC.world_to_screen(" : (callee.s == "screenToWorld" ? "CC.screen_to_world(" : "CC.convert_to_ui_node(");
					line(d, out_code + " = " + fn + obj + a + ")");
					return true;
				}
				// In-place vector methods.
				const String m = callee.s;
				if ((m == "set" || m == "normalize" || m == "add" || m == "subtract" || m == "multiplyScalar") && r.kind != Expr::THIS && !em.type_of(callee.kids[0]).begins_with("Map")) {
					String target, s1, s2;
					if (lvalue(p, callee.kids[0], target, s1, s2) && s1.is_empty() && set_pattern.is_empty()) {
						String rhs;
						if (m == "set" && argc == 1) {
							rhs = em.emit(e.kids[1]);
						} else if (m == "set" && (argc == 2 || argc == 3)) {
							rhs = String(argc == 3 ? "Vector3(" : "Vector2(") + em.args(p.nodes[root]) + ")";
						} else if (m == "normalize" && argc == 0) {
							rhs = target + ".normalized()";
						} else if (m == "add" && argc == 1) {
							line(d, target + " += " + em.emit(e.kids[1]));
							return em.ok;
						} else if (m == "subtract" && argc == 1) {
							line(d, target + " -= " + em.emit(e.kids[1]));
							return em.ok;
						} else if (m == "multiplyScalar" && argc == 1) {
							line(d, target + " *= " + em.emit(e.kids[1]));
							return em.ok;
						} else {
							return false;
						}
						if (!em.ok) {
							return false;
						}
						line(d, target + " = " + rhs);
						return true;
					}
				}
			}
			const String code = em.emit(root);
			if (!em.ok) {
				return false;
			}
			line(d, code);
			return true;
		}
		return false; // A bare value is not a useful statement.
	}

	// Translates the statement at i; returns the index after it.
	int statement(int i, int end, int d) {
		if (i >= end) {
			return end;
		}
		if (c.nesting >= MAX_STATEMENT_DEPTH) {
			const int skipped = statement_end(i, end);
			stats.statements++;
			todo(d, i, skipped);
			return skipped;
		}
		const int prev_depth = c.depth;
		c.depth = d;
		c.nesting++;
		const int next = statement_at_depth(i, end, d);
		c.nesting--;
		c.depth = prev_depth;
		return next;
	}

	int statement_at_depth(int i, int end, int d) {
		const Tok &k = t[i];
		const int stmt_end = statement_end(i, end);
		stats.statements++;
		const int before = out.length();
		const int before_lines = code_lines;
		fail_reason = String();
		auto give_up = [&]() {
			out = out.substr(0, before);
			code_lines = before_lines;
			const int at = out.length();
			todo(d, i, stmt_end);
			static const bool debug = OS::get_singleton()->has_environment("COCOS_TS_DEBUG");
			if (debug) {
				const int eol = out.find("\n", at);
				if (eol > 0) {
					out = out.insert(eol, "  [why: " + (fail_reason.is_empty() ? String("statement ") + t[i].s : fail_reason) + "]");
				}
			}
			return stmt_end;
		};

		if (k.type == Tok::PUNCT && k.s == ";") {
			stats.statements--;
			return i + 1;
		}
		if (k.type == Tok::PUNCT && k.s == "{") {
			stats.statements--;
			const int m = match_close(i, end);
			c.scopes.push_back(HashMap<String, String>());
			block(i + 1, m < 0 ? end : m, d);
			c.scopes.remove_at(c.scopes.size() - 1);
			return m < 0 ? end : m + 1;
		}
		if (k.type == Tok::IDENT && k.s == "if") {
			if (t[i + 1].s != "(") {
				return give_up();
			}
			const int close = match_close(i + 1, end);
			String cond;
			if (close < 0 || !expr(i + 2, close, cond)) {
				return give_up();
			}
			line(d, "if " + cond + ":");
			int j = body(close + 1, end, d + 1);
			while (j < end && t[j].s == "else") {
				if (t[j + 1].s == "if" && t[j + 2].s == "(") {
					const int c2 = match_close(j + 2, end);
					String cond2;
					if (c2 < 0 || !expr(j + 3, c2, cond2)) {
						return give_up();
					}
					line(d, "elif " + cond2 + ":");
					j = body(c2 + 1, end, d + 1);
				} else {
					line(d, "else:");
					j = body(j + 1, end, d + 1);
				}
			}
			stats.translated++;
			return j;
		}
		if (k.type == Tok::IDENT && k.s == "while") {
			const int close = t[i + 1].s == "(" ? match_close(i + 1, end) : -1;
			String cond;
			if (close < 0 || !expr(i + 2, close, cond)) {
				return give_up();
			}
			line(d, "while " + cond + ":");
			const int j = body(close + 1, end, d + 1);
			stats.translated++;
			return j;
		}
		if (k.type == Tok::IDENT && k.s == "for") {
			const int close = t[i + 1].s == "(" ? match_close(i + 1, end) : -1;
			if (close < 0) {
				return give_up();
			}
			int h = i + 2;
			if (t[h].s == "let" || t[h].s == "const" || t[h].s == "var") {
				h++;
			}
			if (t[h].type == Tok::IDENT && t[h + 1].s == "in") {
				// for-in yields keys (indices for arrays); CC.keys gives the same.
				String iter;
				if (!expr(h + 2, close, iter)) {
					return give_up();
				}
				c.scopes.push_back(HashMap<String, String>());
				const String var = c.declare(t[h].s);
				line(d, "for " + var + " in CC.keys(" + iter + "):");
				const int j = body(close + 1, end, d + 1);
				c.scopes.remove_at(c.scopes.size() - 1);
				stats.translated++;
				return j;
			}
			if (t[h].type == Tok::IDENT && t[h + 1].s == "of") {
				String iter;
				if (!expr(h + 2, close, iter)) {
					return give_up();
				}
				c.scopes.push_back(HashMap<String, String>());
				const String var = c.declare(t[h].s);
				line(d, "for " + var + " in " + iter + ":");
				const int j = body(close + 1, end, d + 1);
				c.scopes.remove_at(c.scopes.size() - 1);
				stats.translated++;
				return j;
			}
			// for (let i = A; i <|<=|>|>= B; i++ / i-- / i += S)
			if (t[h].type == Tok::IDENT && t[h + 1].s == "=") {
				const String var_ts = t[h].s;
				int semi1 = h + 2;
				while (semi1 < close && t[semi1].s != ";") {
					semi1++;
				}
				int semi2 = semi1 + 1;
				while (semi2 < close && t[semi2].s != ";") {
					semi2++;
				}
				if (semi1 >= close || semi2 >= close || t[semi1 + 1].s != var_ts) {
					return give_up();
				}
				const String cmp = t[semi1 + 2].s;
				String from, to, step = "1";
				if (!expr(h + 2, semi1, from) || !expr(semi1 + 3, semi2, to)) {
					return give_up();
				}
				const int u = semi2 + 1;
				if (t[u].s == var_ts && (t[u + 1].s == "++" || t[u + 1].s == "--") && u + 2 == close) {
					step = t[u + 1].s == "++" ? "1" : "-1";
				} else if ((t[u].s == "++" || t[u].s == "--") && t[u + 1].s == var_ts && u + 2 == close) {
					step = t[u].s == "++" ? "1" : "-1";
				} else if (t[u].s == var_ts && (t[u + 1].s == "+=" || t[u + 1].s == "-=")) {
					String sv;
					if (!expr(u + 2, close, sv)) {
						return give_up();
					}
					step = t[u + 1].s == "+=" ? sv : "-(" + sv + ")";
				} else {
					return give_up();
				}
				String limit;
				if (cmp == "<" && step != "-1") {
					limit = to;
				} else if (cmp == "<=" && step != "-1") {
					limit = "(" + to + ") + 1";
				} else if (cmp == ">" && step == "-1") {
					limit = to;
				} else if (cmp == ">=" && step == "-1") {
					limit = "(" + to + ") - 1";
				} else {
					return give_up();
				}
				c.scopes.push_back(HashMap<String, String>());
				const String var = c.declare(var_ts);
				line(d, "for " + var + " in range(" + from + ", " + limit + (step == "1" ? String() : ", " + step) + "):");
				const int j = body(close + 1, end, d + 1);
				c.scopes.remove_at(c.scopes.size() - 1);
				stats.translated++;
				return j;
			}
			return give_up();
		}
		if (k.type == Tok::IDENT && k.s == "switch") {
			const int close = t[i + 1].s == "(" ? match_close(i + 1, end) : -1;
			String subject;
			if (close < 0 || !expr(i + 2, close, subject) || t[close + 1].s != "{") {
				return give_up();
			}
			const int bclose = match_close(close + 1, end);
			if (bclose < 0) {
				return give_up();
			}
			line(d, "match " + subject + ":");
			int j = close + 2;
			while (j < bclose) {
				String pattern;
				if (t[j].s == "case") {
					int colon = j + 1;
					while (colon < bclose && t[colon].s != ":") {
						colon++;
					}
					if (!expr(j + 1, colon, pattern)) {
						return give_up();
					}
					j = colon + 1;
				} else if (t[j].s == "default" && t[j + 1].s == ":") {
					pattern = "_";
					j += 2;
				} else {
					return give_up();
				}
				// Case body up to the next case/default; must end with break/return.
				int body_end = j;
				int depth = 0;
				while (body_end < bclose) {
					const String &s = t[body_end].s;
					if (s == "{" || s == "(" || s == "[") {
						depth++;
					} else if (s == "}" || s == ")" || s == "]") {
						depth--;
					} else if (depth == 0 && (s == "case" || s == "default") && t[body_end].type == Tok::IDENT) {
						break;
					}
					body_end++;
				}
				int last = body_end - 1;
				while (last > j && t[last].s == ";") {
					last--;
				}
				const bool ends_ok = pattern == "_" || (last >= j && (t[last].s == "break" || t[last - 1].s == "return" || t[last].s == "return" || (last > j && t[last - 1].s == "break")));
				if (!ends_ok && body_end > j) {
					return give_up(); // Fall-through between cases.
				}
				line(d + 1, pattern + ":");
				const int lines_before = code_lines;
				int k2 = j;
				while (k2 < body_end) {
					if (t[k2].s == "break" && t[k2].type == Tok::IDENT) {
						k2++;
						if (k2 < body_end && t[k2].s == ";") {
							k2++;
						}
						continue;
					}
					const int k3 = statement(k2, body_end, d + 2);
					k2 = k3 > k2 ? k3 : k2 + 1;
				}
				if (code_lines == lines_before) {
					line(d + 2, "pass");
				}
				j = body_end;
			}
			stats.translated++;
			return bclose + 1;
		}
		if (k.type == Tok::IDENT && (k.s == "let" || k.s == "const" || k.s == "var")) {
			int next;
			const int se = simple_end(i, end, next);
			// let a (: T)? (= e)? (, b ...)*
			int j = i + 1;
			LocalVector<String> lines_out;
			LocalVector<String> declared_ts;
			LocalVector<String> types_out;
			while (j < se) {
				if (t[j].type != Tok::IDENT) {
					return give_up(); // Destructuring.
				}
				const String name_ts = t[j].s;
				String ts_type;
				j++;
				if (j < se && t[j].s == ":") {
					// Skip the type annotation (kept as a hint for property mapping).
					int depth = 0;
					j++;
					const int type_from = j;
					while (j < se && !(depth == 0 && (t[j].s == "=" || t[j].s == ","))) {
						if (t[j].s == "<" || t[j].s == "(" || t[j].s == "[" || t[j].s == "{") {
							depth++;
						} else if (t[j].s == ">" || t[j].s == ")" || t[j].s == "]" || t[j].s == "}") {
							depth--;
						}
						j++;
					}
					if (j > type_from) {
						ts_type = _simple_type(src.substr(t[type_from].start, t[j - 1].end - t[type_from].start));
					}
				}
				String init;
				if (j < se && t[j].s == "=") {
					int depth = 0;
					int k2 = j + 1;
					while (k2 < se && !(depth == 0 && t[k2].s == ",")) {
						if (t[k2].s == "(" || t[k2].s == "[" || t[k2].s == "{") {
							depth++;
						} else if (t[k2].s == ")" || t[k2].s == "]" || t[k2].s == "}") {
							depth--;
						}
						k2++;
					}
					Parser ip(t, j + 1, k2);
					const int iroot = ip.expression();
					if (ip.failed || ip.pos != k2) {
						return give_up();
					}
					Emitter iem(ip, c);
					if (ip.nodes[iroot].kind == Expr::ASSIGN) {
						// const a = b.c = v: assign first, then read it back.
						if (ip.nodes[iroot].s != "=" || !assign_statement(ip, iroot, d)) {
							return give_up();
						}
						init = iem.emit(ip.nodes[iroot].kids[0]);
					} else {
						init = iem.emit(iroot);
						if (ts_type.is_empty()) {
							ts_type = iem.type_of(iroot);
						}
					}
					if (!iem.ok) {
						return give_up();
					}
					j = k2;
				}
				declared_ts.push_back(name_ts);
				lines_out.push_back(init);
				types_out.push_back(ts_type);
				if (j < se && t[j].s == ",") {
					j++;
				}
			}
			for (uint32_t q = 0; q < declared_ts.size(); q++) {
				const String g = c.declare(declared_ts[q]);
				if (!types_out[q].is_empty()) {
					c.local_types[g] = types_out[q];
				} else {
					c.local_types.erase(g);
				}
				line(d, "var " + g + (lines_out[q].is_empty() ? String() : " = " + lines_out[q]));
			}
			stats.translated++;
			return next;
		}
		if (k.type == Tok::IDENT && (k.s == "return" || k.s == "break" || k.s == "continue")) {
			int next;
			const int se = simple_end(i, end, next);
			if (k.s != "return" || se == i + 1) {
				line(d, k.s == "return" ? String("return") : k.s);
				stats.translated++;
				return next;
			}
			String v;
			if (!expr(i + 1, se, v)) {
				return give_up();
			}
			line(d, "return " + v);
			stats.translated++;
			return next;
		}
		if (k.type == Tok::IDENT && k.s == "try" && i + 1 < end && t[i + 1].s == "{") {
			// GDScript has no exceptions: the try body runs as is, a finally body
			// follows it, and the catch body is kept as comments.
			const int m = match_close(i + 1, end);
			if (m < 0) {
				return give_up();
			}
			c.scopes.push_back(HashMap<String, String>());
			block(i + 2, m, d);
			c.scopes.remove_at(c.scopes.size() - 1);
			int j = m + 1;
			while (j < end && (t[j].s == "catch" || t[j].s == "finally")) {
				const bool is_catch = t[j].s == "catch";
				int b = j + 1;
				if (b < end && t[b].s == "(") {
					const int pc = match_close(b, end);
					b = pc < 0 ? end : pc + 1;
				}
				if (b >= end || t[b].s != "{") {
					break;
				}
				const int bm = match_close(b, end);
				if (bm < 0) {
					break;
				}
				if (is_catch) {
					out += indent(d) + "# TODO(cocos): catch (GDScript has no exceptions):\n";
					todo(d, b + 1, bm);
				} else {
					c.scopes.push_back(HashMap<String, String>());
					block(b + 1, bm, d);
					c.scopes.remove_at(c.scopes.size() - 1);
				}
				j = bm + 1;
			}
			stats.translated++;
			return j;
		}
		if (k.type == Tok::IDENT && k.s == "do" && i + 1 < end && t[i + 1].s == "{") {
			// do { body } while (cond) -> while true: body; if not cond: break
			const int m = match_close(i + 1, end);
			if (m < 0 || m + 2 >= end || t[m + 1].s != "while" || t[m + 2].s != "(") {
				return give_up();
			}
			const int pc = match_close(m + 2, end);
			String cond;
			if (pc < 0 || !expr(m + 3, pc, cond)) {
				return give_up();
			}
			line(d, "while true:");
			c.scopes.push_back(HashMap<String, String>());
			block(i + 2, m, d + 1);
			c.scopes.remove_at(c.scopes.size() - 1);
			line(d + 1, "if not (" + cond + "):");
			line(d + 2, "break");
			stats.translated++;
			int next = pc + 1;
			if (next < end && t[next].s == ";") {
				next++;
			}
			return next;
		}
		if (k.type == Tok::IDENT && k.s == "throw") {
			// throw new Error(msg) -> push_error(msg) and leave the function.
			int next;
			const int se = simple_end(i, end, next);
			int from = i + 1;
			int to = se;
			if (from + 2 < to && t[from].s == "new" && t[from + 2].s == "(" && t[to - 1].s == ")") {
				from += 3;
				to -= 1;
			}
			String v;
			if (from >= to) {
				v = "\"error\"";
			} else if (!expr(from, to, v)) {
				return give_up();
			}
			line(d, "push_error(str(" + v + "))");
			line(d, "return");
			stats.translated++;
			return next;
		}
		if (k.type == Tok::IDENT && (k.s == "function" || k.s == "do" || k.s == "try" || k.s == "class")) {
			return give_up();
		}
		int next;
		const int se = simple_end(i, end, next);
		if (!expression_statement(i, se, d)) {
			return give_up();
		}
		stats.translated++;
		return next;
	}

	int body(int i, int end, int d) {
		// Body of a control statement: a block or a single statement.
		const int lines_before = code_lines;
		c.scopes.push_back(HashMap<String, String>());
		int j;
		if (i < end && t[i].s == "{") {
			const int m = match_close(i, end);
			block(i + 1, m < 0 ? end : m, d);
			j = m < 0 ? end : m + 1;
		} else {
			j = statement(i, end, d);
		}
		c.scopes.remove_at(c.scopes.size() - 1);
		if (code_lines == lines_before) {
			line(d, "pass");
		}
		return j;
	}

	void block(int i, int end, int d) {
		while (i < end) {
			const int next = statement(i, end, d);
			if (next <= i) {
				// No progress (stray token): keep it as a comment and move on.
				todo(d, i, i + 1);
				i++;
			} else {
				i = next;
			}
		}
	}
};

// ---------------------------------------------------------------------------
// Classes
// ---------------------------------------------------------------------------

struct Field {
	String name;
	String ts_type;
	String decorator_args; // Text inside @property(...) / @type(...).
	bool exported = false;
	bool is_static = false;
	int init_from = -1, init_to = -1;
	int line = 0;
};

struct Method {
	String name;
	LocalVector<String> params;
	LocalVector<Pair<int, int>> param_defaults; // Token ranges, (-1,-1) if none.
	int body_from = -1, body_to = -1;
	bool is_static = false;
	bool accessor = false;
};

String _godot_type(const String &p_ts) {
	String ts = p_ts.strip_edges();
	if (ts.ends_with("[]") || ts.begins_with("Array<")) {
		// Node and resource arrays are typed, so scenes can store their values.
		String elem = ts.ends_with("[]") ? ts.trim_suffix("[]") : ts.trim_prefix("Array<").trim_suffix(">");
		elem = elem.strip_edges().trim_prefix("(").trim_suffix(")").get_slicec('|', 0).strip_edges();
		if (elem.ends_with("[]") || elem.is_empty()) {
			return "Array";
		}
		const String g = _godot_type(elem);
		static const char *resources[] = { "PackedScene", "Texture2D", "AudioStream", "Material", "Mesh", "Font", "Animation", "JSON", nullptr };
		for (int i = 0; resources[i]; i++) {
			if (g == resources[i]) {
				return "Array[" + g + "]";
			}
		}
		const bool node_like = (!g.is_empty() && ClassDB::class_exists(g) && ClassDB::is_parent_class(g, "Node")) || (g.is_empty() && is_ascii_upper_case(elem[0]) && !elem.begins_with("Vec") && elem != "Color" && elem != "Size" && elem != "Rect" && elem != "Quat");
		return node_like ? String("Array[Node]") : String("Array");
	}
	if (ts.begins_with("[")) {
		return "Array";
	}
	ts = ts.get_slicec('|', 0).strip_edges().trim_prefix("cc.").trim_prefix("dragonBones.");
	if (ts == "ArmatureDisplay") {
		return ClassDB::class_exists("DragonBonesArmature") ? String("DragonBonesArmature") : String("Node2D");
	}
	static const char *map[][2] = {
		{ "number", "float" },
		{ "CCFloat", "float" },
		{ "Float", "float" },
		{ "CCInteger", "int" },
		{ "Integer", "int" },
		{ "string", "String" },
		{ "CCString", "String" },
		{ "boolean", "bool" },
		{ "CCBoolean", "bool" },
		{ "Vec2", "Vector2" },
		{ "Size", "Vector2" },
		{ "Vec3", "Vector3" },
		{ "Color", "Color" },
		{ "Quat", "Quaternion" },
		{ "Vec4", "Vector4" },
		{ "RenderTexture", "Texture2D" },
		{ "Mat4", "Transform3D" },
		{ "Node", "Node" },
		{ "Prefab", "PackedScene" },
		{ "SpriteFrame", "Texture2D" },
		{ "Texture2D", "Texture2D" },
		{ "ImageAsset", "Texture2D" },
		{ "AudioClip", "AudioStream" },
		{ "Material", "Material" },
		{ "Mesh", "Mesh" },
		{ "JsonAsset", "JSON" },
		{ "Font", "Font" },
		{ "TTFFont", "Font" },
		{ "BitmapFont", "Font" },
		{ "Label", "Label" },
		{ "RichText", "RichTextLabel" },
		{ "Button", "Button" },
		{ "Toggle", "Button" },
		{ "EditBox", "LineEdit" },
		{ "Slider", "Slider" },
		{ "ProgressBar", "Range" },
		{ "ScrollView", "Control" },
		{ "Camera", "Node" },
		{ "Animation", "Node" },
		{ "SkeletalAnimation", "Node" },
		{ "AnimationClip", "Animation" },
		{ "Sprite", "Node" },
		{ "UITransform", "Node" },
		{ "Component", "Node" },
	};
	for (const auto &m : map) {
		if (ts == m[0]) {
			return m[1];
		}
	}
	return String();
}

String _default_for(const String &p_type) {
	if (p_type == "float") {
		return "0.0";
	}
	if (p_type == "int") {
		return "0";
	}
	if (p_type == "String") {
		return "\"\"";
	}
	if (p_type == "bool") {
		return "false";
	}
	if (p_type == "Vector2" || p_type == "Vector3" || p_type == "Vector4" || p_type == "Color" || p_type == "Quaternion" || p_type == "Transform3D") {
		return p_type + "()";
	}
	if (p_type.begins_with("Array")) {
		return "[]";
	}
	return String();
}

// First type-ish identifier in decorator arguments: (Node), ({ type: Node }), ([Node]), (cc.Integer).
String _decorator_type(const String &p_args, bool &r_array) {
	r_array = p_args.contains("[");
	const Toks toks = _tokenize(p_args);
	for (uint32_t i = 0; i < toks.size(); i++) {
		if (toks[i].type != Tok::IDENT) {
			continue;
		}
		const String &s = toks[i].s;
		if (s == "type" || s == "cc" || s == "visible" || s == "tooltip" || s == "displayName" || s == "range" || s == "slide" || s == "serializable" || s == "readonly" || s == "group" || s == "min" || s == "max" || s == "step") {
			if (s == "type" && i + 2 < toks.size() && toks[i + 1].s == ":") {
				// "type: X" wins.
				String v = toks[i + 2].s;
				if ((v == "cc" || v == "dragonBones") && i + 4 < toks.size()) {
					v = toks[i + 4].s;
				}
				if (toks[i + 2].s == "[") {
					r_array = true;
					v = i + 3 < toks.size() ? toks[i + 3].s : String();
					if ((v == "cc" || v == "dragonBones") && i + 5 < toks.size()) {
						v = toks[i + 5].s;
					}
				}
				return v;
			}
			continue;
		}
		if (i > 0 && toks[i - 1].s == ":") {
			continue; // A value of some other key.
		}
		return s;
	}
	return String();
}

} // namespace

static String output_source_root;
static String output_root;

void CocosScript::set_output_mapping(const String &p_source_root, const String &p_output_root) {
	output_source_root = p_source_root.trim_suffix("/") + "/";
	output_root = p_output_root;
	if (p_output_root.is_empty()) {
		output_source_root = String();
	}
}

// The generated script for a .ts file.
static String _gd_path_for(const String &p_ts_path) {
	const String gd = p_ts_path.get_basename() + ".gd";
	if (!output_root.is_empty() && gd.begins_with(output_source_root)) {
		return output_root.path_join(gd.substr(output_source_root.length()));
	}
	return gd;
}

String CocosScript::gd_member_name(const String &p_name) {
	String g = p_name;
	// A member named like an engine class (this.ProgressBar) would read as the class.
	while (_is_gd_keyword(g) || _reserved_members().has(g) || ClassDB::class_exists(g)) {
		g = "cc_" + g;
	}
	return g;
}

const char *CocosScript::render_texture_binder_path() {
	return "res://cocos_runtime/cc_render_textures.gd";
}

String CocosScript::render_texture_binder_source() {
	return String("# Added by the Cocos Creator importer to scenes that use render textures:\n") +
			"# points cameras and textures at the live viewport textures.\n" +
			"extends Node\n\n" +
			"const CC = preload(\"" + helper_path() + "\")\n\n\n" +
			"func _ready() -> void:\n" +
			"\tCC.bind_render_textures(owner if owner != null else get_parent())\n";
}

const char *CocosScript::helper_path() {
	return "res://cocos_runtime/cc.gd";
}

String CocosScript::translate(const String &p_source, const String &p_source_path, const HashMap<String, PropertyHint> &p_hints, Stats &r_stats, String &r_class_name) {
	const Toks t = _tokenize(p_source);
	const int n = t.size() - 1; // Excluding END.

	// Find "class X ... {" and any top-level enums.
	int class_open = -1;
	String class_name;
	LocalVector<Pair<int, int>> top_enums; // [start, end) of "enum X { ... }"
	for (int i = 0; i < n; i++) {
		if (t[i].type == Tok::IDENT && t[i].s == "enum" && i + 2 < n && t[i + 1].type == Tok::IDENT && t[i + 2].s == "{") {
			int j = i + 2;
			while (j < n && t[j].s != "}") {
				j++;
			}
			top_enums.push_back(Pair<int, int>(i, j + 1));
		}
		if (t[i].type == Tok::IDENT && t[i].s == "class" && i + 1 < n && t[i + 1].type == Tok::IDENT && class_open < 0) {
			class_name = t[i + 1].s;
			int j = i + 2;
			while (j < n && t[j].s != "{") {
				j++;
			}
			class_open = j;
		}
	}
	r_class_name = class_name;
	if (class_open >= n) {
		class_open = -1;
		class_name = String();
		r_class_name = String();
	}
	// Matching brace of the class body.
	int class_close = -1;
	if (class_open >= 0) {
		int depth = 0;
		for (int j = class_open; j < n; j++) {
			if (t[j].s == "{" && t[j].type == Tok::PUNCT) {
				depth++;
			} else if (t[j].s == "}" && t[j].type == Tok::PUNCT) {
				depth--;
				if (depth == 0) {
					class_close = j;
					break;
				}
			}
		}
	}
	if (class_open >= 0 && class_close < 0) {
		return String();
	}

	// Members.
	LocalVector<Field> fields;
	LocalVector<Method> methods;
	{
		int i = class_open + 1;
		String pending_decorator;
		bool pending_export = false;
		while (i < class_close) {
			const Tok &k = t[i];
			if (k.s == ";" || k.s == ",") {
				i++;
				continue;
			}
			if (k.s == "@") {
				const String dec = t[i + 1].s;
				i += 2;
				String args;
				if (t[i].s == "(") {
					int depth = 0;
					const int from = i;
					while (i < class_close) {
						if (t[i].s == "(") {
							depth++;
						} else if (t[i].s == ")") {
							depth--;
							if (depth == 0) {
								i++;
								break;
							}
						}
						i++;
					}
					args = p_source.substr(t[from].start + 1, t[i - 1].start - t[from].start - 1);
				}
				if (dec == "property" || dec == "type" || dec == "serializable") {
					pending_export = true;
					if (!args.is_empty()) {
						pending_decorator = args;
					}
				}
				continue;
			}
			bool is_static = false;
			bool accessor = false;
			while (t[i].type == Tok::IDENT && (t[i].s == "public" || t[i].s == "private" || t[i].s == "protected" || t[i].s == "static" || t[i].s == "readonly" || t[i].s == "declare" || t[i].s == "override" || t[i].s == "abstract" || t[i].s == "async") && t[i + 1].s != "(" && t[i + 1].s != ":" && t[i + 1].s != "=") {
				is_static = is_static || t[i].s == "static";
				i++;
			}
			if (t[i].type == Tok::IDENT && (t[i].s == "get" || t[i].s == "set") && t[i + 1].type == Tok::IDENT && t[i + 2].s == "(") {
				accessor = true;
				i++;
			}
			if (t[i].type != Tok::IDENT) {
				i++;
				continue;
			}
			const String name = t[i].s;
			const int name_line = t[i].line;
			i++;
			if (t[i].s == "?" || t[i].s == "!") {
				i++;
			}
			if (t[i].s == "(") {
				Method m;
				m.name = accessor ? (t[i - 2].s + "_" + name) : name;
				m.is_static = is_static;
				m.accessor = accessor;
				// Parameters.
				int depth = 0;
				int j = i;
				int param_start = i + 1;
				while (j < class_close) {
					const String &s = t[j].s;
					if (s == "(" || s == "[" || s == "{" || s == "<") {
						depth++;
					} else if (s == ")" || s == "]" || s == "}" || s == ">") {
						depth--;
						if (depth == 0) {
							break;
						}
					}
					if (depth == 1 && (s == "," || j == param_start)) {
						const int ps = s == "," ? j + 1 : j;
						int q = ps;
						if (t[q].s == "...") {
							q++;
						}
						if (t[q].type == Tok::IDENT && t[q].s != "this") {
							m.params.push_back(t[q].s);
							// Default value: "= expr" up to the next ',' or ')' at depth 1.
							int r = q + 1;
							while (r < class_close && t[r].s != "=" && t[r].s != "," && t[r].s != ")") {
								r++;
							}
							if (t[r].s == "=") {
								int dd = 0;
								int e2 = r + 1;
								while (e2 < class_close && !(dd == 0 && (t[e2].s == "," || t[e2].s == ")"))) {
									if (t[e2].s == "(" || t[e2].s == "[" || t[e2].s == "{") {
										dd++;
									} else if (t[e2].s == ")" || t[e2].s == "]" || t[e2].s == "}") {
										dd--;
									}
									e2++;
								}
								m.param_defaults.push_back(Pair<int, int>(r + 1, e2));
							} else {
								m.param_defaults.push_back(Pair<int, int>(-1, -1));
							}
						}
					}
					j++;
				}
				// Return type, then the body.
				while (j < class_close && t[j].s != "{" && t[j].s != ";") {
					j++;
				}
				if (t[j].s == "{") {
					int bd = 0;
					int b = j;
					for (; b < class_close; b++) {
						if (t[b].s == "{" && t[b].type == Tok::PUNCT) {
							bd++;
						} else if (t[b].s == "}" && t[b].type == Tok::PUNCT) {
							bd--;
							if (bd == 0) {
								break;
							}
						}
					}
					m.body_from = j + 1;
					m.body_to = b;
					i = b + 1;
				} else {
					i = j + 1;
				}
				methods.push_back(m);
				pending_export = false;
				pending_decorator = String();
				continue;
			}
			// Field.
			Field f;
			f.name = name;
			f.line = name_line;
			f.exported = pending_export;
			f.decorator_args = pending_decorator;
			f.is_static = is_static;
			pending_export = false;
			pending_decorator = String();
			if (t[i].s == ":") {
				const int from = i + 1;
				int depth = 0;
				i++;
				while (i < class_close) {
					const String &s = t[i].s;
					if (depth == 0 && (s == "=" || s == ";" || (t[i].line > name_line && t[i - 1].s != "|" && s != "|"))) {
						break;
					}
					if (s == "<" || s == "(" || s == "[" || s == "{") {
						depth++;
					} else if (s == ">" || s == ")" || s == "]" || s == "}") {
						depth--;
					}
					i++;
				}
				f.ts_type = p_source.substr(t[from].start, t[i - 1].end - t[from].start).strip_edges();
			}
			if (t[i].s == "=") {
				f.init_from = i + 1;
				int depth = 0;
				i++;
				while (i < class_close) {
					const String &s = t[i].s;
					if (depth == 0 && (s == ";" || (t[i].line > t[i - 1].line && i > f.init_from && !_continues_expression(t[i - 1].s) && !(t[i].type == Tok::PUNCT && _continues_expression(s) && s != "(" && s != "[")))) {
						break;
					}
					if (s == "(" || s == "[" || s == "{") {
						depth++;
					} else if (s == ")" || s == "]" || s == "}") {
						depth--;
					}
					i++;
				}
				f.init_to = i;
			}
			fields.push_back(f);
		}
	}

	// Module level: imports, functions and variables outside the class.
	struct Import {
		String local, orig, gd_path;
		bool is_class = false, is_namespace = false, is_ts_module = false;
	};
	LocalVector<String> namespaces;
	LocalVector<Pair<String, Method>> namespace_functions; // (TS name inside the namespace, method)
	LocalVector<Import> imports;
	LocalVector<Method> module_functions;
	LocalVector<Field> module_vars;
	{
		Ctx scan_ctx;
		CocosScript::Stats scan_stats;
		Translator scan(p_source, t, scan_ctx, scan_stats);
		struct ModuleInfo {
			String main_class;
			bool has_content = false; // Anything that produces a script (not only types).
			HashSet<String> namespaces;
		};
		auto module_info = [](const String &p_ts_path) -> ModuleInfo {
			ModuleInfo mi;
			const Toks tt = _tokenize(FileAccess::get_file_as_string(p_ts_path));
			int depth = 0;
			for (uint32_t q = 0; q + 1 < tt.size(); q++) {
				const Tok &tk = tt[q];
				if (tk.type == Tok::PUNCT) {
					depth += tk.s == "{" ? 1 : (tk.s == "}" ? -1 : 0);
					continue;
				}
				if (tk.type != Tok::IDENT || depth != 0) {
					continue;
				}
				if (tk.s == "class" && tt[q + 1].type == Tok::IDENT && mi.main_class.is_empty()) {
					mi.main_class = tt[q + 1].s;
					mi.has_content = true;
				} else if ((tk.s == "module" || tk.s == "namespace") && tt[q + 1].type == Tok::IDENT && q + 2 < tt.size() && tt[q + 2].s == "{") {
					mi.namespaces.insert(tt[q + 1].s);
					mi.has_content = true;
				} else if (tk.s == "enum" || tk.s == "function" || ((tk.s == "const" || tk.s == "let" || tk.s == "var") && tt[q + 1].type == Tok::IDENT)) {
					mi.has_content = true;
				}
			}
			return mi;
		};
		int i = 0;
		while (i < n) {
			if (class_open >= 0 && i >= class_open && i <= class_close) {
				i = class_close + 1;
				continue;
			}
			bool in_enum = false;
			for (const Pair<int, int> &en : top_enums) {
				if (i >= en.first && i < en.second) {
					i = en.second;
					in_enum = true;
				}
			}
			if (in_enum) {
				continue;
			}
			const Tok &k = t[i];
			if (k.s == ";" || (k.type == Tok::IDENT && (k.s == "export" || k.s == "declare" || k.s == "default" || k.s == "abstract"))) {
				i++;
				continue;
			}
			if (k.s == "@") {
				i += 2;
				if (i < n && t[i].s == "(") {
					const int m = scan.match_close(i, n);
					i = m < 0 ? n : m + 1;
				}
				continue;
			}
			if (k.type == Tok::IDENT && k.s == "import") {
				int j = i + 1;
				LocalVector<Pair<String, String>> names; // local, orig ("*" = namespace, "default").
				if (t[j].s == "type") {
					i = scan.statement_end(i, n);
					continue;
				}
				if (t[j].type == Tok::IDENT && t[j].s != "from") {
					names.push_back(Pair<String, String>(t[j].s, "default"));
					j++;
					if (t[j].s == ",") {
						j++;
					}
				}
				if (t[j].s == "*" && t[j + 1].s == "as") {
					names.push_back(Pair<String, String>(t[j + 2].s, "*"));
					j += 3;
				}
				if (t[j].s == "{") {
					j++;
					while (j < n && t[j].s != "}") {
						if (t[j].type == Tok::IDENT && t[j].s != "type") {
							String orig = t[j].s;
							String local = orig;
							if (t[j + 1].s == "as" && t[j + 2].type == Tok::IDENT) {
								local = t[j + 2].s;
								j += 2;
							}
							names.push_back(Pair<String, String>(local, orig));
						}
						j++;
					}
					j++;
				}
				String spec;
				if (t[j].s == "from" && t[j + 1].type == Tok::STR) {
					spec = t[j + 1].s;
				}
				i = scan.statement_end(i, n);
				if (!spec.begins_with(".")) {
					continue; // 'cc' and packages.
				}
				String ts_path = p_source_path.get_base_dir().path_join(spec).simplify_path();
				if (!ts_path.ends_with(".ts")) {
					ts_path = FileAccess::exists(ts_path + ".ts") ? ts_path + ".ts" : ts_path.path_join("index.ts");
				}
				if (!FileAccess::exists(ts_path) || ts_path == p_source_path) {
					continue;
				}
				const ModuleInfo info = module_info(ts_path);
				if (!info.has_content) {
					continue; // Types only: nothing to preload.
				}
				const String main = info.main_class;
				r_stats.dependencies.push_back(ts_path);
				for (const Pair<String, String> &nm : names) {
					Import im;
					im.local = nm.first;
					im.orig = nm.second == "default" ? main : nm.second;
					im.gd_path = _gd_path_for(ts_path);
					im.is_namespace = nm.second == "*";
					im.is_class = !im.is_namespace && !main.is_empty() && im.orig == main;
					im.is_ts_module = !im.is_namespace && info.namespaces.has(im.orig);
					if (!im.orig.is_empty() || im.is_namespace) {
						imports.push_back(im);
					}
				}
				continue;
			}
			if (k.type == Tok::IDENT && (k.s == "module" || k.s == "namespace") && t[i + 1].type == Tok::IDENT && t[i + 2].s == "{") {
				// "module X { export function f() {} }": X_f static functions.
				const String ns = t[i + 1].s;
				const int close = scan.match_close(i + 2, n);
				if (close < 0) {
					break;
				}
				namespaces.push_back(ns);
				int q = i + 3;
				while (q < close) {
					if (t[q].type == Tok::IDENT && t[q].s == "function" && t[q + 1].type == Tok::IDENT && t[q + 2].s == "(") {
						Method m;
						m.name = ns + "_" + t[q + 1].s;
						m.is_static = true;
						const int pc = scan.match_close(q + 2, close);
						if (pc < 0) {
							break;
						}
						int start = q + 3;
						int depth = 0;
						for (int a = q + 3; a <= pc; a++) {
							const String &ps = t[a].s;
							if (ps == "(" || ps == "[" || ps == "{" || ps == "<") {
								depth++;
							} else if ((ps == ")" || ps == "]" || ps == "}" || ps == ">") && a != pc) {
								depth--;
							}
							if ((ps == "," && depth == 0) || a == pc) {
								int pa = start;
								if (t[pa].s == "...") {
									pa++;
								}
								if (pa < a && t[pa].type == Tok::IDENT) {
									m.params.push_back(t[pa].s);
									int eq = pa + 1;
									while (eq < a && t[eq].s != "=") {
										eq++;
									}
									m.param_defaults.push_back(eq < a ? Pair<int, int>(eq + 1, a) : Pair<int, int>(-1, -1));
								}
								start = a + 1;
							}
						}
						int b = pc + 1;
						while (b < close && t[b].s != "{") {
							b++;
						}
						const int bm = b < close ? scan.match_close(b, close) : -1;
						if (bm < 0) {
							break;
						}
						m.body_from = b + 1;
						m.body_to = bm;
						namespace_functions.push_back(Pair<String, Method>(t[q + 1].s, m));
						q = bm + 1;
						continue;
					}
					q++;
				}
				i = close + 1;
				continue;
			}
			// "const f = function (...) {...}" / "const f = (...) => {...}" is a function too.
			int fn_name = -1;
			int fn_open = -1;
			if (k.type == Tok::IDENT && (k.s == "function" || (k.s == "async" && t[i + 1].s == "function"))) {
				const int j = k.s == "async" ? i + 2 : i + 1;
				if (t[j].type == Tok::IDENT && t[j + 1].s == "(") {
					fn_name = j;
					fn_open = j + 1;
				}
			} else if (k.type == Tok::IDENT && (k.s == "const" || k.s == "let" || k.s == "var") && t[i + 1].type == Tok::IDENT && t[i + 2].s == "=") {
				int j = i + 3;
				if (t[j].s == "async") {
					j++;
				}
				if (t[j].s == "function") {
					j++;
					if (t[j].type == Tok::IDENT) {
						j++;
					}
				}
				if (t[j].s == "(") {
					const int pc = scan.match_close(j, n);
					int after = pc + 1;
					if (pc > 0 && t[after].s == ":") {
						while (after < n && t[after].s != "=>" && t[after].s != "{") {
							after++;
						}
					}
					const bool is_fn = pc > 0 && (t[j - 1].s == "function" || t[j - 1].type == Tok::IDENT) && t[i + 3].s != "(" ? true : false;
					if (pc > 0 && (is_fn ? t[after].s == "{" : (t[after].s == "=>" && t[after + 1].s == "{"))) {
						fn_name = i + 1;
						fn_open = j;
					}
				}
			}
			if (fn_open >= 0) {
				const int j = fn_name;
				Method m;
				m.name = t[j].s;
				m.is_static = true;
				const int open = fn_open;
				const int close = scan.match_close(open, n);
				if (close < 0) {
					break;
				}
				// Parameters: names and "= default" ranges at depth 1.
				int depth = 0;
				int start = open + 1;
				for (int q = open + 1; q <= close; q++) {
					const String &ps = t[q].s;
					if (ps == "(" || ps == "[" || ps == "{" || ps == "<") {
						depth++;
					} else if ((ps == ")" || ps == "]" || ps == "}" || ps == ">") && q != close) {
						depth--;
					}
					if ((ps == "," && depth == 0) || q == close) {
						int a = start;
						if (t[a].s == "...") {
							a++;
						}
						if (a < q && t[a].type == Tok::IDENT) {
							m.params.push_back(t[a].s);
							int eq = a + 1;
							while (eq < q && t[eq].s != "=") {
								eq++;
							}
							m.param_defaults.push_back(eq < q ? Pair<int, int>(eq + 1, q) : Pair<int, int>(-1, -1));
						}
						start = q + 1;
					}
				}
				int b = close + 1;
				while (b < n && t[b].s != "{") {
					b++;
				}
				const int bm = b < n ? scan.match_close(b, n) : -1;
				if (bm < 0) {
					break;
				}
				m.body_from = b + 1;
				m.body_to = bm;
				module_functions.push_back(m);
				i = bm + 1;
				if (i < n && t[i].s == ")") {
					i++; // const f = (function () {...})
				}
				continue;
			}
			if (k.type == Tok::IDENT && (k.s == "const" || k.s == "let" || k.s == "var") && t[i + 1].type == Tok::IDENT) {
				int next;
				const int se = scan.simple_end(i, n, next);
				Field f;
				f.name = t[i + 1].s;
				f.is_static = true;
				int j = i + 2;
				int depth = 0;
				while (j < se && !(depth == 0 && t[j].s == "=")) {
					if (t[j].s == "<" || t[j].s == "(" || t[j].s == "[" || t[j].s == "{") {
						depth++;
					} else if (t[j].s == ">" || t[j].s == ")" || t[j].s == "]" || t[j].s == "}") {
						depth--;
					}
					j++;
				}
				if (j < se) {
					f.init_from = j + 1;
					f.init_to = se;
				}
				module_vars.push_back(f);
				i = MAX(next, i + 1);
				continue;
			}
			const int nx = scan.statement_end(i, n);
			i = nx > i ? nx : i + 1;
		}
	}
	if (class_open < 0 && module_functions.is_empty() && module_vars.is_empty() && top_enums.is_empty() && namespace_functions.is_empty()) {
		return String(); // Types only (interfaces, declarations).
	}
	for (const Pair<String, Method> &nf : namespace_functions) {
		module_functions.push_back(nf.second);
	}

	// Context: members and methods, renamed away from Node members/keywords.
	Ctx c;
	c.class_name = class_name;
	c.ui_script = p_source.contains("UITransform") || p_source.contains("Sprite") || p_source.contains("Label") || p_source.contains("Canvas") || p_source.contains("Graphics");
	c.scopes.push_back(HashMap<String, String>());
	for (const Pair<int, int> &en : top_enums) {
		c.enums.insert(t[en.first + 1].s);
	}
	for (const Field &f : fields) {
		c.members[f.name] = gd_member_name(f.name);
		c.member_types[f.name] = f.ts_type.is_empty() ? f.decorator_args : f.ts_type;
	}
	for (const Method &m : methods) {
		c.members[m.name] = gd_member_name(m.name);
		c.methods.insert(m.name);
	}
	for (const Method &m : module_functions) {
		if (!c.members.has(m.name)) {
			c.module_names[m.name] = gd_member_name(m.name);
		}
	}
	for (const Field &f : module_vars) {
		if (!c.members.has(f.name)) {
			c.module_names[f.name] = gd_member_name(f.name);
		}
	}
	for (const String &ns : namespaces) {
		c.namespaces[ns] = ns + "_";
	}
	for (const Pair<String, Method> &nf : namespace_functions) {
		// Inside the namespace, siblings are called by their bare names.
		if (!c.module_names.has(nf.first) && !c.members.has(nf.first)) {
			c.module_names[nf.first] = gd_member_name(nf.second.name);
		}
	}
	// Imports: a class is its script; other names live in the module's script.
	String import_lines;
	{
		HashMap<String, String> module_consts; // .gd path -> const name.
		HashSet<String> used;
		for (const Import &im : imports) {
			if (c.members.has(im.local) || c.module_names.has(im.local)) {
				continue;
			}
			if (im.is_class) {
				String name = im.local;
				while (_is_gd_keyword(name) || _reserved_members().has(name) || name == "CC" || used.has(name)) {
					name = "_" + name;
				}
				used.insert(name);
				import_lines += "const " + name + " = preload(\"" + im.gd_path + "\")\n";
				c.imports[im.local] = name;
				continue;
			}
			if (!module_consts.has(im.gd_path)) {
				String name = "_mod_" + im.gd_path.get_file().get_basename().validate_ascii_identifier();
				while (used.has(name)) {
					name += "_";
				}
				used.insert(name);
				module_consts[im.gd_path] = name;
				import_lines += "const " + name + " = preload(\"" + im.gd_path + "\")\n";
			}
			if (im.is_ts_module) {
				c.namespaces[im.local] = module_consts[im.gd_path] + "." + im.orig + "_";
				continue;
			}
			c.imports[im.local] = im.is_namespace ? module_consts[im.gd_path] : module_consts[im.gd_path] + "." + gd_member_name(im.orig);
		}
	}
	// "get x() / set x(v)" accessors become a GDScript property using them.
	LocalVector<String> accessor_props;
	for (const Method &m : methods) {
		if (m.accessor && !m.is_static) {
			const String prop = m.name.substr(4);
			if (!c.members.has(prop)) {
				c.members[prop] = gd_member_name(prop);
				accessor_props.push_back(prop);
			}
		}
	}

	String out;
	out += "# Generated by the Cocos Creator importer from " + p_source_path.get_file() + ".\n";
	out += "# TypeScript that could not be translated safely is kept as \"# TODO(cocos):\"\n";
	out += "# comments. Cocos API calls go through " + String(helper_path()) + ", which converts\n";
	out += "# between Cocos' Y-up coordinates and Blazium's.\n";
	out += "extends Node\n\n";
	out += "const CC = preload(\"" + String(helper_path()) + "\")\n";
	out += import_lines + "\n";
	for (const Pair<int, int> &en : top_enums) {
		// "enum X { A, B = 2 }" is valid GDScript once members stop naming their
		// enum ("X.A + X.B"); string-valued enums become a constant dictionary.
		const String ename = t[en.first + 1].s;
		LocalVector<Pair<String, String>> items; // name, value text
		bool string_valued = false;
		int q = en.first + 3;
		while (q < en.second - 1) {
			if (t[q].type != Tok::IDENT) {
				q++;
				continue;
			}
			const String item = t[q].s;
			String value;
			int r = q + 1;
			if (t[r].s == "=") {
				int depth = 0;
				int v = r + 1;
				while (v < en.second - 1 && !(depth == 0 && t[v].s == ",")) {
					depth += (t[v].s == "(") ? 1 : (t[v].s == ")" ? -1 : 0);
					v++;
				}
				if (v - r == 2 && t[r + 1].type == Tok::STR) {
					string_valued = true;
					value = _quote(t[r + 1].s);
				} else {
					value = p_source.substr(t[r + 1].start, t[v - 1].end - t[r + 1].start).replace(ename + ".", "").replace("\r", " ").replace("\n", " ").replace("\t", " ");
				}
				r = v;
			}
			items.push_back(Pair<String, String>(item, value));
			q = r + 1;
		}
		if (string_valued) {
			out += "const " + ename + " = {";
			for (uint32_t k = 0; k < items.size(); k++) {
				out += (k ? ", " : "") + _quote(items[k].first) + ": " + (items[k].second.is_empty() ? itos(k) : items[k].second);
			}
			out += "}\n";
		} else {
			out += "enum " + ename + " {";
			for (uint32_t k = 0; k < items.size(); k++) {
				out += (k ? ", " : " ") + items[k].first + (items[k].second.is_empty() ? String() : " = " + items[k].second);
			}
			out += " }\n";
		}
	}
	if (!top_enums.is_empty()) {
		out += "\n";
	}
	if (class_open >= 0) {
		out += "## The node this component lives on (the node itself, or the parent when the\n";
		out += "## component was imported as a child of a node with several scripts).\n";
		out += "var node:\n\tget:\n\t\treturn get_parent() if has_meta(&\"cocos_component_host\") else self\n\n";
	}
	// Module-level variables: shared, like a module's variables in TypeScript.
	c.lambda_body = &Translator::lambda_thunk;
	c.template_code = &Translator::template_thunk;
	for (const Field &f : module_vars) {
		if (!c.module_names.has(f.name)) {
			continue;
		}
		String init;
		if (f.init_from >= 0) {
			Parser p(t, f.init_from, f.init_to);
			const int root = p.expression();
			if (!p.failed && p.pos == f.init_to) {
				Emitter em(p, c);
				init = em.emit(root);
				if (!em.ok || init.contains("\n")) {
					init = String();
				}
			}
			if (init.is_empty()) {
				out += "# TODO(cocos): " + p_source.substr(t[f.init_from].start, t[f.init_to - 1].end - t[f.init_from].start).strip_edges().replace("\n", " ") + "\n";
			}
		}
		out += "static var " + c.module_names[f.name] + (init.is_empty() ? String() : " = " + init) + "\n";
	}
	if (!module_vars.is_empty()) {
		out += "\n";
	}

	for (const Field &f : fields) {
		const String gname = c.members[f.name];
		bool decor_array = false;
		String ts_type = f.ts_type;
		if (!f.decorator_args.is_empty()) {
			const String dt = _decorator_type(f.decorator_args, decor_array);
			if (!dt.is_empty()) {
				ts_type = decor_array ? dt + "[]" : dt;
			}
		}
		String gtype = _godot_type(ts_type);
		if (gtype.is_empty() && !ts_type.is_empty() && ts_type.get_slicec('|', 0).strip_edges().length() > 0 && is_ascii_upper_case(ts_type[0])) {
			gtype = "Node"; // Another component class.
		}
		if (const PropertyHint *h = p_hints.getptr(f.name)) {
			if (gtype.is_empty() || (gtype == "Node" && !h->godot_type.is_empty() && h->godot_type != "Node" && !ClassDB::is_parent_class(h->godot_type, "Node"))) {
				gtype = h->godot_type;
			}
		}
		String init;
		if (f.init_from >= 0) {
			Parser p(t, f.init_from, f.init_to);
			const int root = p.expression();
			if (!p.failed && p.pos == f.init_to) {
				Emitter em(p, c);
				init = em.emit(root);
				if (!em.ok) {
					init = String();
				}
			}
		}
		if (init == "null") {
			init = String();
		}
		// Integer-looking defaults on float fields stay floats.
		if (gtype == "float" && !init.is_empty() && init.is_valid_int()) {
			init += ".0";
		}
		const bool can_export = f.exported && !gtype.is_empty() && !f.is_static;
		String decl = String(f.is_static ? "static var " : (can_export ? "@export var " : "var ")) + gname;
		if (!gtype.is_empty() && can_export) {
			decl += ": " + gtype; // Exports need a type; private fields stay dynamic.
		}
		if (init.is_empty() && !gtype.is_empty() && !_default_for(gtype).is_empty() && !can_export) {
			init = _default_for(gtype);
		}
		if (!can_export) {
			gtype = String();
		}
		if (!init.is_empty()) {
			// A typed var needs a compatible value; drop the type if unsure.
			const bool literal_ok = gtype.is_empty() || (gtype == "float" && (init.is_valid_float() || init.begins_with("-"))) || (gtype == "int" && init.is_valid_int()) || (gtype == "String" && init.begins_with("\"")) || (gtype == "bool" && (init == "true" || init == "false")) || (gtype != "float" && gtype != "int" && gtype != "String" && gtype != "bool" && init.begins_with(gtype)) || (gtype.begins_with("Array") && init == "[]");
			if (!literal_ok) {
				if (can_export) {
					init = String();
				} else {
					decl = "var " + gname; // Untyped keeps any value.
				}
			}
			if (!init.is_empty()) {
				decl += " = " + init;
			}
		} else if (f.init_from >= 0 && f.init_to > f.init_from && !(f.init_to - f.init_from <= 2 && (t[f.init_from].s == "null" || t[f.init_from].s == "undefined"))) {
			out += "# TODO(cocos): initial value: " + p_source.substr(t[f.init_from].start, t[f.init_to - 1].end - t[f.init_from].start).strip_edges().replace("\n", " ") + "\n";
		}
		if (f.exported && !can_export) {
			out += "# TODO(cocos): @property " + f.name + (ts_type.is_empty() ? String() : ": " + ts_type) + " has no Blazium export type.\n";
		}
		out += decl + "\n";
	}
	for (const String &prop : accessor_props) {
		String parts;
		if (c.methods.has("get_" + prop)) {
			parts = "get = " + c.members["get_" + prop];
		}
		if (c.methods.has("set_" + prop)) {
			parts += (parts.is_empty() ? "" : ", ") + String("set = ") + c.members["set_" + prop];
		}
		out += "var " + c.members[prop] + ":\n\t" + parts + "\n";
	}
	out += "\n";

	// Lifecycle: Cocos calls onLoad, onEnable, start, update, lateUpdate, onDisable, onDestroy.
	auto find_method = [&](const char *p_name) -> const Method * {
		for (const Method &m : methods) {
			if (m.name == p_name && !m.is_static) {
				return &m;
			}
		}
		return nullptr;
	};
	if (find_method("onLoad") || find_method("onEnable") || find_method("start")) {
		out += "func _ready() -> void:\n";
		for (const char *m : { "onLoad", "onEnable", "start" }) {
			if (find_method(m)) {
				out += "\t" + c.members[m] + "()\n";
			}
		}
		out += "\n";
	}
	if (find_method("update") || find_method("lateUpdate")) {
		out += "func _process(delta: float) -> void:\n";
		for (const char *m : { "update", "lateUpdate" }) {
			if (const Method *mm = find_method(m)) {
				out += "\t" + c.members[m] + (mm->params.is_empty() ? String("()") : String("(delta)")) + "\n";
			}
		}
		out += "\n";
	}
	if (find_method("onDisable") || find_method("onDestroy")) {
		out += "func _exit_tree() -> void:\n";
		for (const char *m : { "onDisable", "onDestroy" }) {
			if (find_method(m)) {
				out += "\t" + c.members[m] + "()\n";
			}
		}
		out += "\n";
	}

	c.lambda_body = &Translator::lambda_thunk;
	c.template_code = &Translator::template_thunk;
	for (const Method &m : methods) {
		Translator tr(p_source, t, c, r_stats);
		c.translator = &tr;
		c.scopes.push_back(HashMap<String, String>());
		String sig = String(m.is_static ? "static func " : "func ") + c.members[m.name] + "(";
		for (uint32_t i = 0; i < m.params.size(); i++) {
			const String pg = c.declare(m.params[i]);
			String def = "null";
			const Pair<int, int> &dr = m.param_defaults[i];
			if (dr.first >= 0) {
				String v;
				if (tr.expr(dr.first, dr.second, v)) {
					def = v;
				}
			}
			sig += (i ? ", " : "") + pg + " = " + def;
		}
		sig += "):";
		out += sig + "\n";
		if (m.body_from >= 0) {
			tr.block(m.body_from, m.body_to, 1);
		}
		if (tr.code_lines == 0) {
			tr.out += "\tpass\n";
		}
		out += tr.out + "\n";
		c.scopes.remove_at(c.scopes.size() - 1);
	}
	for (const Method &m : module_functions) {
		if (!c.module_names.has(m.name)) {
			continue;
		}
		Translator tr(p_source, t, c, r_stats);
		c.translator = &tr;
		c.scopes.push_back(HashMap<String, String>());
		String sig = "static func " + c.module_names[m.name] + "(";
		for (uint32_t i = 0; i < m.params.size(); i++) {
			const String pg = c.declare(m.params[i]);
			String def = "null";
			const Pair<int, int> &dr = m.param_defaults[i];
			String v;
			if (dr.first >= 0 && tr.expr(dr.first, dr.second, v)) {
				def = v;
			}
			sig += (i ? ", " : "") + pg + " = " + def;
		}
		out += sig + "):\n";
		tr.block(m.body_from, m.body_to, 1);
		if (tr.code_lines == 0) {
			tr.out += "\tpass\n";
		}
		out += tr.out + "\n";
		c.scopes.remove_at(c.scopes.size() - 1);
	}
	c.translator = nullptr;
	return out;
}

String CocosScript::helper_source() {
	return R"GD(# Runtime helper for scripts generated by the Cocos Creator importer.
# Cocos is Y-up; Blazium 2D is Y-down. These functions take and return Cocos-style
# values (Vector3 positions, degrees) so translated code keeps its meaning.
extends RefCounted


static func _is_2d(n) -> bool:
	return n is Node2D or n is Control


static func get_position(n) -> Vector3:
	if n is Node3D:
		return n.position
	if n is Control:
		# Cocos positions the anchor point relative to the parent's anchor point.
		var p: Vector2 = n.position + n.pivot_offset
		var parent = n.get_parent()
		if parent is Control:
			p -= parent.pivot_offset
		return Vector3(p.x, -p.y, 0)
	if n is Node2D:
		var p2: Vector2 = n.position
		var parent2 = n.get_parent()
		if parent2 is Control:
			p2 -= parent2.pivot_offset
		return Vector3(p2.x, -p2.y, 0)
	return _plain_get(n, "position", Vector3())


static func set_position(n, a, b = null, c = null) -> void:
	var v: Vector3
	if b == null:
		v = Vector3(a.x, a.y, a.z if a is Vector3 else 0.0)
	else:
		v = Vector3(a, b, c if c != null else 0.0)
	if n is Node3D:
		n.position = v
	elif n is Control:
		var base := Vector2()
		var parent = n.get_parent()
		if parent is Control:
			base = parent.pivot_offset
		n.position = base + Vector2(v.x, -v.y) - n.pivot_offset
	elif n is Node2D:
		var base2 := Vector2()
		var parent2 = n.get_parent()
		if parent2 is Control:
			base2 = parent2.pivot_offset
		n.position = base2 + Vector2(v.x, -v.y)
	elif n != null:
		_plain_set(n, "position", v)


static func get_world_position(n) -> Vector3:
	if n is Node3D:
		return n.global_position
	if n is CanvasItem:
		var p: Vector2 = n.get_global_transform() * (n.pivot_offset if n is Control else Vector2())
		var h: float = n.get_viewport_rect().size.y
		return Vector3(p.x, h - p.y, 0)
	return Vector3()


static func set_world_position(n, a, b = null, c = null) -> void:
	var v: Vector3 = Vector3(a.x, a.y, a.z if a is Vector3 else 0.0) if b == null else Vector3(a, b, c if c != null else 0.0)
	if n is Node3D:
		n.global_position = v
	elif n is CanvasItem:
		var h: float = n.get_viewport_rect().size.y
		var target := Vector2(v.x, h - v.y)
		if n is Control:
			n.global_position = target - n.pivot_offset
		else:
			n.global_position = target


static func get_scale(n) -> Vector3:
	if n is Node3D:
		return n.scale
	if n is CanvasItem:
		return Vector3(n.scale.x, n.scale.y, 1)
	return _plain_get(n, "scale", Vector3.ONE)


static func set_scale(n, a, b = null, c = null) -> void:
	var v: Vector3 = Vector3(a.x, a.y, a.z if a is Vector3 else 1.0) if b == null else Vector3(a, b, c if c != null else 1.0)
	if n is Node3D:
		n.scale = v
	elif n is CanvasItem:
		n.scale = Vector2(v.x, v.y)
	elif n != null:
		_plain_set(n, "scale", v)


static func get_euler(n) -> Vector3:
	if n is Node3D:
		return n.rotation_degrees
	if n is CanvasItem:
		return Vector3(0, 0, -rad_to_deg(n.rotation))
	return Vector3()


static func set_euler(n, a, b = null, c = null) -> void:
	var v: Vector3 = Vector3(a.x, a.y, a.z) if b == null else Vector3(a, b, c if c != null else 0.0)
	if n is Node3D:
		n.rotation_degrees = v
	elif n is CanvasItem:
		n.rotation = -deg_to_rad(v.z)


static func get_angle(n) -> float:
	return -rad_to_deg(n.rotation) if n is CanvasItem else float(_plain_get(n, "angle", 0.0))


# A property of something that is not a scene node (a script object or a
# dictionary standing in for a Cocos value).
static func _plain_get(n, key: String, default_value):
	if n is Dictionary:
		return n.get(key, default_value)
	if n is Object and not n is Node:
		var v = n.get(key)
		return default_value if v == null else v
	if n is Node and key in n:
		return n.get(key)
	return default_value


static func _plain_set(n, key: String, value) -> void:
	if n is Dictionary:
		n[key] = value
	elif n is Object and key in n:
		n.set(key, value)


## node.parent / node.children on any node.
static func get_parent(n):
	if n is CCCollider:
		n = n.node
	return n.get_parent() if n is Node else _plain_get(n, "parent", null)


static func get_children(n) -> Array:
	if n is CCCollider:
		n = n.node
	return n.get_children() if n is Node else _plain_get(n, "children", [])


## .color: a tint on 2D/UI nodes, a light's colour, or a plain property.
static func get_color(n) -> Color:
	if n is CanvasItem:
		return n.modulate
	if n is Light3D:
		return n.light_color
	return _plain_get(n, "color", Color.WHITE)


static func set_color(n, c) -> void:
	if n is CanvasItem:
		n.modulate = c
	elif n is Light3D:
		n.light_color = c
	elif n != null:
		_plain_set(n, "color", c)


## component.enabled: a translated component stops processing; a renderer
## (sprite, label, mesh, light...) is hidden.
static func get_enabled(n) -> bool:
	if n is CCCollider:
		n = n.node
	if n is Node and n.get_script() != null:
		return n.is_processing() or not n.has_method("update")
	if n is CPUParticles3D or n is CPUParticles2D or n is GPUParticles3D or n is GPUParticles2D:
		return n.emitting
	if n is CanvasItem or n is Node3D:
		return n.visible
	return bool(_plain_get(n, "enabled", true))


static func set_enabled(n, value) -> void:
	if typeof(n) == TYPE_OBJECT and not is_instance_valid(n):
		return # Freed already, e.g. during scene teardown.
	if n is CCCollider:
		n = n.node
	var on := bool(value)
	if n is Node and n.get_script() != null:
		n.set_process(on)
		n.set_physics_process(on)
	elif n is CPUParticles3D or n is CPUParticles2D or n is GPUParticles3D or n is GPUParticles2D:
		n.emitting = on
	elif n is CollisionObject3D or n is CollisionObject2D:
		n.process_mode = Node.PROCESS_MODE_INHERIT if on else Node.PROCESS_MODE_DISABLED
	elif n is CanvasItem or n is Node3D:
		n.visible = on
	elif n != null:
		_plain_set(n, "enabled", on)


## component.node: a translated component's node, or the node itself.
static func node_of(n):
	if n is CCCollider:
		return n.node
	if n is Node and n.get_script() != null and "node" in n:
		return n.node
	return n


## new Node(name): a 3D node, or a Control in UI scripts.
static func new_node(node_name = "", ui: bool = false) -> Node:
	var n: Node = Control.new() if ui else Node3D.new()
	if str(node_name) != "":
		n.name = str(node_name)
	return n


## AudioSource / VideoPlayer currentTime.
static func get_current_time(n) -> float:
	if n is AudioStreamPlayer or n is AudioStreamPlayer2D or n is AudioStreamPlayer3D:
		return n.get_playback_position()
	if n is VideoStreamPlayer:
		return n.stream_position
	return float(_plain_get(n, "currentTime", 0.0))


static func set_current_time(n, t) -> void:
	if n is AudioStreamPlayer or n is AudioStreamPlayer2D or n is AudioStreamPlayer3D:
		n.seek(float(t))
	elif n is VideoStreamPlayer:
		n.stream_position = float(t)
	elif n != null:
		_plain_set(n, "currentTime", t)


## ScrollView.content: the scrolled Control.
static func scroll_content(n):
	if n is ScrollContainer:
		for c in n.get_children(false):
			if c is Control:
				return c
	return n


## node.rotate(quat[, space]): local space by default, like Cocos.
static func rotate(n, q, space = 0) -> void:
	if n is Node3D and q is Quaternion:
		if int(space) == 1:
			n.global_basis = Basis(q) * n.global_basis
		else:
			n.quaternion = n.quaternion * q
	elif n is CanvasItem and q is Quaternion:
		n.rotation -= q.get_euler().z


## node.translate(v[, space]).
static func translate(n, v, space = 0) -> void:
	if n is Node3D:
		if int(space) == 1:
			n.global_position += v
		else:
			n.position += n.basis * v
	elif n is CanvasItem:
		set_position(n, get_position(n) + Vector3(v.x, v.y, 0))


## JavaScript % (works on floats; integer result for integers).
static func mod(a, b):
	if a is int and b is int:
		return a % b if b != 0 else 0
	return fmod(float(a), float(b))


static func set_angle(n, degrees: float) -> void:
	if n is CanvasItem:
		n.rotation = -deg_to_rad(degrees)


static func set_parent(n, parent) -> void:
	if n.get_parent():
		n.get_parent().remove_child(n)
	if parent:
		parent.add_child(n)


static func remove_from_parent(n) -> void:
	if n.get_parent():
		n.get_parent().remove_child(n)


static func remove_all_children(n) -> void:
	for c in n.get_children():
		n.remove_child(c)
		c.queue_free()


static func set_sibling_index(n, index: int) -> void:
	if n.get_parent():
		n.get_parent().move_child(n, index)


static func instantiate(prefab):
	if prefab is PackedScene:
		return prefab.instantiate()
	if prefab is Node:
		return prefab.duplicate()
	return null


## Finds what a Cocos getComponent(Type) would: the node itself or the child the
## importer created for that component, or a node carrying that script.
static func get_component(n, type_name: String):
	if n is CCCollider:
		n = n.node
	if n == null:
		return null
	var t := type_name.trim_prefix("cc.").trim_prefix("dragonBones.")
	var native := {
		"Label": "Label", "RichText": "RichTextLabel", "Button": "BaseButton", "Toggle": "BaseButton",
		"EditBox": "LineEdit", "Slider": "Slider", "ProgressBar": "Range", "Sprite": "CanvasItem",
		"Camera": "Node", "RigidBody2D": "RigidBody2D", "RigidBody": "RigidBody3D",
		"Animation": "AnimationPlayer", "SkeletalAnimation": "AnimationPlayer", "AudioSource": "AudioStreamPlayer",
		"UIOpacity": "CanvasItem", "UITransform": "Control", "MeshRenderer": "MeshInstance3D",
		"SkinnedMeshRenderer": "MeshInstance3D", "Widget": "Control", "Layout": "Control", "Mask": "Control",
		"Canvas": "Control", "ScrollView": "ScrollContainer", "PageView": "ScrollContainer",
		"ParticleSystem": "CPUParticles3D", "ParticleSystem2D": "CPUParticles2D",
		"DirectionalLight": "DirectionalLight3D", "SphereLight": "OmniLight3D", "SpotLight": "SpotLight3D",
		"Collider": "CollisionObject3D", "BoxCollider": "CollisionObject3D", "SphereCollider": "CollisionObject3D",
		"CapsuleCollider": "CollisionObject3D", "CylinderCollider": "CollisionObject3D", "ConeCollider": "CollisionObject3D",
		"MeshCollider": "CollisionObject3D", "PlaneCollider": "CollisionObject3D", "TerrainCollider": "CollisionObject3D",
		"Collider2D": "CollisionObject2D", "BoxCollider2D": "CollisionObject2D", "CircleCollider2D": "CollisionObject2D",
		"PolygonCollider2D": "CollisionObject2D", "CharacterController": "CharacterBody3D",
		"BoxCharacterController": "CharacterBody3D", "CapsuleCharacterController": "CharacterBody3D",
		"ArmatureDisplay": "DragonBonesArmature",
	}
	if not native.has(t) and t.ends_with("Component") and native.has(t.trim_suffix("Component")):
		t = t.trim_suffix("Component") # Cocos 3.0 names: LabelComponent, SpriteComponent...
	if t == "Model" or t == "ModelComponent":
		t = "MeshRenderer"
	if t == "Graphics" or t == "GraphicsComponent":
		return graphics(n, false)
	if native.has(t):
		var cls: String = native[t]
		if t == "Sprite":
			for c in [n] + n.get_children():
				if c is Sprite2D or c is TextureRect or c is NinePatchRect:
					return c
			return null
		if n.is_class(cls):
			return n
		for c in n.get_children():
			if c.is_class(cls):
				return c
		return null
	for c in [n] + n.get_children():
		var s = c.get_script()
		if s and s.resource_path.get_file().get_basename() == t:
			return c
	return null


static func get_component_in_children(n, type_name: String):
	var found = get_component(n, type_name)
	if found:
		return found
	for c in n.get_children():
		found = get_component_in_children(c, type_name)
		if found:
			return found
	return null


## button.clickEvents[0].emit(...): raise what the control's own signal raises.
static func fire_events(n, kind: String) -> void:
	if n is CCCollider:
		n = n.node
	match kind:
		"clickEvents":
			if n is BaseButton:
				n.pressed.emit()
		"checkEvents":
			if n is BaseButton:
				n.toggled.emit(n.button_pressed)
		"slideEvents":
			if n is Range:
				n.value_changed.emit(n.value)
		"textChanged":
			if n is LineEdit:
				n.text_changed.emit(n.text)
		"editingDidEnded", "editingReturn":
			if n is LineEdit:
				n.text_submitted.emit(n.text)


## node.emit(event, ...): a user signal created on first use.
static func emit(n, event: String, a = null, b = null, c = null) -> void:
	if not n.has_user_signal(event) and not n.has_signal(event):
		n.add_user_signal(event)
	n.emit_signal(event, a, b, c)


static func _animation_player(n):
	if n is AnimationPlayer:
		return n
	if n:
		for c in n.get_children():
			if c is AnimationPlayer:
				return c
	return null


static func play_animation(n, clip: String = "") -> void:
	var player = _animation_player(n)
	if player:
		if clip.is_empty():
			player.play()
		elif player.has_animation(clip):
			player.play(clip, -1, player.get_meta(&"cocos_clip_speed", {}).get(clip, 1.0))


)GD"
		   R"GD(## animation.getState(clip).speed = v: kept per clip, applied when it plays.
static func set_clip_speed(n, clip: String, speed: float) -> void:
	var player = _animation_player(n)
	if player:
		var speeds: Dictionary = player.get_meta(&"cocos_clip_speed", {})
		speeds[clip] = speed
		player.set_meta(&"cocos_clip_speed", speeds)
		if player.current_animation == clip:
			player.speed_scale = 1.0
			player.play(clip, -1, speed)


static func stop_animation(n) -> void:
	var player = n if n is AnimationPlayer else null
	if player == null and n:
		for c in n.get_children():
			if c is AnimationPlayer:
				player = c
	if player:
		player.stop()


## Component.schedule / scheduleOnce, as Timers owned by the component.
static func schedule(owner: Node, callback: Callable, interval: float = 0.0, repeat: int = -1, delay: float = 0.0) -> void:
	var timer := Timer.new()
	timer.wait_time = max(interval, 0.0001)
	timer.one_shot = repeat == 0
	timer.set_meta(&"cocos_callback", callback)
	owner.add_child(timer)
	# Cocos passes the time since the last call, and runs `repeat` extra times.
	var state := [Time.get_ticks_usec(), 0]
	timer.timeout.connect(func():
		var now := Time.get_ticks_usec()
		var dt: float = (now - state[0]) / 1000000.0
		state[0] = now
		state[1] += 1
		if repeat >= 0 and state[1] > repeat:
			timer.queue_free()
		_call(callback, [dt]))
	timer.start(delay if delay > 0.0 else timer.wait_time)


static func schedule_once(owner: Node, callback: Callable, delay: float = 0.0) -> void:
	owner.get_tree().create_timer(max(delay, 0.0)).timeout.connect(callback)


static func unschedule(owner: Node, callback: Callable) -> void:
	for c in owner.get_children():
		if c is Timer and c.get_meta(&"cocos_callback", Callable()) == callback:
			c.queue_free()


static func unschedule_all(owner: Node) -> void:
	for c in owner.get_children():
		if c is Timer and c.has_meta(&"cocos_callback"):
			c.queue_free()


## setTimeout(fn, ms).
static func set_timeout(owner: Node, callback: Callable, ms = 0) -> Timer:
	return _timer(owner, callback, ms, true)


## setInterval(fn, ms).
static func set_interval(owner: Node, callback: Callable, ms = 0) -> Timer:
	return _timer(owner, callback, ms, false)


static func _timer(owner: Node, callback: Callable, ms, one_shot: bool) -> Timer:
	var t := Timer.new()
	t.one_shot = one_shot
	t.wait_time = maxf(float(ms) / 1000.0, 0.001)
	t.timeout.connect(func():
		if callback.is_valid():
			callback.call()
		if one_shot:
			t.queue_free()
	)
	owner.add_child(t)
	t.start()
	return t


## clearTimeout / clearInterval.
static func clear_timer(t) -> void:
	if t is Timer and is_instance_valid(t):
		t.queue_free()


# Calls a listener with as many arguments as it takes.
static func _call(callback: Callable, args: Array) -> void:
	if not callback.is_valid():
		return
	callback.callv(args.slice(0, callback.get_argument_count()))


## Cocos input/touch event, as passed to translated listeners. Locations are
## in Cocos screen space (origin bottom-left, Y up).
class CCEvent extends RefCounted:
	var type := ""
	var types: Array = []
	var keyCode := 0
	var _button := 0
	var _location := Vector2()
	var _delta := Vector2()
	var _scroll := Vector2()
	var _id := 0
	var propagationStopped := false

	func getButton() -> int:
		return _button

	func getLocation() -> Vector2:
		return _location

	func getLocationX() -> float:
		return _location.x

	func getLocationY() -> float:
		return _location.y

	func getUILocation() -> Vector2:
		return _location

	func getUILocationX() -> float:
		return _location.x

	func getUILocationY() -> float:
		return _location.y

	func getDelta() -> Vector2:
		return _delta

	func getDeltaX() -> float:
		return _delta.x

	func getDeltaY() -> float:
		return _delta.y

	func getUIDelta() -> Vector2:
		return _delta

	func getScrollX() -> float:
		return _scroll.x

	func getScrollY() -> float:
		return _scroll.y

	func getID() -> int:
		return _id

	func getTouches() -> Array:
		return [self]

	func getAllTouches() -> Array:
		return [self]

	func propagationStop() -> void:
		propagationStopped = true


const _NODE_INPUT_EVENTS = ["TOUCH_START", "TOUCH_MOVE", "TOUCH_END", "TOUCH_CANCEL", "MOUSE_DOWN", "MOUSE_UP", "MOUSE_MOVE", "MOUSE_WHEEL", "MOUSE_ENTER", "MOUSE_LEAVE"]


static func _cocos_key(keycode: int) -> int:
	match keycode:
		KEY_ENTER, KEY_KP_ENTER:
			return 13
		KEY_ESCAPE:
			return 27
		KEY_BACKSPACE:
			return 8
		KEY_TAB:
			return 9
		KEY_DELETE:
			return 46
		KEY_SHIFT:
			return 16
		KEY_CTRL:
			return 17
		KEY_ALT:
			return 18
		KEY_LEFT:
			return 37
		KEY_UP:
			return 38
		KEY_RIGHT:
			return 39
		KEY_DOWN:
			return 40
	return keycode


# Wraps a Blazium input event; null when Cocos has no matching event.
static func _wrap(e: InputEvent, viewport_height: float) -> CCEvent:
	var ev := CCEvent.new()
	if e is InputEventMouseButton:
		if e.button_index == MOUSE_BUTTON_WHEEL_UP or e.button_index == MOUSE_BUTTON_WHEEL_DOWN:
			if not e.pressed:
				return null
			ev.types = ["MOUSE_WHEEL"]
			ev._scroll = Vector2(0, 120 if e.button_index == MOUSE_BUTTON_WHEEL_UP else -120)
		else:
			ev.types = ["MOUSE_DOWN", "TOUCH_START"] if e.pressed else ["MOUSE_UP", "TOUCH_END"]
			ev._button = {MOUSE_BUTTON_LEFT: 0, MOUSE_BUTTON_MIDDLE: 1, MOUSE_BUTTON_RIGHT: 2}.get(e.button_index, 0)
		ev._location = Vector2(e.position.x, viewport_height - e.position.y)
	elif e is InputEventMouseMotion:
		ev.types = ["MOUSE_MOVE", "TOUCH_MOVE"] if e.button_mask != 0 else ["MOUSE_MOVE"]
		ev._location = Vector2(e.position.x, viewport_height - e.position.y)
		ev._delta = Vector2(e.relative.x, -e.relative.y)
	elif e is InputEventScreenTouch:
		ev.types = ["TOUCH_START"] if e.pressed else ["TOUCH_END"]
		ev._location = Vector2(e.position.x, viewport_height - e.position.y)
		ev._id = e.index
	elif e is InputEventScreenDrag:
		ev.types = ["TOUCH_MOVE"]
		ev._location = Vector2(e.position.x, viewport_height - e.position.y)
		ev._delta = Vector2(e.relative.x, -e.relative.y)
		ev._id = e.index
	elif e is InputEventKey:
		ev.types = ["KEY_UP"] if not e.pressed else (["KEY_PRESSING"] if e.echo else ["KEY_DOWN", "KEY_PRESSING"])
		ev.keyCode = _cocos_key(e.keycode)
	else:
		return null
	return ev


## node.on(type, callback): input events on UI nodes, otherwise a user signal
## that node.emit(type, ...) raises.
static func on(n, type: String, callback: Callable, once: bool = false) -> void:
	if n == null:
		return
	if n is CCPhysics2D:
		n.on(type, callback)
		return
	var w: Callable
	if _COLLISION_EVENTS.has(type):
		if n is CCCollider:
			n = n.node
		var sig: String = _COLLISION_EVENTS[type]
		if n is RigidBody3D or n is RigidBody2D:
			n.contact_monitor = true
			n.max_contacts_reported = maxi(n.max_contacts_reported, 8)
		if sig.is_empty() or not n.has_signal(sig):
			push_warning("Cocos '%s' events on '%s' are not supported." % [type, n.name])
			return
		var self_ref := CCCollider.of(n)
		if type.ends_with("Contact") or type.ends_with("-contact"):
			w = func(other):
				_call(callback, [self_ref, CCCollider.of(other), CCContact2D.make(n, other) if n is CollisionObject2D else null])
		else:
			w = func(other):
				var ev := CCCollisionEvent.new()
				ev.type = type
				ev.selfCollider = self_ref
				ev.otherCollider = CCCollider.of(other)
				_call(callback, [ev])
		n.connect(sig, w, CONNECT_ONE_SHOT if once else 0)
	elif type in _NODE_INPUT_EVENTS:
		if not n is Control:
			push_warning("Cocos '%s' events on non-UI node '%s' are not supported." % [type, n.name])
			return
		w = func(e: InputEvent):
			var ev := _wrap(e, n.get_viewport_rect().size.y)
			if ev != null and type in ev.types:
				ev.type = type
				_call(callback, [ev])
		n.gui_input.connect(w, CONNECT_ONE_SHOT if once else 0)
	else:
		if not n.has_user_signal(type) and not n.has_signal(type):
			n.add_user_signal(type)
		w = func(a = null, b = null, c = null):
			_call(callback, [a, b, c])
		n.connect(type, w, CONNECT_ONE_SHOT if once else 0)
	var listeners: Array = n.get_meta(&"_cc_listeners", [])
	listeners.append([type, callback, w])
	n.set_meta(&"_cc_listeners", listeners)


static func off(n, type: String, callback: Callable = Callable()) -> void:
	if n is CCPhysics2D:
		n.off(type, callback)
		return
	if n == null or not n.has_meta(&"_cc_listeners"):
		return
	var listeners: Array = n.get_meta(&"_cc_listeners")
	for l in listeners.duplicate():
		if l[0] == type and (not callback.is_valid() or l[1] == callback):
			var sig: StringName = &"gui_input" if type in _NODE_INPUT_EVENTS else (StringName(_COLLISION_EVENTS[type]) if _COLLISION_EVENTS.has(type) else StringName(type))
			if n.is_connected(sig, l[2]):
				n.disconnect(sig, l[2])
			listeners.erase(l)


## input.on(type, callback): window-wide input, like Cocos' global input.
static func input_on(owner: Node, type: String, callback: Callable, once: bool = false) -> void:
	var root: Window = owner.get_tree().root
	var w := func(e: InputEvent):
		var ev := _wrap(e, root.get_visible_rect().size.y)
		if ev != null and type in ev.types:
			ev.type = type
			_call(callback, [ev])
	root.window_input.connect(w, CONNECT_ONE_SHOT if once else 0)
	var listeners: Array = root.get_meta(&"_cc_input", [])
	listeners.append([type, callback, w])
	root.set_meta(&"_cc_input", listeners)


static func input_off(owner: Node, type: String, callback: Callable = Callable()) -> void:
	var root: Window = owner.get_tree().root
	var listeners: Array = root.get_meta(&"_cc_input", [])
	for l in listeners.duplicate():
		if l[0] == type and (not callback.is_valid() or l[1] == callback):
			if root.window_input.is_connected(l[2]):
				root.window_input.disconnect(l[2])
			listeners.erase(l)
# ---------------------------------------------------------------------------
# Scenes, lookups and timing
# ---------------------------------------------------------------------------

## The scene a node belongs to (the root of the imported Cocos scene).
static func get_scene(owner: Node) -> Node:
	if owner == null or not owner.is_inside_tree():
		return null
	var n := owner
	while n.get_parent() != null and not (n.get_parent() is Window):
		n = n.get_parent()
	return n


## find("Canvas/Button"[, ref]): by Cocos node names, from the scene (or ref).
static func find(owner: Node, path: String, ref = null):
	var cur = ref if ref != null else get_scene(owner)
	for part in path.split("/", false):
		if cur == null:
			return null
		var next = null
		for c in cur.get_children():
			if String(c.name) == part or String(c.get_meta(&"cocos_name", "")) == part:
				next = c
				break
		cur = next
	return cur


static var _scene_paths := {}


static func _scene_path(scene_name: String) -> String:
	if _scene_paths.is_empty():
		_index_files("res://", func(path: String):
			if path.get_extension() == "scene":
				_scene_paths[path.get_file().get_basename()] = path
		)
	return _scene_paths.get(scene_name, "")


static func _index_files(dir: String, visit: Callable) -> void:
	var d := DirAccess.open(dir)
	if d == null:
		return
	for sub in d.get_directories():
		if not sub.begins_with("."):
			_index_files(dir.path_join(sub), visit)
	for f in d.get_files():
		visit.call(dir.path_join(f))


## director.loadScene(name[, onLaunched]).
static func load_scene(owner: Node, scene_name: String, callback = null) -> bool:
	var path := _scene_path(scene_name)
	if path.is_empty():
		push_error("Cocos scene '%s' not found." % scene_name)
		return false
	owner.get_tree().change_scene_to_file.call_deferred(path)
	if callback is Callable:
		_call.call_deferred(callback, [null, null])
	return true


## director.preloadScene(name[, onLoaded]).
static func preload_scene(owner: Node, scene_name: String, a = null, b = null) -> void:
	var path := _scene_path(scene_name)
	if not path.is_empty():
		ResourceLoader.load_threaded_request(path)
	var callback = b if b is Callable else a
	if callback is Callable:
		_call.call_deferred(callback, [null if not path.is_empty() else "not found", null])


static func set_paused(owner: Node, paused: bool) -> void:
	owner.get_tree().paused = paused


## director.addPersistRootNode(node): kept across scene changes.
static func persist(n: Node) -> void:
	if not n.is_inside_tree():
		n.tree_entered.connect(persist.bind(n), CONNECT_ONE_SHOT)
		return
	var root := n.get_tree().root
	if n.get_parent() != root:
		n.reparent.call_deferred(root)


static func visible_size(owner: Node) -> Vector2:
	return owner.get_viewport().get_visible_rect().size


)GD"
		   R"GD(static func design_size() -> Vector2:
	return Vector2(ProjectSettings.get_setting("display/window/size/viewport_width"), ProjectSettings.get_setting("display/window/size/viewport_height"))


static var _resources := {}


## resources.load(path, [type], callback(err, asset)): a file under a
## "resources" folder, by its path without extension.
static func resources_load(path: String, callback := Callable()):
	if _resources.is_empty():
		_index_files("res://", func(p: String):
			var i := p.find("/resources/")
			if i >= 0 and not p.get_extension() in ["meta", "import", "ts", "gd", "uid"]:
				var key := p.substr(i + 11).get_basename().to_lower()
				if not _resources.has(key) or p.get_extension() in ["scene", "prefab"]:
					_resources[key] = p
		)
	var key := path.trim_suffix("/spriteFrame").trim_suffix("/texture").to_lower()
	var res = load(_resources[key]) if _resources.has(key) else null
	if callback.is_valid():
		_call(callback, [null if res != null else "Cocos resource '%s' not found." % path, res])
	return res


## sys.localStorage.
static func local_storage() -> CCLocalStorage:
	return CCLocalStorage.new()


class CCLocalStorage extends RefCounted:
	const PATH = "user://cocos_local_storage.cfg"

	func _file() -> ConfigFile:
		var f := ConfigFile.new()
		f.load(PATH)
		return f

	func getItem(key):
		return _file().get_value("storage", str(key), null)

	func setItem(key, value) -> void:
		var f := _file()
		f.set_value("storage", str(key), str(value))
		f.save(PATH)

	func removeItem(key) -> void:
		var f := _file()
		if f.has_section_key("storage", str(key)):
			f.erase_section_key("storage", str(key))
			f.save(PATH)

	func clear() -> void:
		var f := ConfigFile.new()
		f.save(PATH)


# ---------------------------------------------------------------------------
# Rotation, scale and hierarchy
# ---------------------------------------------------------------------------

static func quat_from_euler(x: float, y: float, z: float) -> Quaternion:
	return Quaternion.from_euler(Vector3(deg_to_rad(x), deg_to_rad(y), deg_to_rad(z)))


static func quat_to_euler(q: Quaternion) -> Vector3:
	var e := q.get_euler()
	return Vector3(rad_to_deg(e.x), rad_to_deg(e.y), rad_to_deg(e.z))


static func quat_look(view: Vector3, up: Vector3 = Vector3.UP) -> Quaternion:
	return Basis.looking_at(view, up).get_rotation_quaternion()


static func _quat(a, b = null, c = null, d = null) -> Quaternion:
	return a if b == null else Quaternion(a, b, c, d)


static func get_rotation(n):
	if n is Node3D:
		return n.quaternion
	if n is CanvasItem:
		return Quaternion(Vector3.BACK, -n.rotation)
	return _plain_get(n, "rotation", Quaternion())


static func set_rotation(n, a, b = null, c = null, d = null) -> void:
	var q := _quat(a, b, c, d)
	if n is Node3D:
		n.quaternion = q
	elif n is CanvasItem:
		n.rotation = -q.get_euler().z
	elif n != null:
		_plain_set(n, "rotation", a if b == null else q)


static func get_world_rotation(n) -> Quaternion:
	if n is Node3D:
		return n.global_basis.get_rotation_quaternion()
	if n is Node2D or n is Control:
		return Quaternion(Vector3.BACK, -(n.global_rotation if n is Node2D else n.get_global_transform().get_rotation()))
	return Quaternion()


static func set_world_rotation(n, a, b = null, c = null, d = null) -> void:
	var q := _quat(a, b, c, d)
	if n is Node3D:
		n.global_basis = Basis(q) * Basis.from_scale(n.global_basis.get_scale())
	elif n is Node2D:
		n.global_rotation = -q.get_euler().z


static func get_world_scale(n) -> Vector3:
	if n is Node3D:
		return n.global_basis.get_scale()
	if n is Node2D:
		return Vector3(n.global_scale.x, n.global_scale.y, 1)
	if n is Control:
		var s: Vector2 = n.get_global_transform().get_scale()
		return Vector3(s.x, s.y, 1)
	return Vector3.ONE


static func set_world_scale(n, a, b = null, c = null) -> void:
	var v: Vector3 = Vector3(a.x, a.y, a.z if a is Vector3 else 1.0) if b == null else Vector3(a, b, c if c != null else 1.0)
	if n is Node3D:
		n.global_basis = Basis(n.global_basis.get_rotation_quaternion()) * Basis.from_scale(v)
	elif n is Node2D:
		n.global_scale = Vector2(v.x, v.y)


static func look_at(n, target, up = Vector3.UP) -> void:
	if n is Node3D and target is Vector3 and not n.global_position.is_equal_approx(target):
		n.look_at(target, up)


static func insert_child(n: Node, child: Node, index: int) -> void:
	if child.get_parent():
		child.get_parent().remove_child(child)
	n.add_child(child)
	n.move_child(child, index)


static func get_components(n, type_name: String) -> Array:
	var out := []
	if n == null:
		return out
	for c in [n] + n.get_children():
		if get_component(c, type_name) == c:
			out.append(c)
	return out


static func get_components_in_children(n, type_name: String) -> Array:
	var out := get_components(n, type_name)
	if n:
		for c in n.get_children():
			for f in get_components_in_children(c, type_name):
				if not f in out:
					out.append(f)
	return out


## addComponent(Type): a translated script is added as a child node (its
## `node` is this node); a few Cocos types get their Blazium node.
static func add_component(n, type):
	if n == null:
		return null
	if type is Script:
		var c = type.new()
		if c is Node:
			c.set_meta(&"cocos_component_host", true)
			n.add_child(c)
		return c
	var t := String(type).trim_prefix("cc.")
	if t.ends_with("Component") and t != "Component":
		t = t.trim_suffix("Component")
	if t == "Model":
		t = "MeshRenderer"
	var made: Node = null
	match t:
		"Graphics":
			return graphics(n)
		"Camera":
			made = Camera3D.new()
		"DirectionalLight":
			made = DirectionalLight3D.new()
		"SphereLight", "PointLight":
			made = OmniLight3D.new()
		"SpotLight":
			made = SpotLight3D.new()
		"ParticleSystem2D":
			made = CPUParticles2D.new()
		"ParticleSystem":
			made = CPUParticles3D.new()
		"UITransform", "UIOpacity", "Widget":
			return n
		"Label":
			made = Label.new()
		"RichText":
			made = RichTextLabel.new()
		"Sprite":
			made = TextureRect.new()
		"AudioSource":
			made = AudioStreamPlayer.new()
		"MeshRenderer":
			made = MeshInstance3D.new()
		"Animation", "SkeletalAnimation":
			made = AnimationPlayer.new()
	if made == null:
		push_warning("Cocos addComponent(%s) has no Blazium equivalent here." % t)
		return null
	n.add_child(made)
	return made


# ---------------------------------------------------------------------------
# UI properties
# ---------------------------------------------------------------------------

static func get_font_size(n) -> int:
	if n is RichTextLabel:
		return n.get_theme_font_size(&"normal_font_size")
	return n.get_theme_font_size(&"font_size") if n is Control else 0


static func set_font_size(n, size) -> void:
	if n is RichTextLabel:
		n.add_theme_font_size_override(&"normal_font_size", int(size))
	elif n is Control:
		n.add_theme_font_size_override(&"font_size", int(size))


static func get_anchor(n) -> Vector2:
	if n is Control and n.size.x > 0 and n.size.y > 0:
		return Vector2(n.pivot_offset.x / n.size.x, 1.0 - n.pivot_offset.y / n.size.y)
	return Vector2(0.5, 0.5)


static func set_anchor(n, a, b = null) -> void:
	if not n is Control:
		return
	var v: Vector2 = Vector2(a.x, a.y) if b == null else Vector2(a, b)
	var pivot := Vector2(v.x * n.size.x, (1.0 - v.y) * n.size.y)
	n.position -= pivot - n.pivot_offset
	n.pivot_offset = pivot


static func get_opacity(n) -> float:
	return n.modulate.a * 255.0 if n is CanvasItem else 255.0


static func set_opacity(n, value) -> void:
	if n is CanvasItem:
		n.modulate.a = clampf(float(value) / 255.0, 0.0, 1.0)


# ---------------------------------------------------------------------------
# Physics (2D converts Cocos' Y-up to Blazium's Y-down)
# ---------------------------------------------------------------------------

static func _v2(v) -> Vector2:
	return Vector2(v.x, -v.y)


static func apply_force(n, f, p = null, _wake = null) -> void:
	if n is RigidBody3D:
		n.apply_force(f, p if p is Vector3 else Vector3.ZERO)
	elif n is RigidBody2D:
		n.apply_force(_v2(f), (_v2(p) - n.global_position) if p != null and not p is bool else Vector2.ZERO)


static func apply_central_force(n, f, _wake = null) -> void:
	if n is RigidBody3D:
		n.apply_central_force(f)
	elif n is RigidBody2D:
		n.apply_central_force(_v2(f))


static func apply_impulse(n, i, p = null, _wake = null) -> void:
	if n is RigidBody3D:
		n.apply_impulse(i, p if p is Vector3 else Vector3.ZERO)
	elif n is RigidBody2D:
		n.apply_impulse(_v2(i), (_v2(p) - n.global_position) if p != null and not p is bool else Vector2.ZERO)


static func apply_central_impulse(n, i, _wake = null) -> void:
	if n is RigidBody3D:
		n.apply_central_impulse(i)
	elif n is RigidBody2D:
		n.apply_central_impulse(_v2(i))


static func apply_torque(n, t, _wake = null) -> void:
	if n is RigidBody3D:
		n.apply_torque(t)
	elif n is RigidBody2D:
		n.apply_torque(-float(t))


static func apply_torque_impulse(n, t, _wake = null) -> void:
	if n is RigidBody3D:
		n.apply_torque_impulse(t)
	elif n is RigidBody2D:
		n.apply_torque_impulse(-float(t))


static func set_linear_velocity(n, v) -> void:
	if n is RigidBody3D:
		n.linear_velocity = v
	elif n is CharacterBody3D:
		n.velocity = v
	elif n is RigidBody2D:
		n.linear_velocity = _v2(v)
	elif n is CharacterBody2D:
		n.velocity = _v2(v)


static func get_linear_velocity(n):
	if n is RigidBody3D:
		return n.linear_velocity
	if n is CharacterBody3D:
		return n.velocity
	if n is RigidBody2D:
		return _v2(n.linear_velocity)
	if n is CharacterBody2D:
		return _v2(n.velocity)
	return Vector3.ZERO


static func set_angular_velocity(n, v) -> void:
	if n is RigidBody3D:
		n.angular_velocity = v
	elif n is RigidBody2D:
		n.angular_velocity = -float(v)


static func get_angular_velocity(n):
	if n is RigidBody3D:
		return n.angular_velocity
	if n is RigidBody2D:
		return -n.angular_velocity
	return Vector3.ZERO


static func wake_up(n) -> void:
	if n is RigidBody3D or n is RigidBody2D:
		n.sleeping = false


static func sleep(n) -> void:
	if n is RigidBody3D or n is RigidBody2D:
		n.sleeping = true


static func clear_state(n) -> void:
	if n is RigidBody3D:
		n.linear_velocity = Vector3.ZERO
		n.angular_velocity = Vector3.ZERO
	elif n is RigidBody2D:
		n.linear_velocity = Vector2.ZERO
		n.angular_velocity = 0.0


# Cocos collision callbacks and the Blazium signals that raise them.
const _COLLISION_EVENTS = {
	"onCollisionEnter": "body_entered", "onCollisionExit": "body_exited", "onCollisionStay": "",
	"onTriggerEnter": "body_entered", "onTriggerExit": "body_exited", "onTriggerStay": "",
	"onBeginContact": "body_entered", "onEndContact": "body_exited", "onPreSolve": "", "onPostSolve": "",
	"begin-contact": "body_entered", "end-contact": "body_exited", "pre-solve": "", "post-solve": "",
}


## The collider side of a Cocos collision event (event.otherCollider.node).
class CCCollider extends RefCounted:
	var node: Node
	var attachedRigidBody: Node
	var isTrigger := false

	static func of(n) -> CCCollider:
		var c := CCCollider.new()
		c.node = n
		c.attachedRigidBody = n if (n is RigidBody3D or n is RigidBody2D) else null
		c.isTrigger = n is Area3D or n is Area2D
		return c


class CCCollisionEvent extends RefCounted:
	var type := ""
	var selfCollider: CCCollider
	var otherCollider: CCCollider
	var contacts: Array = []


# ---------------------------------------------------------------------------
# Tweens: tween(target).to(t, {props}, {easing}).call(fn).start()
# ---------------------------------------------------------------------------

static var _active_tweens: Array = []


static func tween(owner: Node, target = null) -> CCTween:
	var t := CCTween.new()
	t.owner = owner
	t.target = target
	return t


## Tween.stopAllByTarget(target).
static func tween_stop_all(target) -> void:
	for t in _active_tweens.duplicate():
		if t.target == target:
			t.stop()


)GD"
		   R"GD(class CCTween extends RefCounted:
	var owner: Node
	var target
	var _steps: Array = []
	var _tween: Tween

	func to(duration, props = {}, opts = null):
		_steps.append({"kind": "to", "d": float(duration), "p": props, "o": opts})
		return self

	func by(duration, props = {}, opts = null):
		_steps.append({"kind": "by", "d": float(duration), "p": props, "o": opts})
		return self

	func set_(props):
		_steps.append({"kind": "set", "p": props})
		return self

	func delay(seconds):
		_steps.append({"kind": "delay", "d": float(seconds)})
		return self

	func call_(callback):
		_steps.append({"kind": "call", "f": callback})
		return self

	func show():
		_steps.append({"kind": "visible", "v": true})
		return self

	func hide():
		_steps.append({"kind": "visible", "v": false})
		return self

	func removeSelf():
		_steps.append({"kind": "free"})
		return self

	func destroySelf():
		return removeSelf()

	## tween.clone(target): the same steps on another target.
	func clone(new_target = null):
		var t := CCTween.new()
		t.owner = owner
		t.target = new_target if new_target != null else target
		t._steps = _steps.duplicate(true)
		return t

	func then(other):
		_steps.append({"kind": "sub", "t": other, "n": 1})
		return self

	func sequence(a = null, b = null, c = null, d = null):
		for x in [a, b, c, d]:
			if x != null:
				_steps.append({"kind": "sub", "t": x, "n": 1})
		return self

	func parallel(a = null, b = null, c = null, d = null):
		_steps.append({"kind": "par", "ts": [a, b, c, d].filter(func(x): return x != null)})
		return self

	## repeat(n): the previous action n times; repeat(n, tween): that tween.
	func repeat(times, other = null):
		_repeat(int(times), other)
		return self

	func repeatForever(other = null):
		_repeat(0, other)
		return self

	func union():
		var inner = get_script().new()
		inner.target = target
		inner._steps = _steps
		_steps = [{"kind": "sub", "t": inner, "n": 1}]
		return self

	func _repeat(times: int, other) -> void:
		if other != null:
			_steps.append({"kind": "sub", "t": other, "n": times})
		elif not _steps.is_empty():
			var inner = get_script().new()
			inner.target = target
			inner._steps = [_steps.pop_back()]
			_steps.append({"kind": "sub", "t": inner, "n": times})

	func start():
		stop()
		if owner == null or not is_instance_valid(owner):
			return self
		_tween = owner.create_tween()
		_build(_tween, owner)
		var helper = load("res://cocos_runtime/cc.gd")
		helper._active_tweens.append(self)
		_tween.finished.connect(func(): helper._active_tweens.erase(self))
		return self

	func stop():
		if _tween and _tween.is_valid():
			_tween.kill()
		return self

	func _build(tw: Tween, tween_owner: Node) -> void:
		for s in _steps:
			match s.kind:
				"to", "by":
					var first := true
					for key in s.p:
						if not first:
							tw.parallel()
						first = false
						var state := {"from": null}
						var to_value = s.p[key]
						var relative: bool = s.kind == "by"
						var tweener := tw.tween_method(func(t: float):
							if state.from == null:
								state.from = _prop_get(key)
							var end_value = state.from + to_value if relative else to_value
							_prop_set(key, _mix(state.from, end_value, t))
						, 0.0, 1.0, maxf(s.d, 0.0001))
						_ease(tweener, s.o)
					if s.o is Dictionary and s.o.get("onComplete") is Callable:
						tw.tween_callback(s.o.onComplete)
				"set":
					tw.tween_callback(func():
						for key in s.p:
							_prop_set(key, s.p[key])
					)
				"delay":
					tw.tween_interval(maxf(s.d, 0.0))
				"call":
					tw.tween_callback(s.f)
				"visible":
					tw.tween_callback(func():
						if target is CanvasItem or target is Node3D:
							target.visible = s.v
					)
				"free":
					tw.tween_callback(func():
						if target is Node and is_instance_valid(target):
							target.queue_free()
					)
				"sub":
					var sub_tween := tween_owner.create_tween()
					if s.t.target == null:
						s.t.target = target
					s.t._build(sub_tween, tween_owner)
					sub_tween.set_loops(s.n)
					tw.tween_subtween(sub_tween)
				"par":
					var first_par := true
					for other in s.ts:
						var sub_tween := tween_owner.create_tween()
						if other.target == null:
							other.target = target
						other._build(sub_tween, tween_owner)
						if not first_par:
							tw.parallel()
						first_par = false
						tw.tween_subtween(sub_tween)

	func _prop_get(key):
		var helper = load("res://cocos_runtime/cc.gd")
		match key:
			"position":
				return helper.get_position(target)
			"scale":
				return helper.get_scale(target)
			"eulerAngles":
				return helper.get_euler(target)
			"angle":
				return helper.get_angle(target)
			"worldPosition":
				return helper.get_world_position(target)
			"opacity":
				return helper.get_opacity(target)
			"contentSize":
				return target.size
		if target is Dictionary:
			return target.get(key)
		return target.get(key) if target is Object else null

	func _prop_set(key, value) -> void:
		var helper = load("res://cocos_runtime/cc.gd")
		match key:
			"position":
				helper.set_position(target, value)
			"scale":
				helper.set_scale(target, value)
			"eulerAngles":
				helper.set_euler(target, value)
			"angle":
				helper.set_angle(target, value)
			"worldPosition":
				helper.set_world_position(target, value)
			"opacity":
				helper.set_opacity(target, value)
			"contentSize":
				target.size = value
			_:
				if target is Dictionary:
					target[key] = value
				elif target is Object:
					target.set(key, value)

	static func _mix(a, b, t: float):
		if a == null or b == null or typeof(a) != typeof(b) and not ((a is float or a is int) and (b is float or b is int)):
			return b if t >= 1.0 else a
		if a is Quaternion:
			return a.slerp(b, t)
		if a is float or a is int:
			return lerpf(a, b, t)
		return a.lerp(b, t)

	static func _ease(tweener: MethodTweener, opts) -> void:
		var name: String = opts.get("easing", "") if opts is Dictionary else (opts if opts is String else "")
		if name.is_empty() or name == "linear":
			return
		var ease := Tween.EASE_IN_OUT
		for suffix in [["InOut", Tween.EASE_IN_OUT], ["OutIn", Tween.EASE_OUT_IN], ["In", Tween.EASE_IN], ["Out", Tween.EASE_OUT]]:
			if name.ends_with(suffix[0]):
				ease = suffix[1]
				name = name.trim_suffix(suffix[0])
				break
		var trans := {"sine": Tween.TRANS_SINE, "quad": Tween.TRANS_QUAD, "cubic": Tween.TRANS_CUBIC, "quart": Tween.TRANS_QUART, "quint": Tween.TRANS_QUINT, "expo": Tween.TRANS_EXPO, "circ": Tween.TRANS_CIRC, "back": Tween.TRANS_BACK, "elastic": Tween.TRANS_ELASTIC, "bounce": Tween.TRANS_BOUNCE, "smooth": Tween.TRANS_SINE, "fade": Tween.TRANS_QUAD}
		tweener.set_trans(trans.get(name, Tween.TRANS_LINEAR)).set_ease(ease)


# ---------------------------------------------------------------------------
# JavaScript built-ins
# ---------------------------------------------------------------------------

const _NONE = &"__cc_none__"


static func _callr(callback: Callable, args: Array):
	if not callback.is_valid():
		return null
	return callback.callv(args.slice(0, callback.get_argument_count()))


static func coalesce(a, b):
	return a if a != null else b


## Object.keys / for-in: dictionary keys, or array indices.
static func keys(o) -> Array:
	if o is Dictionary:
		return o.keys()
	if o is Array:
		return range(o.size())
	return []


static func values(o) -> Array:
	if o is Dictionary:
		return o.values()
	return o if o is Array else []


static func assign(target, a = null, b = null, c = null):
	for src in [a, b, c]:
		if src is Dictionary:
			for k in src:
				if target is Dictionary:
					target[k] = src[k]
				elif target is Object:
					target.set(k, src[k])
	return target


static func array_from(x) -> Array:
	if x is String:
		var out := []
		for ch in x:
			out.append(ch)
		return out
	if x is Dictionary:
		return x.values()
	return Array(x)


static func for_each(a, callback: Callable) -> void:
	if a is Dictionary:
		for k in a.keys():
			_call(callback, [a[k], k, a])
		return
	for i in a.size():
		_call(callback, [a[i], i, a])


static func array_find(a: Array, callback: Callable):
	for i in a.size():
		if _callr(callback, [a[i], i, a]):
			return a[i]
	return null


static func array_find_index(a: Array, callback: Callable) -> int:
	for i in a.size():
		if _callr(callback, [a[i], i, a]):
			return i
	return -1


## Array.prototype.splice: removes count items at start, inserts up to four.
static func splice(a: Array, start: int, count = null, i1 = _NONE, i2 = _NONE, i3 = _NONE, i4 = _NONE) -> Array:
	if start < 0:
		start = maxi(a.size() + start, 0)
	start = mini(start, a.size())
	var n: int = a.size() - start if count == null else clampi(int(count), 0, a.size() - start)
	var removed := a.slice(start, start + n)
	for k in n:
		a.remove_at(start)
	var items := [i1, i2, i3, i4].filter(func(x): return not (x is StringName and x == _NONE))
	for k in items.size():
		a.insert(start + k, items[k])
	return removed


static func concat(o, items: Array):
	if o is String:
		var s: String = o
		for x in items:
			s += str(x)
		return s
	var r: Array = o.duplicate()
	for x in items:
		if x is Array:
			r.append_array(x)
		else:
			r.append(x)
	return r


static func join(a: Array, sep = ",") -> String:
	return str(sep).join(PackedStringArray(a.map(func(x): return str(x))))


static func sort(a: Array, compare := Callable()) -> Array:
	if compare.is_valid():
		a.sort_custom(func(x, y): return float(compare.call(x, y)) < 0.0)
	else:
		a.sort()
	return a


static func reverse(a: Array) -> Array:
	a.reverse()
	return a


static func substring(s: String, start, end = null) -> String:
	var a := clampi(int(start), 0, s.length())
	var b := s.length() if end == null else clampi(int(end), 0, s.length())
	if a > b:
		var t := a
		a = b
		b = t
	return s.substr(a, b - a)


## Vec3.toArray(out, v, offset).
static func vec_to_array(out, v, offset = 0) -> void:
	var o := int(offset)
	for i in (3 if v is Vector3 else 2):
		if out.size() <= o + i:
			out.resize(o + i + 1)
		out[o + i] = v[i]


static func is_integer(x) -> bool:
	return x is int or (x is float and x == floorf(x))
)GD"
		   R"GD(
# ---------------------------------------------------------------------------
# Materials: Cocos effect properties on Blazium materials.
# ---------------------------------------------------------------------------

## Cocos uniform names that mean the base colour / base texture.
const _MAT_COLORS = ["mainColor", "albedo", "albedoColor", "baseColor", "color", "tintColor", "diffuseColor"]
const _MAT_TEXTURES = ["mainTexture", "albedoMap", "baseColorMap", "texture", "diffuseTexture", "mainTex"]


## new Material(): a standard material until initialize() picks the effect.
static func new_material() -> Material:
	return StandardMaterial3D.new()


static func _to_color(v) -> Color:
	if v is Color:
		return v
	if v is Vector4:
		return Color(v.x, v.y, v.z, v.w)
	if v is Vector3:
		return Color(v.x, v.y, v.z)
	return Color.WHITE


## material.initialize({ effectName, defines, states }).
static func mat_init(m, info) -> void:
	if _is_rt(m) or m is AtlasTexture:
		reset_with(m, info)
		return
	if not m is BaseMaterial3D:
		if m is Object and m.has_method("initialize"):
			m.initialize(info)
		return
	var d: Dictionary = info if info is Dictionary else {}
	var effect := str(d.get("effectName", ""))
	if d.get("effectAsset") is Resource:
		effect = d["effectAsset"].resource_path.get_file().get_basename()
	m.set_meta(&"cc_effect", effect)
	if effect.contains("unlit") or effect.contains("sprite") or effect.contains("particle"):
		m.shading_mode = BaseMaterial3D.SHADING_MODE_UNSHADED
	var defines = d.get("defines", {})
	if defines is Dictionary and defines.get("USE_VERTEX_COLOR", false):
		m.vertex_color_use_as_albedo = true
	if d.get("states") is Dictionary:
		mat_override_states(m, d["states"])


## material.overridePipelineStates(states): cull, depth and blend settings.
static func mat_override_states(m, s, _pass = 0) -> void:
	if not m is BaseMaterial3D or not s is Dictionary:
		return
	var r = s.get("rasterizerState", {})
	if r is Dictionary and r.has("cullMode"):
		m.cull_mode = {"NONE": BaseMaterial3D.CULL_DISABLED, "FRONT": BaseMaterial3D.CULL_FRONT, "BACK": BaseMaterial3D.CULL_BACK}.get(str(r["cullMode"]), m.cull_mode)
	var ds = s.get("depthStencilState", {})
	if ds is Dictionary:
		if ds.get("depthTest", true) == false:
			m.no_depth_test = true
		if ds.get("depthWrite", true) == false:
			m.depth_draw_mode = BaseMaterial3D.DEPTH_DRAW_DISABLED
	var b = s.get("blendState", {})
	if b is Dictionary:
		for t in b.get("targets", []):
			if t is Dictionary and t.get("blend", false):
				m.transparency = BaseMaterial3D.TRANSPARENCY_ALPHA
				if str(t.get("blendDst", "")) == "ONE":
					m.blend_mode = BaseMaterial3D.BLEND_MODE_ADD
	var prim := str(s.get("primitive", ""))
	if prim.begins_with("LINE") or prim.begins_with("POINT"):
		m.set_meta(&"cc_primitive", prim)


## material.setProperty(name, value): the matching material property; other
## uniforms are kept on the material so getProperty returns them.
static func mat_set(m, prop: String, v, _pass = 0) -> void:
	if m == null:
		return
	if m is ShaderMaterial:
		m.set_shader_parameter(prop, rt_live(v))
		return
	if m is BaseMaterial3D:
		if prop in _MAT_COLORS:
			var c := _to_color(v)
			m.albedo_color = c
			if c.a < 1.0 and m.transparency == BaseMaterial3D.TRANSPARENCY_DISABLED:
				m.transparency = BaseMaterial3D.TRANSPARENCY_ALPHA
			return
		if prop in _MAT_TEXTURES:
			m.albedo_texture = rt_live(v)
			return
		match prop:
			"metallic":
				m.metallic = float(v)
				return
			"roughness":
				m.roughness = float(v)
				return
			"emissive", "emissiveColor":
				m.emission_enabled = true
				m.emission = _to_color(v)
				return
			"emissiveScale":
				m.emission_energy_multiplier = v.x if v is Vector3 else float(v)
				return
			"emissiveMap":
				m.emission_enabled = true
				m.emission_texture = v
				return
			"normalMap":
				m.normal_enabled = true
				m.normal_texture = v
				return
			"normalStrength":
				m.normal_scale = float(v)
				return
			"alphaThreshold":
				m.alpha_scissor_threshold = float(v)
				m.transparency = BaseMaterial3D.TRANSPARENCY_ALPHA_SCISSOR
				return
			"tilingOffset":
				m.uv1_scale = Vector3(v.x, v.y, 1)
				m.uv1_offset = Vector3(v.z, v.w, 0)
				return
	if m is Resource:
		var u: Dictionary = m.get_meta(&"cc_uniforms", {})
		u[prop] = v
		m.set_meta(&"cc_uniforms", u)
	elif m is Object and m.has_method("setProperty"):
		m.setProperty(prop, v)


## material.getProperty(name).
static func mat_get(m, prop: String, _pass = 0):
	if m is ShaderMaterial:
		return m.get_shader_parameter(prop)
	if m is BaseMaterial3D:
		if prop in _MAT_COLORS:
			return m.albedo_color
		if prop in _MAT_TEXTURES:
			return m.albedo_texture
		match prop:
			"metallic":
				return m.metallic
			"roughness":
				return m.roughness
			"emissive", "emissiveColor":
				return m.emission
			"tilingOffset":
				return Vector4(m.uv1_scale.x, m.uv1_scale.y, m.uv1_offset.x, m.uv1_offset.y)
	if m is Resource:
		return m.get_meta(&"cc_uniforms", {}).get(prop)
	if m is Object and m.has_method("getProperty"):
		return m.getProperty(prop)
	return null


## material.passes: one pass whose uniforms are the material's properties.
static func mat_passes(m) -> Array:
	if not m is Material:
		return m.passes if m is Object and "passes" in m else []
	var p := CCPass.new()
	p.material = m
	return [p]


class CCPass extends RefCounted:
	var material: Material

	func getHandle(name: String, _offset = 0, _type = 0):
		return name

	func setUniform(handle, value) -> void:
		load("res://cocos_runtime/cc.gd").mat_set(material, str(handle), value)

	func getBinding(name: String):
		return name

	func bindTexture(binding, texture, _index = 0) -> void:
		load("res://cocos_runtime/cc.gd").mat_set(material, str(binding), texture)

	func getUniform(handle, _out = null):
		return load("res://cocos_runtime/cc.gd").mat_get(material, str(handle))


static func _surface_count(n) -> int:
	if n is MeshInstance3D and n.mesh != null:
		return n.mesh.get_surface_count()
	return 1


## renderer.material / getMaterialInstance(i): a copy of its own (as in Cocos,
## changing it doesn't change other objects); sharedMaterial / getMaterial(i):
## the material as shared.
static func get_material(n, index: int = 0, shared: bool = false):
	if n == null:
		return null
	if n is CanvasItem:
		return n.material
	if not n is GeometryInstance3D:
		return n.get("material") if n is Object and "material" in n else null
	var m: Material = n.material_override
	if m == null and n is MeshInstance3D:
		m = n.get_surface_override_material(index)
		if m == null and n.mesh != null and index < n.mesh.get_surface_count():
			m = n.mesh.surface_get_material(index)
	if shared:
		return m
	var key := StringName("cc_material_instance_%d" % index)
	if m != null and n.has_meta(key) and n.get_meta(key) == m:
		return m
	m = m.duplicate() if m != null else StandardMaterial3D.new()
	_put_material(n, m, index)
	n.set_meta(key, m)
	return m


static func _put_material(n, m, index: int) -> void:
	if n is MeshInstance3D and n.material_override == null and n.mesh != null and index < n.mesh.get_surface_count():
		n.set_surface_override_material(index, m)
	elif n is GeometryInstance3D:
		n.material_override = m


## renderer.material = m / setMaterial(m, i) / sharedMaterial = m.
static func set_material(n, m, index: int = 0) -> void:
	if n == null:
		return
	if n is CanvasItem:
		n.material = m
	elif n is GeometryInstance3D:
		if n.material_override != null and index == 0:
			n.material_override = m
		else:
			_put_material(n, m, index)
		n.remove_meta(StringName("cc_material_instance_%d" % index))
	elif n is Object and "material" in n:
		n.set("material", m)


## renderer.materials / sharedMaterials.
static func get_materials(n, shared: bool = false) -> Array:
	var out := []
	for i in _surface_count(n):
		out.append(get_material(n, i, shared))
	return out


static func set_materials(n, list: Array) -> void:
	for i in list.size():
		set_material(n, list[i], i)


## builtinResMgr.get(name): Cocos' built-in textures and materials.
static func builtin_res(name: String):
	var colors := {"white-texture": Color.WHITE, "black-texture": Color.BLACK, "grey-texture": Color(0.5, 0.5, 0.5), "empty-texture": Color(0, 0, 0, 0), "default-texture": Color(1, 0, 1), "normal-texture": Color(0.5, 0.5, 1)}
	if colors.has(name):
		var img := Image.create(2, 2, false, Image.FORMAT_RGBA8)
		img.fill(colors[name])
		return ImageTexture.create_from_image(img)
	if name.ends_with("material") or name.begins_with("builtin-"):
		var m := StandardMaterial3D.new()
		if name.contains("unlit") or name.contains("sprite") or name.begins_with("ui-"):
			m.shading_mode = BaseMaterial3D.SHADING_MODE_UNSHADED
		return m
	push_warning("Cocos built-in resource '%s' has no Blazium equivalent." % name)
	return null


## primitives.box({...}) and friends: Blazium primitive meshes.
static func primitive(kind: String, a = null, b = null, c = null) -> Mesh:
	var o: Dictionary = a if a is Dictionary else {}
	match kind:
		"box":
			var m := BoxMesh.new()
			m.size = Vector3(o.get("width", 1), o.get("height", 1), o.get("length", 1))
			return m
		"sphere":
			var m := SphereMesh.new()
			var r: float = a if a is float or a is int else 0.5
			m.radius = r
			m.height = r * 2
			return m
		"plane":
			var m := PlaneMesh.new()
			m.size = Vector2(o.get("width", 10), o.get("length", 10))
			return m
		"quad":
			return QuadMesh.new()
		"cylinder", "cone":
			var m := CylinderMesh.new()
			m.top_radius = 0.0 if kind == "cone" else (a if a is float or a is int else 0.5)
			m.bottom_radius = (b if b is float or b is int else 0.5) if kind == "cylinder" else (a if a is float or a is int else 0.5)
			m.height = (c if c is float or c is int else 2.0) if kind == "cylinder" else (b if b is float or b is int else 1.0)
			return m
		"capsule":
			var m := CapsuleMesh.new()
			m.radius = a if a is float or a is int else 0.5
			m.height = (c if c is float or c is int else 2.0) + m.radius * 2
			return m
		"torus":
			var m := TorusMesh.new()
			var r: float = a if a is float or a is int else 0.4
			var t: float = b if b is float or b is int else 0.1
			m.inner_radius = r - t
			m.outer_radius = r + t
			return m
	return BoxMesh.new()


## new Float32Array(n) / new Uint8Array([...]): plain arrays, shared like JS ones.
static func new_array(a = 0) -> Array:
	if a is Array or a is PackedByteArray or a is PackedFloat32Array or a is PackedInt32Array:
		return Array(a)
	var out := []
	out.resize(int(a))
	out.fill(0)
	return out)GD"
		   R"GD(
# ---------------------------------------------------------------------------
# PhysicsSystem.instance: world settings and scene queries (3D).
# ---------------------------------------------------------------------------

static var _physics_3d = null
static var _physics_2d = null


static func physics_3d() -> CCPhysics3D:
	if _physics_3d == null:
		_physics_3d = CCPhysics3D.new()
	return _physics_3d


static func physics_2d() -> CCPhysics2D:
	if _physics_2d == null:
		_physics_2d = CCPhysics2D.new()
	return _physics_2d


## geometry.Ray: an origin and a direction.
class CCRay extends RefCounted:
	var o := Vector3()
	var d := Vector3(0, 0, -1)

	func computeHit(_out, distance: float) -> Vector3:
		return o + d.normalized() * distance


static func new_ray(ox = 0.0, oy = 0.0, oz = 0.0, dx = 0.0, dy = 0.0, dz = -1.0) -> CCRay:
	var r := CCRay.new()
	r.o = Vector3(ox, oy, oz)
	r.d = Vector3(dx, dy, dz)
	return r


## geometry.Ray.fromPoints(out, from, to).
static func ray_from_points(out, a: Vector3, b: Vector3) -> CCRay:
	var r: CCRay = out if out is CCRay else CCRay.new()
	r.o = a
	r.d = (b - a).normalized()
	return r


## camera.screenPointToRay(x, y[, out]); Cocos screen points are Y-up.
static func screen_point_to_ray(cam, x: float, y: float, out = null) -> CCRay:
	var r: CCRay = out if out is CCRay else CCRay.new()
	if cam is Camera3D:
		var p := Vector2(x, cam.get_viewport().get_visible_rect().size.y - y)
		r.o = cam.project_ray_origin(p)
		r.d = cam.project_ray_normal(p)
	return r


## camera.worldToScreen(pos): a Y-up screen point; z is the view depth.
static func world_to_screen(cam, pos: Vector3) -> Vector3:
	if cam is Camera3D:
		var p: Vector2 = cam.unproject_position(pos)
		return Vector3(p.x, cam.get_viewport().get_visible_rect().size.y - p.y, -(cam.global_transform.affine_inverse() * pos).z)
	return pos


## camera.screenToWorld(pos): z picks the depth between near (0) and far (1).
static func screen_to_world(cam, pos: Vector3) -> Vector3:
	if cam is Camera3D:
		var p := Vector2(pos.x, cam.get_viewport().get_visible_rect().size.y - pos.y)
		return cam.project_position(p, lerpf(cam.near, cam.far, clampf(pos.z, 0.0, 1.0)))
	return pos


## camera.convertToUINode(worldPos, uiNode): the point in uiNode's own space.
static func convert_to_ui_node(cam, pos: Vector3, ui_node) -> Vector3:
	var s := world_to_screen(cam, pos)
	if ui_node is CanvasItem:
		var h: float = ui_node.get_viewport_rect().size.y
		var local: Vector2 = ui_node.get_global_transform().affine_inverse() * Vector2(s.x, h - s.y)
		if ui_node is Control:
			local -= ui_node.pivot_offset
		return Vector3(local.x, -local.y, 0)
	return s


class CCRaycastResult extends RefCounted:
	var hitPoint := Vector3()
	var hitNormal := Vector3()
	var distance := 0.0
	var collider = null
	var id := 0


class CCPhysics3D extends RefCounted:
	var instance: CCPhysics3D:
		get:
			return self
	# Blazium's physics has every feature of Cocos' full backends.
	var PHYSICS_BUILTIN: bool:
		get:
			return false
	var PHYSICS_CANNON: bool:
		get:
			return false
	var PHYSICS_AMMO: bool:
		get:
			return true
	var PHYSICS_BULLET: bool:
		get:
			return true
	var PHYSICS_PHYSX: bool:
		get:
			return true
	var raycastResults: Array = []
	var raycastClosestResult := CCRaycastResult.new()
	var sweepCastResults: Array = []
	var sweepCastClosestResult := CCRaycastResult.new()
	var lineStripCastResults: Array = []
	var lineStripCastClosestResult := CCRaycastResult.new()
	var debugDrawFlags := 0
	var autoSimulation := true
	var enable := true:
		set(v):
			enable = v
			PhysicsServer3D.set_active(v)
	var allowSleep := true:
		set(v):
			allowSleep = v
			for b in _tree().root.find_children("*", "RigidBody3D", true, false):
				b.can_sleep = v
	var gravity: Vector3:
		get:
			var s := _world().space
			return PhysicsServer3D.area_get_param(s, PhysicsServer3D.AREA_PARAM_GRAVITY_VECTOR) * float(PhysicsServer3D.area_get_param(s, PhysicsServer3D.AREA_PARAM_GRAVITY))
		set(v):
			var s := _world().space
			PhysicsServer3D.area_set_param(s, PhysicsServer3D.AREA_PARAM_GRAVITY, v.length())
			if v.length() > 0:
				PhysicsServer3D.area_set_param(s, PhysicsServer3D.AREA_PARAM_GRAVITY_VECTOR, v.normalized())
	var fixedTimeStep: float:
		get:
			return 1.0 / Engine.physics_ticks_per_second
		set(v):
			Engine.physics_ticks_per_second = maxi(1, roundi(1.0 / maxf(v, 0.0001)))
	var maxSubSteps: int:
		get:
			return Engine.max_physics_steps_per_frame
		set(v):
			Engine.max_physics_steps_per_frame = maxi(1, v)

	func _tree() -> SceneTree:
		return Engine.get_main_loop()

	func _world() -> World3D:
		return _tree().root.world_3d

	func resetAccumulator(_t = 0) -> void:
		pass

	func syncSceneToPhysics() -> void:
		pass

	func _result(hit: Dictionary, origin: Vector3, id := 0) -> CCRaycastResult:
		var r := CCRaycastResult.new()
		r.hitPoint = hit.position
		r.hitNormal = hit.normal
		r.distance = origin.distance_to(hit.position)
		r.collider = CCCollider.of(hit.collider)
		r.id = id
		return r

	func _hits(from: Vector3, to: Vector3, mask: int, trigger: bool, all: bool) -> Array:
		var out := []
		var exclude: Array[RID] = []
		var state := _world().direct_space_state
		for i in (64 if all else 1):
			var q := PhysicsRayQueryParameters3D.create(from, to, mask, exclude)
			q.collide_with_areas = trigger
			var hit := state.intersect_ray(q)
			if hit.is_empty():
				break
			out.append(hit)
			exclude.append(hit.rid)
		return out

	func raycast(ray, mask = 0xffffffff, max_distance = 10000000.0, query_trigger = true) -> bool:
		raycastResults.clear()
		for hit in _hits(ray.o, ray.o + ray.d.normalized() * minf(max_distance, 100000.0), mask, query_trigger, true):
			raycastResults.append(_result(hit, ray.o))
		return not raycastResults.is_empty()

	func raycastClosest(ray, mask = 0xffffffff, max_distance = 10000000.0, query_trigger = true) -> bool:
		var hits := _hits(ray.o, ray.o + ray.d.normalized() * minf(max_distance, 100000.0), mask, query_trigger, false)
		if hits.is_empty():
			return false
		raycastClosestResult = _result(hits[0], ray.o)
		return true

	func _sweep(shape: Shape3D, rot, ray, mask, max_distance, trigger) -> CCRaycastResult:
		# cast_motion loses precision over long moves: march in short legs,
		# then cast again from just before the hit.
		var dir: Vector3 = ray.d.normalized()
		var p := PhysicsShapeQueryParameters3D.new()
		p.shape = shape
		p.collision_mask = mask
		p.collide_with_areas = trigger
		var basis := Basis(rot) if rot is Quaternion else Basis()
		var state := _world().direct_space_state
		var total := minf(max_distance, 100000.0)
		var start := 0.0
		var hit_at := -1.0
		while start < total and hit_at < 0.0:
			var leg := minf(250.0, total - start)
			p.transform = Transform3D(basis, ray.o + dir * start)
			p.motion = dir * leg
			var frac := state.cast_motion(p)
			if not frac.is_empty() and frac[1] < 1.0:
				var near := maxf(start + leg * frac[0] - 0.5, 0.0)
				p.transform = Transform3D(basis, ray.o + dir * near)
				p.motion = dir * (start + leg * frac[1] - near + 0.5)
				var fine := state.cast_motion(p)
				hit_at = near + p.motion.length() * (fine[1] if not fine.is_empty() and fine[1] < 1.0 else 1.0)
			start += leg
		if hit_at < 0.0:
			return null
		p.transform = Transform3D(basis, ray.o + dir * hit_at)
		p.motion = Vector3.ZERO
		var info := state.get_rest_info(p)
		if info.is_empty():
			return null
		var r := CCRaycastResult.new()
		r.hitPoint = info.point
		r.hitNormal = info.normal
		r.distance = hit_at
		r.collider = CCCollider.of(instance_from_id(info.collider_id))
		return r

	func _sweep_done(r: CCRaycastResult, closest: bool) -> bool:
		if closest:
			if r != null:
				sweepCastClosestResult = r
		else:
			sweepCastResults = [r] if r != null else []
		return r != null

	func _box(half_extents: Vector3) -> BoxShape3D:
		var s := BoxShape3D.new()
		s.size = half_extents * 2
		return s

	func _sphere(radius: float) -> SphereShape3D:
		var s := SphereShape3D.new()
		s.radius = radius
		return s

	func _capsule(radius: float, height: float) -> CapsuleShape3D:
		var s := CapsuleShape3D.new()
		s.radius = radius
		s.height = height + radius * 2
		return s

	func sweepBox(ray, half_extents, rot, mask = 0xffffffff, max_distance = 10000000.0, trigger = true) -> bool:
		return _sweep_done(_sweep(_box(half_extents), rot, ray, mask, max_distance, trigger), false)

	func sweepBoxClosest(ray, half_extents, rot, mask = 0xffffffff, max_distance = 10000000.0, trigger = true) -> bool:
		return _sweep_done(_sweep(_box(half_extents), rot, ray, mask, max_distance, trigger), true)

	func sweepSphere(ray, radius, mask = 0xffffffff, max_distance = 10000000.0, trigger = true) -> bool:
		return _sweep_done(_sweep(_sphere(radius), null, ray, mask, max_distance, trigger), false)

	func sweepSphereClosest(ray, radius, mask = 0xffffffff, max_distance = 10000000.0, trigger = true) -> bool:
		return _sweep_done(_sweep(_sphere(radius), null, ray, mask, max_distance, trigger), true)

	func sweepCapsule(ray, radius, height, rot, mask = 0xffffffff, max_distance = 10000000.0, trigger = true) -> bool:
		return _sweep_done(_sweep(_capsule(radius, height), rot, ray, mask, max_distance, trigger), false)

	func sweepCapsuleClosest(ray, radius, height, rot, mask = 0xffffffff, max_distance = 10000000.0, trigger = true) -> bool:
		return _sweep_done(_sweep(_capsule(radius, height), rot, ray, mask, max_distance, trigger), true)

	func _line_strip(points: Array, mask, max_distance, trigger, closest: bool) -> Array:
		var out := []
		var travelled := 0.0
		for i in points.size() - 1:
			var a: Vector3 = points[i]
			var b: Vector3 = points[i + 1]
			var seg := a.distance_to(b)
			if travelled + seg > max_distance:
				b = a + (b - a).normalized() * (max_distance - travelled)
			for hit in _hits(a, b, mask, trigger, not closest):
				var r := _result(hit, a, i)
				r.distance += travelled
				out.append(r)
			if closest and not out.is_empty():
				return out
			travelled += seg
			if travelled >= max_distance:
				break
		return out

	func lineStripCast(points: Array, mask = 0xffffffff, max_distance = 10000000.0, trigger = true) -> bool:
		lineStripCastResults = _line_strip(points, mask, max_distance, trigger, false)
		return not lineStripCastResults.is_empty()

	func lineStripCastClosest(points: Array, mask = 0xffffffff, max_distance = 10000000.0, trigger = true) -> bool:
		var r := _line_strip(points, mask, max_distance, trigger, true)
		if r.is_empty():
			return false
		lineStripCastClosestResult = r[0]
		return true)GD"
		   R"GD(
# ---------------------------------------------------------------------------
# PhysicsSystem2D.instance (Cocos 2D world points are Y-up).
# ---------------------------------------------------------------------------

class CCRaycastResult2D extends RefCounted:
	var point := Vector2()
	var normal := Vector2()
	var fraction := 0.0
	var collider = null


class CCPhysics2D extends RefCounted:
	var instance: CCPhysics2D:
		get:
			return self
	var debugDrawFlags := 0
	var autoSimulation := true
	var velocityIterations := 10
	var positionIterations := 10
	var enable := true:
		set(v):
			enable = v
			PhysicsServer2D.set_active(v)
	var allowSleep := true:
		set(v):
			allowSleep = v
			for b in _tree().root.find_children("*", "RigidBody2D", true, false):
				b.can_sleep = v
	var gravity: Vector2:
		get:
			var s := _tree().root.world_2d.space
			var g: Vector2 = PhysicsServer2D.area_get_param(s, PhysicsServer2D.AREA_PARAM_GRAVITY_VECTOR) * float(PhysicsServer2D.area_get_param(s, PhysicsServer2D.AREA_PARAM_GRAVITY))
			return Vector2(g.x, -g.y)
		set(v):
			var s := _tree().root.world_2d.space
			PhysicsServer2D.area_set_param(s, PhysicsServer2D.AREA_PARAM_GRAVITY, v.length())
			if v.length() > 0:
				PhysicsServer2D.area_set_param(s, PhysicsServer2D.AREA_PARAM_GRAVITY_VECTOR, Vector2(v.x, -v.y).normalized())
	var fixedTimeStep: float:
		get:
			return 1.0 / Engine.physics_ticks_per_second
		set(v):
			Engine.physics_ticks_per_second = maxi(1, roundi(1.0 / maxf(v, 0.0001)))
	var maxSubSteps: int:
		get:
			return Engine.max_physics_steps_per_frame
		set(v):
			Engine.max_physics_steps_per_frame = maxi(1, v)
	var _contacts := {}
	var _hooked := false

	func _tree() -> SceneTree:
		return Engine.get_main_loop()

	## raycast(p1, p2, type, mask): type Closest/Any give the first hit,
	## AllClosest/All every collider on the segment.
	func raycast(p1, p2, type = 0, mask = 0xffffffff) -> Array:
		var h := _tree().root.get_visible_rect().size.y
		var a := Vector2(p1.x, h - p1.y)
		var b := Vector2(p2.x, h - p2.y)
		var all := int(type) >= 2
		var total := a.distance_to(b)
		var out := []
		var exclude: Array[RID] = []
		var state := _tree().root.world_2d.direct_space_state
		for i in (64 if all else 1):
			var q := PhysicsRayQueryParameters2D.create(a, b, mask, exclude)
			q.collide_with_areas = true
			var hit := state.intersect_ray(q)
			if hit.is_empty():
				break
			var r := CCRaycastResult2D.new()
			r.point = Vector2(hit.position.x, h - hit.position.y)
			r.normal = Vector2(hit.normal.x, -hit.normal.y)
			r.fraction = a.distance_to(hit.position) / total if total > 0 else 0.0
			r.collider = CCCollider.of(hit.collider)
			out.append(r)
			exclude.append(hit.rid)
		return out

	func testPoint(p) -> Array:
		var h := _tree().root.get_visible_rect().size.y
		var q := PhysicsPointQueryParameters2D.new()
		q.position = Vector2(p.x, h - p.y)
		q.collide_with_areas = true
		var out := []
		for hit in _tree().root.world_2d.direct_space_state.intersect_point(q):
			out.append(CCCollider.of(hit.collider))
		return out

	## on(Contact2DType.BEGIN_CONTACT, fn): contacts between any colliders.
	func on(type: String, callback: Callable, _target = null) -> void:
		if type == "pre-solve" or type == "post-solve":
			push_warning("Cocos '%s' contact callbacks are not supported; Blazium reports contact begin and end only." % type)
			return
		if not _contacts.has(type):
			_contacts[type] = []
		_contacts[type].append(callback)
		if not _hooked:
			_hooked = true
			for n in _tree().root.find_children("*", "CollisionObject2D", true, false):
				_watch(n)
			_tree().node_added.connect(func(n):
				if n is CollisionObject2D:
					_watch(n))

	func off(type: String, callback: Callable = Callable(), _target = null) -> void:
		if not _contacts.has(type):
			return
		if callback.is_valid():
			_contacts[type].erase(callback)
		else:
			_contacts[type].clear()

	func _watch(n: CollisionObject2D) -> void:
		if n.has_meta(&"_cc_global_contacts") or not n.has_signal("body_entered"):
			return
		n.set_meta(&"_cc_global_contacts", true)
		if n is RigidBody2D:
			n.contact_monitor = true
			n.max_contacts_reported = maxi(n.max_contacts_reported, 8)
		n.connect("body_entered", func(other): _fire("begin-contact", n, other))
		n.connect("body_exited", func(other): _fire("end-contact", n, other))

	func _fire(type: String, a: Node, b: Node) -> void:
		# Two bodies that both report a contact: once per pair, as in Cocos.
		if b is RigidBody2D and b.has_meta(&"_cc_global_contacts") and a is RigidBody2D and a.get_instance_id() > b.get_instance_id():
			return
		var helper = load("res://cocos_runtime/cc.gd")
		for cb in _contacts.get(type, []).duplicate():
			helper._call(cb, [CCCollider.of(a), CCCollider.of(b), CCContact2D.make(a, b)])


# ---------------------------------------------------------------------------
# Platform, screen and profiler (sys, screen, game.canvas, profiler).
# ---------------------------------------------------------------------------

## sys.platform: a Cocos sys.Platform value.
static func platform() -> String:
	if OS.has_feature("web"):
		return "MOBILE_BROWSER" if OS.has_feature("web_android") or OS.has_feature("web_ios") else "DESKTOP_BROWSER"
	return {"Windows": "WIN32", "macOS": "MACOS", "Android": "ANDROID", "iOS": "IOS", "Linux": "LINUX"}.get(OS.get_name(), "UNKNOWN")


## sys.os: a Cocos sys.OS value.
static func os_name() -> String:
	if OS.has_feature("web_android"):
		return "Android"
	if OS.has_feature("web_ios"):
		return "iOS"
	return {"Windows": "Windows", "macOS": "OS X", "Android": "Android", "iOS": "iOS", "Linux": "Linux"}.get(OS.get_name(), "Unknown")


## new Vec4(c.x, c.y, c.z, c.w) where c may be a colour.
static func vec4(v) -> Vector4:
	if v is Color:
		return Vector4(v.r, v.g, v.b, v.a)
	if v is Vector3:
		return Vector4(v.x, v.y, v.z, 0)
	return Vector4(v.x, v.y, v.z, v.w)


## new Primitive(Primitive.PrimitiveType.X): the matching primitive mesh.
static func primitive_of(kind = 0) -> Mesh:
	return primitive(["box", "sphere", "cylinder", "cone", "capsule", "torus", "plane", "quad"][clampi(int(kind), 0, 7)])


## asset.onLoaded(): Blazium resources are ready when loaded.
static func on_loaded(a) -> void:
	if a is Object and a.has_method("onLoaded"):
		a.onLoaded()


## node.uuid / collider.uuid: a stable id string.
static func uuid_of(n) -> String:
	if n is CCCollider:
		n = n.node
	return str(n.get_instance_id()) if n is Object else ""


## slider.progress / progressBar.progress. Editor-connected slide handlers
## receive the value itself, which reads as its own progress.
static func progress_of(n) -> float:
	if n is float or n is int:
		return n
	if n is Range:
		return n.ratio
	return n.progress if n is Object and "progress" in n else 0.0


static func set_progress(n, v) -> void:
	if n is Range:
		n.ratio = v
	elif n is Object:
		n.set("progress", v)


## toggle.isChecked; toggled handlers receive the state itself.
static func is_checked(n) -> bool:
	if n is bool:
		return n
	if n is BaseButton:
		return n.button_pressed
	return bool(n.isChecked) if n is Object and "isChecked" in n else false


static func set_checked(n, v) -> void:
	if n is BaseButton:
		n.button_pressed = v
	elif n is Object:
		n.set("isChecked", v)


static func set_allow_sleep(n, v) -> void:
	if n is RigidBody3D or n is RigidBody2D:
		n.can_sleep = v
	elif n is Object:
		n.set("allowSleep", v)


## collider.setGroup / getGroup / addMask...: the body's collision layer and mask.
static func collision_bits(n, op: String, v = 0):
	if n is CCCollider:
		n = n.node
	var body = n
	while body != null and not body is CollisionObject3D and not body is CollisionObject2D:
		body = body.get_parent() if body is Node else null
	if body == null:
		return 0
	var layer := op.ends_with("Group")
	var cur: int = body.collision_layer if layer else body.collision_mask
	match op.substr(0, 3):
		"get":
			return cur
		"set":
			cur = int(v)
		"add":
			cur |= int(v)
		"rem":
			cur &= ~int(v)
	if layer:
		body.collision_layer = cur
	else:
		body.collision_mask = cur
	return cur


## node.worldMatrix / getWorldMatrix() as a Transform3D (2D nodes in Cocos' Y-up space).
static func world_matrix(n) -> Transform3D:
	if n is Node3D:
		return n.global_transform
	if n is CanvasItem:
		var t: Transform2D = n.get_global_transform()
		var h: float = n.get_viewport_rect().size.y
		return Transform3D(Basis(Vector3(t.x.x, -t.x.y, 0), Vector3(-t.y.x, t.y.y, 0), Vector3(0, 0, 1)), Vector3(t.origin.x, h - t.origin.y, 0))
	return Transform3D()


static func is_persist(n) -> bool:
	return n is Node and n.is_inside_tree() and n.get_parent() == n.get_tree().root and n != n.get_tree().current_scene


static var _screen = null
static var _profiler = null


static func screen_info() -> CCScreen:
	if _screen == null:
		_screen = CCScreen.new()
	return _screen


static func profiler() -> CCProfiler:
	if _profiler == null:
		_profiler = CCProfiler.new()
	return _profiler


## screen / game.canvas.
class CCScreen extends RefCounted:
	var resolutionScale := 1.0
	var windowSize: Vector2:
		get:
			return Vector2(DisplayServer.window_get_size())
		set(v):
			DisplayServer.window_set_size(Vector2i(v))
	var width: float:
		get:
			return windowSize.x
	var height: float:
		get:
			return windowSize.y
	var devicePixelRatio: float:
		get:
			return DisplayServer.screen_get_scale()
	var supportsFullScreen: bool:
		get:
			return true

	func fullScreen() -> bool:
		return DisplayServer.window_get_mode() in [DisplayServer.WINDOW_MODE_FULLSCREEN, DisplayServer.WINDOW_MODE_EXCLUSIVE_FULLSCREEN]

	func requestFullScreen(_a = null, _b = null) -> void:
		DisplayServer.window_set_mode(DisplayServer.WINDOW_MODE_FULLSCREEN)

	func exitFullScreen() -> void:
		DisplayServer.window_set_mode(DisplayServer.WINDOW_MODE_WINDOWED)


## profiler.showStats(): frame time, FPS and draw calls in a corner.
class CCProfiler extends RefCounted:
	var _layer: CanvasLayer

	func showStats() -> void:
		if is_instance_valid(_layer):
			return
		var tree: SceneTree = Engine.get_main_loop()
		_layer = CanvasLayer.new()
		_layer.layer = 128
		var label := Label.new()
		label.position = Vector2(8, 8)
		label.add_theme_color_override("font_outline_color", Color.BLACK)
		label.add_theme_constant_override("outline_size", 4)
		_layer.add_child(label)
		tree.root.add_child.call_deferred(_layer)
		var timer := Timer.new()
		timer.wait_time = 0.25
		timer.autostart = true
		timer.timeout.connect(func():
			label.text = "FPS %d\nFrame %.1f ms\nDraw calls %d" % [Engine.get_frames_per_second(), Performance.get_monitor(Performance.TIME_PROCESS) * 1000.0, Performance.get_monitor(Performance.RENDER_TOTAL_DRAW_CALLS_IN_FRAME)])
		_layer.add_child(timer)

	func hideStats() -> void:
		if is_instance_valid(_layer):
			_layer.queue_free()
		_layer = null

	func isShowingStats() -> bool:
		return is_instance_valid(_layer)

	var _stats: Dictionary:
		get:
			return stats

	## profiler.stats.draws.counter.value and friends.
	var stats: Dictionary:
		get:
			var v := func(x):
				var c := CCCounter.new()
				c.value = x
				return {"counter": c}
			return {
				"fps": v.call(Engine.get_frames_per_second()),
				"draws": v.call(Performance.get_monitor(Performance.RENDER_TOTAL_DRAW_CALLS_IN_FRAME)),
				"frame": v.call(Performance.get_monitor(Performance.TIME_PROCESS) * 1000.0),
				"logic": v.call(Performance.get_monitor(Performance.TIME_PROCESS) * 1000.0),
				"physics": v.call(Performance.get_monitor(Performance.TIME_PHYSICS_PROCESS) * 1000.0),
				"tricount": v.call(Performance.get_monitor(Performance.RENDER_TOTAL_PRIMITIVES_IN_FRAME)),
				"instances": v.call(Performance.get_monitor(Performance.RENDER_TOTAL_OBJECTS_IN_FRAME)),
				"textureMemory": v.call(Performance.get_monitor(Performance.RENDER_TEXTURE_MEM_USED) / 1048576.0),
				"bufferMemory": v.call(Performance.get_monitor(Performance.RENDER_BUFFER_MEM_USED) / 1048576.0),
			})GD"
		   R"GD(

# ---------------------------------------------------------------------------
# 2D contacts and scene globals.
# ---------------------------------------------------------------------------

## A profiler counter (profiler.stats.draws.counter).
class CCCounter extends RefCounted:
	var value = 0

	func human() -> String:
		return str(snappedf(float(value), 0.01))


## The contact passed to 2D contact callbacks.
class CCContact2D extends RefCounted:
	var colliderA = null
	var colliderB = null
	var disabled := false
	var disabledOnce := false
	var _a: Node
	var _b: Node

	static func make(a: Node, b: Node) -> CCContact2D:
		var c := CCContact2D.new()
		c._a = a
		c._b = b
		c.colliderA = CCCollider.of(a)
		c.colliderB = CCCollider.of(b)
		return c

	## { points, normal } in Cocos' Y-up world space.
	func getWorldManifold() -> Dictionary:
		var pts := []
		var normal := Vector2()
		for body in [_a, _b]:
			if pts.is_empty() and body is RigidBody2D:
				var other: Node = _b if body == _a else _a
				var st := PhysicsServer2D.body_get_direct_state(body.get_rid())
				if st != null:
					for i in st.get_contact_count():
						if st.get_contact_collider_id(i) == other.get_instance_id():
							pts.append(st.get_contact_local_position(i))
							normal = st.get_contact_local_normal(i) * (1.0 if body == _a else -1.0)
		if pts.is_empty() and _a is Node2D and _b is Node2D:
			pts.append((_a.global_position + _b.global_position) * 0.5)
			normal = (_b.global_position - _a.global_position).normalized()
		var h: float = _a.get_viewport_rect().size.y if _a is CanvasItem else 0.0
		var out := []
		for p in pts:
			out.append(Vector2(p.x, h - p.y))
		return {"points": out, "normal": Vector2(normal.x, -normal.y), "separations": []}

	func getManifold() -> Dictionary:
		return getWorldManifold()

	func setEnabled(v: bool) -> void:
		disabled = not v

	func isTouching() -> bool:
		return true


## scene.globals: skybox, ambient light, fog and shadows on the scene's Environment.
static func scene_globals(scene) -> CCSceneGlobals:
	var g := CCSceneGlobals.new()
	var env: Environment = null
	if scene is Node:
		var found: Array = scene.find_children("*", "WorldEnvironment", true, false)
		if found.is_empty() and scene is WorldEnvironment:
			found = [scene]
		if not found.is_empty():
			env = found[0].environment
		if env == null:
			env = Environment.new()
			env.background_mode = Environment.BG_CLEAR_COLOR
			if found.is_empty():
				var we := WorldEnvironment.new()
				we.environment = env
				scene.add_child(we)
			else:
				found[0].environment = env
	if env == null:
		env = Environment.new()
	g.scene = scene
	g.skybox = CCSkybox.new()
	g.skybox.env = env
	g.ambient = CCAmbient.new()
	g.ambient.env = env
	g.fog = CCFog.new()
	g.fog.env = env
	g.shadows = CCShadows.new()
	g.shadows.scene = scene
	return g


class CCSceneGlobals extends RefCounted:
	var scene
	var skybox
	var ambient
	var fog
	var shadows


class CCSkybox extends RefCounted:
	var env: Environment
	var useHDR := true
	var useIBL := true
	var isRGBE := false
	var enabled: bool:
		get:
			return env.background_mode == Environment.BG_SKY
		set(v):
			env.background_mode = Environment.BG_SKY if v and env.sky != null else Environment.BG_CLEAR_COLOR
	var envmap:
		get:
			return env.sky.sky_material.panorama if env.sky != null and env.sky.sky_material is PanoramaSkyMaterial else null
		set(v):
			if v is Texture2D:
				var m := PanoramaSkyMaterial.new()
				m.panorama = v
				if env.sky == null:
					env.sky = Sky.new()
				env.sky.sky_material = m
				env.background_mode = Environment.BG_SKY
				env.ambient_light_source = Environment.AMBIENT_SOURCE_SKY


class CCAmbient extends RefCounted:
	var env: Environment
	var groundAlbedo := Color(0.2, 0.2, 0.2)
	var skyColor:
		get:
			return env.ambient_light_color
		set(v):
			env.ambient_light_source = Environment.AMBIENT_SOURCE_COLOR
			env.ambient_light_color = Color(v.x, v.y, v.z) if v is Vector4 or v is Vector3 else v
	# Cocos measures sky illuminance in lux (20000 by default).
	var skyIllum: float:
		get:
			return env.ambient_light_energy * 20000.0
		set(v):
			env.ambient_light_energy = v / 20000.0


class CCFog extends RefCounted:
	var env: Environment
	var type := 0
	var fogStart := 0.0
	var fogEnd := 100.0
	var fogAtten := 5.0
	var enabled: bool:
		get:
			return env.fog_enabled
		set(v):
			env.fog_enabled = v
	var fogColor:
		get:
			return env.fog_light_color
		set(v):
			env.fog_light_color = Color(v.x, v.y, v.z) if v is Vector4 or v is Vector3 else v
	var fogDensity: float:
		get:
			return env.fog_density
		set(v):
			env.fog_density = v


class CCShadows extends RefCounted:
	var scene
	var enabled: bool:
		get:
			for l in _lights():
				if l.shadow_enabled:
					return true
			return false
		set(v):
			for l in _lights():
				l.shadow_enabled = v

	func _lights() -> Array:
		return scene.find_children("*", "Light3D", true, false) if scene is Node else []
)GD"
		   R"GD(

# ---------------------------------------------------------------------------
# cc.Graphics: Cocos' path drawing API on a Node2D child, in Cocos' Y-up space.
# ---------------------------------------------------------------------------

## The Graphics of a node, made on first use from the settings the importer
## kept. With create false, only for nodes that had a Graphics in Cocos.
static func graphics(n, create := true):
	if n is CCGraphics:
		return n
	if n is CCCollider:
		n = n.node
	if not n is Node:
		return null
	for c in n.get_children():
		if c is CCGraphics:
			return c
	var settings = null
	for comp in n.get_meta(&"cocos_components", []):
		if comp is Dictionary and comp.get("type") == "cc.Graphics":
			settings = comp.get("properties", {})
	if settings == null and not create:
		return null
	var g := CCGraphics.new()
	g.name = "Graphics"
	g.scale = Vector2(1, -1)
	if n is Control:
		g.position = n.pivot_offset
	if settings is Dictionary:
		g.lineWidth = float(settings.get("_lineWidth", 1.0))
		g.strokeColor = settings.get("_strokeColor", Color.BLACK)
		g.fillColor = settings.get("_fillColor", Color.WHITE)
		g.lineJoin = int(settings.get("_lineJoin", 2))
		g.lineCap = int(settings.get("_lineCap", 0))
		g.miterLimit = float(settings.get("_miterLimit", 10.0))
	n.add_child(g)
	n.move_child(g, 0)
	return g


class CCGraphics extends Node2D:
	var lineWidth := 1.0
	var strokeColor := Color.BLACK
	var fillColor := Color.WHITE
	var lineJoin := 2
	var lineCap := 0
	var miterLimit := 10.0
	var node: Node:
		get:
			return get_parent()
	var _paths: Array = []
	var _cur := PackedVector2Array()
	var _closed := false
	var _consumed := false
	var _cmds: Array = []

	# After stroke()/fill(), the next new path starts a fresh set (as in Cocos).
	func _begin() -> void:
		if _consumed:
			_paths.clear()
			_cur = PackedVector2Array()
			_closed = false
			_consumed = false
		_end()

	func _end() -> void:
		if _cur.size() > 0:
			_paths.append([_cur, _closed])
		_cur = PackedVector2Array()
		_closed = false

	func _last() -> Vector2:
		return _cur[_cur.size() - 1] if _cur.size() > 0 else Vector2()

	func moveTo(x: float, y: float) -> void:
		_begin()
		_cur.append(Vector2(x, y))

	func lineTo(x: float, y: float) -> void:
		_cur.append(Vector2(x, y))

	func close() -> void:
		_closed = true
		var start := _cur[0] if _cur.size() > 0 else Vector2()
		_end()
		_cur.append(start)

	func bezierCurveTo(c1x: float, c1y: float, c2x: float, c2y: float, x: float, y: float) -> void:
		var p0 := _last()
		for i in range(1, 21):
			var t := i / 20.0
			_cur.append(p0.bezier_interpolate(Vector2(c1x, c1y), Vector2(c2x, c2y), Vector2(x, y), t))

	func quadraticCurveTo(cx: float, cy: float, x: float, y: float) -> void:
		var p0 := _last()
		for i in range(1, 17):
			var t := i / 16.0
			_cur.append(p0.lerp(Vector2(cx, cy), t).lerp(Vector2(cx, cy).lerp(Vector2(x, y), t), t))

	func arc(cx: float, cy: float, r: float, start: float, end: float, counterclockwise := true) -> void:
		var sweep := end - start
		if counterclockwise:
			while sweep < 0.0:
				sweep += TAU
		else:
			while sweep > 0.0:
				sweep -= TAU
		sweep = clampf(sweep, -TAU, TAU)
		var steps := maxi(8, ceili(absf(sweep) / TAU * 64.0))
		for i in steps + 1:
			var a := start + sweep * i / steps
			_cur.append(Vector2(cx + cos(a) * r, cy + sin(a) * r))

	func ellipse(cx: float, cy: float, rx: float, ry: float) -> void:
		_begin()
		for i in 64:
			var a := TAU * i / 64.0
			_cur.append(Vector2(cx + cos(a) * rx, cy + sin(a) * ry))
		_closed = true
		_end()

	func circle(cx: float, cy: float, r: float) -> void:
		ellipse(cx, cy, r, r)

	func rect(x: float, y: float, w: float, h: float) -> void:
		_begin()
		_cur.append_array([Vector2(x, y), Vector2(x + w, y), Vector2(x + w, y + h), Vector2(x, y + h)])
		_closed = true
		_end()

	func roundRect(x: float, y: float, w: float, h: float, r: float) -> void:
		_begin()
		r = minf(r, minf(absf(w), absf(h)) * 0.5)
		var corners := [[x + w - r, y + r, -PI / 2], [x + w - r, y + h - r, 0.0], [x + r, y + h - r, PI / 2], [x + r, y + r, PI]]
		for c in corners:
			for i in 9:
				var a: float = c[2] + PI / 2 * i / 8.0
				_cur.append(Vector2(c[0] + cos(a) * r, c[1] + sin(a) * r))
		_closed = true
		_end()

	func fillRect(x: float, y: float, w: float, h: float) -> void:
		rect(x, y, w, h)
		fill()

	func _all_paths() -> Array:
		var all := _paths.duplicate()
		if _cur.size() > 0:
			all.append([_cur, _closed])
		return all

	func stroke() -> void:
		for p in _all_paths():
			var pts: PackedVector2Array = p[0]
			if p[1] and pts.size() > 2:
				pts = pts.duplicate()
				pts.append(pts[0])
			if pts.size() >= 2:
				_cmds.append([0, pts, strokeColor, maxf(lineWidth, 1.0), lineCap, lineJoin])
		_consumed = true
		queue_redraw()

	func fill() -> void:
		for p in _all_paths():
			var pts: PackedVector2Array = p[0]
			if pts.size() >= 3:
				var idx := Geometry2D.triangulate_polygon(pts)
				if idx.size() > 0:
					_cmds.append([1, pts, idx, fillColor])
		_consumed = true
		queue_redraw()

	func clear(_clean = false) -> void:
		_cmds.clear()
		_paths.clear()
		_cur = PackedVector2Array()
		_closed = false
		_consumed = false
		queue_redraw()

	func _draw() -> void:
		for c in _cmds:
			if c[0] == 0:
				var pts: PackedVector2Array = c[1]
				draw_polyline(pts, c[2], c[3], true)
				var closed := pts.size() > 2 and pts[0] == pts[pts.size() - 1]
				for i in pts.size():
					var end := not closed and (i == 0 or i == pts.size() - 1)
					# Round caps and joins; square caps extend the ends by half the width.
					if (end and c[4] == 1) or (not end and c[5] == 1):
						draw_circle(pts[i], c[3] * 0.5, c[2])
					elif end and c[4] == 2 and pts.size() >= 2:
						var other: Vector2 = pts[1] if i == 0 else pts[i - 1]
						var dir := (pts[i] - other).normalized()
						draw_line(pts[i], pts[i] + dir * c[3] * 0.5, c[2], c[3])
					elif not end and c[5] == 2:
						# Miter: fill the outer corner with the two offset edges' meeting point.
						var prev: Vector2 = pts[i - 1] if i > 0 else pts[pts.size() - 2]
						var next: Vector2 = pts[i + 1] if i + 1 < pts.size() else pts[1]
						var d1 := (pts[i] - prev).normalized()
						var d2 := (next - pts[i]).normalized()
						var n1 := Vector2(-d1.y, d1.x)
						var n2 := Vector2(-d2.y, d2.x)
						var side := 1.0 if d1.cross(d2) < 0.0 else -1.0
						var bis := (n1 + n2).normalized()
						var cosv := bis.dot(n1)
						if absf(cosv) > 0.1 and 1.0 / absf(cosv) <= miterLimit:
							var tip: Vector2 = pts[i] + bis * side * c[3] * 0.5 / cosv
							draw_colored_polygon(PackedVector2Array([pts[i], pts[i] + n1 * side * c[3] * 0.5, tip, pts[i] + n2 * side * c[3] * 0.5]), c[2])
			else:
				var colors := PackedColorArray()
				colors.resize(c[1].size())
				colors.fill(c[3])
				RenderingServer.canvas_item_add_triangle_array(get_canvas_item(), c[2], c[1], colors)


# ---------------------------------------------------------------------------
# PageView (a ScrollContainer whose content children are the pages).
# ---------------------------------------------------------------------------

static func _page_scroll(n):
	if n is CCCollider:
		n = n.node
	if n is ScrollContainer:
		return n
	if n is Node:
		var found: Array = n.find_children("*", "ScrollContainer", true, false)
		if not found.is_empty():
			return found[0]
	return null


static func page_list(n) -> Array:
	var sc = _page_scroll(n)
	if sc == null:
		return []
	return scroll_content(sc).get_children().filter(func(c): return c is Control)


static func page_set_index(n, index, _time = 0.0) -> void:
	var sc = _page_scroll(n)
	var pages := page_list(n)
	if sc == null or pages.is_empty():
		return
	var page: Control = pages[clampi(int(index), 0, pages.size() - 1)]
	sc.scroll_horizontal = int(page.position.x)
	sc.scroll_vertical = int(page.position.y)
	sc.set_meta(&"cc_page_index", clampi(int(index), 0, pages.size() - 1))


static func page_get_index(n) -> int:
	var sc = _page_scroll(n)
	var pages := page_list(n)
	if sc == null or pages.is_empty():
		return 0
	var best := 0
	var pos := Vector2(sc.scroll_horizontal, sc.scroll_vertical)
	for i in pages.size():
		if pages[i].position.distance_to(pos) < pages[best].position.distance_to(pos):
			best = i
	return best


static func page_add(n, page) -> void:
	var sc = _page_scroll(n)
	if sc != null and page is Node:
		scroll_content(sc).add_child(page)


static func page_insert(n, page, index) -> void:
	page_add(n, page)
	if page is Node and page.get_parent() != null:
		page.get_parent().move_child(page, clampi(int(index), 0, page.get_parent().get_child_count() - 1))


static func page_remove(n, page) -> void:
	if page is Node and page.get_parent() != null and page in page_list(n):
		page.get_parent().remove_child(page)
		page.queue_free()


static func page_remove_at(n, index) -> void:
	var pages := page_list(n)
	if int(index) >= 0 and int(index) < pages.size():
		page_remove(n, pages[int(index)])


static func page_clear(n) -> void:
	for p in page_list(n):
		page_remove(n, p)


## x.width / x.height for any Cocos size-like value (Size, Rect, texture, UI node).
static func get_width(v) -> float:
	if v is Vector2 or v is Vector2i:
		return v.x
	if v is Rect2 or v is Rect2i:
		return v.size.x
	if v is Texture2D or v is Image:
		return v.get_width()
	if v is Control:
		return v.size.x
	if v is Dictionary:
		return v.get("width", 0.0)
	return v.width if v is Object and "width" in v else 0.0


static func get_height(v) -> float:
	if v is Vector2 or v is Vector2i:
		return v.y
	if v is Rect2 or v is Rect2i:
		return v.size.y
	if v is Texture2D or v is Image:
		return v.get_height()
	if v is Control:
		return v.size.y
	if v is Dictionary:
		return v.get("height", 0.0)
	return v.height if v is Object and "height" in v else 0.0
)GD"
		   R"GD(

# ---------------------------------------------------------------------------
# Smaller Cocos APIs: Map, scroll offsets, audio pause, sprite and UI helpers.
# ---------------------------------------------------------------------------

## mask.graphics: the drawing that shapes a Graphics mask. Blazium clips the
## mask to its rectangle, so the drawing is kept hidden.
static func mask_graphics(n):
	var g = graphics(n)
	if g is CanvasItem:
		g.visible = false
	return g


## camera.matView: world to view space.
static func view_matrix(cam) -> Transform3D:
	return cam.global_transform.affine_inverse() if cam is Node3D else Transform3D()


static func set_ccd(n, v) -> void:
	if n is RigidBody3D or n is RigidBody2D:
		n.continuous_cd = (v if n is RigidBody3D else (RigidBody2D.CCD_MODE_CAST_SHAPE if v else RigidBody2D.CCD_MODE_DISABLED))
	elif n is Object:
		n.set("useCCD", v)


## x.destroy(): frees a node (or a component's node); assets need nothing.
static func destroy(n) -> void:
	if n is CCCollider:
		n = n.node
	if n is Node and is_instance_valid(n):
		n.queue_free()


## x.name = v: node names, asset names on resources.
static func set_node_name(n, v) -> void:
	if n is Node:
		n.name = str(v)
	elif n is Resource:
		n.resource_name = str(v)
	elif n is Object:
		n.set("name", v)


static func noop(_a = null, _b = null) -> void:
	pass


## map.set(k, v) on a Dictionary; returns the map like JS.
static func map_set(m: Dictionary, k, v) -> Dictionary:
	m[k] = v
	return m


## map.forEach((value, key) => ...).
static func map_for_each(m: Dictionary, callback: Callable) -> void:
	for k in m.keys():
		_call(callback, [m[k], k, m])


## toggleContainer.toggleItems: the toggles under it.
static func toggle_items(n) -> Array:
	if not n is Node:
		return []
	return n.find_children("*", "BaseButton", true, false)


## spriteFrame.texture / sprite.texture: the image behind a frame or node.
static func texture_of(v):
	if v is AtlasTexture:
		return v.atlas
	if v is Texture2D:
		return v
	if v is Object and "texture" in v:
		return v.texture
	return null


static func set_texture(n, t) -> void:
	t = rt_live(t)
	if n is AtlasTexture:
		n.atlas = t
		if t is Texture2D:
			n.region = Rect2(Vector2(), t.get_size())
	elif n is Object and "texture" in n:
		n.texture = t


static var _gray_shader: Shader = null


## sprite.grayscale = true: draws the sprite in gray.
static func set_grayscale(n, v) -> void:
	if not n is CanvasItem:
		if n is Object:
			n.set("grayscale", v)
		return
	if not v:
		if n.material is ShaderMaterial and n.material.get_meta(&"cc_grayscale", false):
			n.material = null
		return
	if _gray_shader == null:
		_gray_shader = Shader.new()
		_gray_shader.code = "shader_type canvas_item;\nvoid fragment() {\n\tvec4 c = texture(TEXTURE, UV) * COLOR;\n\tfloat g = dot(c.rgb, vec3(0.299, 0.587, 0.114));\n\tCOLOR = vec4(vec3(g), c.a);\n}\n"
	var m := ShaderMaterial.new()
	m.shader = _gray_shader
	m.set_meta(&"cc_grayscale", true)
	n.material = m


## uiTransform.priority = p: siblings are ordered by priority (lowest first).
static func set_priority(n, p) -> void:
	if not n is Node:
		return
	n.set_meta(&"cc_priority", float(p))
	var parent: Node = n.get_parent()
	if parent == null:
		return
	var kids := parent.get_children()
	var order := kids.duplicate()
	order.sort_custom(func(a, b):
		var pa: float = a.get_meta(&"cc_priority", 0.0)
		var pb: float = b.get_meta(&"cc_priority", 0.0)
		return pa < pb if pa != pb else kids.find(a) < kids.find(b))
	for i in order.size():
		parent.move_child(order[i], i)


## audioSource.pause() / resume(); other objects keep their own methods.
static func audio_pause(n) -> void:
	if n is AudioStreamPlayer or n is AudioStreamPlayer2D or n is AudioStreamPlayer3D:
		n.stream_paused = true
	elif n is Object and n.has_method("pause"):
		n.pause()


static func audio_resume(n) -> void:
	if n is AudioStreamPlayer or n is AudioStreamPlayer2D or n is AudioStreamPlayer3D:
		n.stream_paused = false
	elif n is Object and n.has_method("resume"):
		n.resume()


## scrollView.getScrollOffset(): how far the content has moved (Cocos' signs).
static func scroll_offset(n) -> Vector2:
	var sc = _page_scroll(n)
	return Vector2(-sc.scroll_horizontal, sc.scroll_vertical) if sc != null else Vector2()


static func max_scroll_offset(n) -> Vector2:
	var sc = _page_scroll(n)
	if sc == null:
		return Vector2()
	var content = scroll_content(sc)
	return Vector2(maxf(content.size.x - sc.size.x, 0.0), maxf(content.size.y - sc.size.y, 0.0))


## scrollView.scrollToOffset(offset[, time]).
static func scroll_to_offset(n, offset, _time = 0.0, _attenuated = true) -> void:
	var sc = _page_scroll(n)
	if sc != null:
		sc.scroll_horizontal = int(absf(offset.x))
		sc.scroll_vertical = int(absf(offset.y))
)GD"
		   R"GD(

# ---------------------------------------------------------------------------
# macro, director events, bundles, geometry tests, body types.
# ---------------------------------------------------------------------------

static var _macro = null


## macro: Cocos' engine constants and switches.
static func macro() -> CCMacro:
	if _macro == null:
		_macro = CCMacro.new()
	return _macro


class CCMacro extends RefCounted:
	var DEG := 180.0 / PI
	var RAD := PI / 180.0
	var REPEAT_FOREVER := 1 << 30
	var FLT_EPSILON := 0.0000001192092896
	var ORIENTATION_PORTRAIT := "portrait"
	var ORIENTATION_LANDSCAPE := "landscape"
	var ORIENTATION_AUTO := "auto"
	var ENABLE_MULTI_TOUCH := true
	var ENABLE_TRANSPARENT_CANVAS := false
	var ENABLE_WEBGL_ANTIALIAS := true
	var CLEANUP_IMAGE_CACHE := false
	var ENABLE_TILEDMAP_CULLING := true
	var TOUCH_TIMEOUT := 5000


## director.on(Director.EVENT_X, fn): per-frame events run on the tree's
## process frame; scene events when the current scene changes.
static func director_on(owner: Node, type: String, callback: Callable, once := false) -> void:
	var tree: SceneTree = owner.get_tree() if owner != null and owner.is_inside_tree() else Engine.get_main_loop()
	var sig := &"process_frame"
	if type.contains("scene"):
		sig = &"tree_changed"
	var w := func(_a = null): _call(callback, [])
	if type.contains("scene"):
		w = func(_a = null):
			if tree.current_scene != null and tree.current_scene.get_meta(&"_cc_scene_seen", false) == false:
				tree.current_scene.set_meta(&"_cc_scene_seen", true)
				_call(callback, [tree.current_scene])
	tree.connect(sig, w, CONNECT_ONE_SHOT if once else 0)
	var list: Array = tree.get_meta(&"_cc_director_listeners", [])
	list.append([type, callback, w, sig])
	tree.set_meta(&"_cc_director_listeners", list)


static func director_off(owner: Node, type: String, callback := Callable()) -> void:
	var tree: SceneTree = owner.get_tree() if owner != null and owner.is_inside_tree() else Engine.get_main_loop()
	var list: Array = tree.get_meta(&"_cc_director_listeners", [])
	for l in list.duplicate():
		if l[0] == type and (not callback.is_valid() or l[1] == callback):
			if tree.is_connected(l[3], l[2]):
				tree.disconnect(l[3], l[2])
			list.erase(l)


## Asset bundles: folders of the project, loaded by path like resources.load.
class CCBundle extends RefCounted:
	var name := ""
	var base := ""
	var _files := {}

	func _index() -> void:
		if not _files.is_empty():
			return
		var helper = load("res://cocos_runtime/cc.gd")
		helper._index_files(base, func(p: String):
			if not p.get_extension() in ["meta", "import", "ts", "gd", "uid"]:
				var key := p.substr(base.length() + 1).get_basename().to_lower()
				if not _files.has(key) or p.get_extension() == "tscn":
					_files[key] = p)

	func get_(path: String, _type = null):
		_index()
		var key := path.trim_suffix("/spriteFrame").trim_suffix("/texture").to_lower()
		return load(_files[key]) if _files.has(key) else null

	## load(path, [Type], callback(err, asset)).
	func load_(path, a = null, b = null):
		var cb: Callable = b if b is Callable else (a if a is Callable else Callable())
		var paths: Array = path if path is Array else [path]
		var out := []
		for p in paths:
			out.append(get_(str(p)))
		var res = out if path is Array else out[0]
		if cb.is_valid():
			load("res://cocos_runtime/cc.gd")._call(cb, [null if res != null else "Asset '%s' is not in bundle '%s'." % [path, name], res])
		return res

	## loadDir(dir, [Type], callback(err, assets)).
	func loadDir(dir: String, a = null, b = null):
		_index()
		var cb: Callable = b if b is Callable else (a if a is Callable else Callable())
		var prefix := dir.to_lower().trim_suffix("/") + "/"
		var out := []
		for k in _files.keys():
			if dir == "" or dir == "/" or k.begins_with(prefix):
				out.append(load(_files[k]))
		if cb.is_valid():
			load("res://cocos_runtime/cc.gd")._call(cb, [null, out])
		return out

	func release(_path = null, _type = null) -> void:
		pass

	func releaseAll() -> void:
		pass


static var _bundles := {}


## assetManager.getBundle(name) / loadBundle(name, cb): the project folder of that name.
static func get_bundle(bundle_name: String):
	if _bundles.has(bundle_name):
		return _bundles[bundle_name]
	var found := [""]
	if bundle_name == "resources":
		found[0] = "res://resources"
	else:
		_index_files("res://", func(p: String):
			var dir := p.get_base_dir()
			while found[0] == "" and dir.length() > 6:
				if dir.get_file() == bundle_name:
					found[0] = dir
				dir = dir.get_base_dir())
	if found[0] == "" or not DirAccess.dir_exists_absolute(found[0]):
		return null
	var b := CCBundle.new()
	b.name = bundle_name
	b.base = found[0]
	_bundles[bundle_name] = b
	return b


static func load_bundle(bundle_name, a = null, b = null):
	var cb: Callable = b if b is Callable else (a if a is Callable else Callable())
	var bundle = get_bundle(str(bundle_name).get_file())
	if cb.is_valid():
		_call(cb, [null if bundle != null else "Bundle '%s' not found." % bundle_name, bundle])
	return bundle


## geometry.intersect.*: the distance along the ray, 0 when missed.
static func ray_aabb(ray, box) -> float:
	var b: AABB = box if box is AABB else AABB()
	var hit = b.intersects_ray(ray.o, ray.d.normalized())
	return ray.o.distance_to(hit) if hit != null else 0.0


static func ray_sphere(ray, sphere) -> float:
	var c: Vector3 = sphere.center if sphere is Object else Vector3()
	var r: float = sphere.radius if sphere is Object else 0.5
	var d: Vector3 = ray.d.normalized()
	var m: Vector3 = ray.o - c
	var b := m.dot(d)
	var cc := m.dot(m) - r * r
	var disc := b * b - cc
	if disc < 0.0:
		return 0.0
	var t := -b - sqrt(disc)
	return t if t >= 0.0 else maxf(-b + sqrt(disc), 0.0)


static func ray_plane(ray, plane) -> float:
	var p: Plane = plane if plane is Plane else Plane(plane.n, plane.d)
	var hit = p.intersects_ray(ray.o, ray.d.normalized())
	return ray.o.distance_to(hit) if hit != null else 0.0


## geometry.intersect.rayModel(ray, model): against the mesh's triangles.
static func ray_model(ray, model, _opt = null) -> float:
	var mi = model
	if not mi is MeshInstance3D and mi is Node:
		var found: Array = mi.find_children("*", "MeshInstance3D", true, false)
		mi = found[0] if not found.is_empty() else null
	if not mi is MeshInstance3D or mi.mesh == null:
		return 0.0
	var inv: Transform3D = mi.global_transform.affine_inverse()
	var tm: TriangleMesh = mi.mesh.generate_triangle_mesh()
	var o: Vector3 = inv * ray.o
	var d: Vector3 = (inv.basis * ray.d).normalized()
	var hit: Dictionary = tm.intersect_ray(o, d)
	if hit.is_empty():
		return 0.0
	return ray.o.distance_to(mi.global_transform * hit.position)


## rigidBody.type = ERigidBodyType.X (DYNAMIC 1, STATIC 2, KINEMATIC 4).
static func set_type(n, t) -> void:
	if n is RigidBody3D or n is RigidBody2D:
		n.freeze = int(t) != 1
		if int(t) == 2:
			n.freeze_mode = RigidBody3D.FREEZE_MODE_STATIC if n is RigidBody3D else RigidBody2D.FREEZE_MODE_STATIC
		elif int(t) == 4:
			n.freeze_mode = RigidBody3D.FREEZE_MODE_KINEMATIC if n is RigidBody3D else RigidBody2D.FREEZE_MODE_KINEMATIC
	elif n is Object and "type" in n:
		n.set("type", t)


## uiTransform.setContentSize(w, h) / (size).
static func set_content_size(n, a, b = null) -> void:
	var s := Vector2(a.x, a.y) if b == null else Vector2(a, b)
	if n is Control:
		n.size = s
	elif n is Object and "size" in n:
		n.size = s


static func set_anchor_x(n, v) -> void:
	var a = get_anchor(n)
	set_anchor(n, Vector2(v, a.y))


static func set_anchor_y(n, v) -> void:
	var a = get_anchor(n)
	set_anchor(n, Vector2(a.x, v))


## Quat.rotationTo(out, from, to): the shortest rotation between two directions.
static func quat_rotation_to(a: Vector3, b: Vector3) -> Quaternion:
	var u := a.normalized()
	var v := b.normalized()
	var d := u.dot(v)
	if d > 0.999999:
		return Quaternion.IDENTITY
	if d < -0.999999:
		var axis := Vector3.RIGHT.cross(u)
		if axis.length() < 0.000001:
			axis = Vector3.UP.cross(u)
		return Quaternion(axis.normalized(), PI)
	return Quaternion(u, v)


## new SpriteFrame(): a frame whose texture is set afterwards.
static func new_sprite_frame() -> AtlasTexture:
	return AtlasTexture.new()


## bundle.load(path, [Type], cb).
static func bundle_load(b, path, t = null, cb = null):
	if b is CCBundle:
		return b.load_(path, t, cb)
	if b is Object and b.has_method("load"):
		return b.call("load", path, t, cb)
	return null
)GD"
		   R"GD(

# ---------------------------------------------------------------------------
# Render textures: a SubViewport sharing the scene's 3D world. Converted .rt
# assets are placeholders of the right size; the live texture replaces them.
# ---------------------------------------------------------------------------

static var _rt_viewports := {}


static func _rt_key(t) -> String:
	return t.resource_path if t.resource_path != "" else "rt_%d" % t.get_instance_id()


static func _is_rt(t) -> bool:
	return t is Texture2D and t.has_meta(&"cc_render_texture")


## new RenderTexture(): sized by reset()/initialize() or a camera.
static func new_render_texture() -> Texture2D:
	var t := PlaceholderTexture2D.new()
	t.size = Vector2(512, 512)
	t.set_meta(&"cc_render_texture", true)
	return t


static func _rt_viewport(t) -> SubViewport:
	var key := _rt_key(t)
	if _rt_viewports.has(key) and is_instance_valid(_rt_viewports[key]):
		return _rt_viewports[key]
	var vp := SubViewport.new()
	vp.name = "RenderTexture_" + key.get_file().get_basename().validate_node_name()
	vp.size = Vector2i(maxi(1, int(t.get_width())), maxi(1, int(t.get_height())))
	vp.render_target_update_mode = SubViewport.UPDATE_ALWAYS
	var tree: SceneTree = Engine.get_main_loop()
	tree.root.add_child.call_deferred(vp)
	_rt_viewports[key] = vp
	t.set_meta(&"cc_viewport", vp)
	return vp


## The texture to draw with: the live one for a render texture.
static func rt_live(t):
	if _is_rt(t):
		return _rt_viewport(t).get_texture()
	if t is AtlasTexture and _is_rt(t.atlas):
		t.atlas = _rt_viewport(t.atlas).get_texture()
	return t


## rt.reset({ width, height }) / rt.initialize(...); spriteFrame.reset({ rect... }).
static func reset_with(t, info) -> void:
	var d: Dictionary = info if info is Dictionary else {}
	if _is_rt(t):
		var w := int(d.get("width", t.get_width()))
		var h := int(d.get("height", t.get_height()))
		if t is PlaceholderTexture2D:
			t.size = Vector2(w, h)
		if t.has_meta(&"cc_viewport") and is_instance_valid(t.get_meta(&"cc_viewport")):
			t.get_meta(&"cc_viewport").size = Vector2i(w, h)
	elif t is AtlasTexture:
		var r = d.get("rect")
		if r is Rect2:
			t.region = r
	elif t is ImageTexture:
		t.set_image(Image.create(maxi(1, int(d.get("width", 1))), maxi(1, int(d.get("height", 1))), false, Image.FORMAT_RGBA8))
	elif t is Object and t.has_method("reset"):
		t.reset(info)


## camera.targetTexture = rt: a copy of the camera draws into the texture's
## viewport, following the original; the original stops drawing to the screen.
static func set_target_texture(cam, t) -> void:
	if not cam is Node:
		return
	var old = cam.get_meta(&"cc_rt_camera") if cam.has_meta(&"cc_rt_camera") else null
	if is_instance_valid(old):
		old.queue_free()
	cam.set_meta(&"cc_target_texture", t)
	if t == null:
		return
	if not cam is Camera3D:
		push_warning("Cocos UI cameras that render into a texture keep drawing to the screen ('%s')." % cam.name)
		return
	var vp := _rt_viewport(t)
	var c := Camera3D.new()
	c.name = "RenderTextureCamera"
	c.projection = cam.projection
	c.fov = cam.fov
	c.size = cam.size
	c.near = cam.near
	c.far = cam.far
	c.keep_aspect = cam.keep_aspect
	c.cull_mask = cam.cull_mask
	c.environment = cam.environment
	c.attributes = cam.attributes
	vp.add_child.call_deferred(c)
	c.ready.connect(func(): c.make_current(), CONNECT_ONE_SHOT)
	cam.set_meta(&"cc_rt_camera", c)
	var tree: SceneTree = Engine.get_main_loop()
	var follow := func():
		if is_instance_valid(cam) and is_instance_valid(c) and cam.is_inside_tree() and c.is_inside_tree():
			c.global_transform = cam.global_transform
	tree.process_frame.connect(follow)
	c.tree_exiting.connect(func():
		if tree.process_frame.is_connected(follow):
			tree.process_frame.disconnect(follow))
	if cam.is_inside_tree():
		_hand_off_view(cam)
	else:
		cam.ready.connect(func(): _hand_off_view(cam), CONNECT_ONE_SHOT)


## A camera drawing into a texture leaves the screen to a camera that doesn't.
static func _hand_off_view(cam: Camera3D) -> void:
	if not cam.is_inside_tree():
		return
	for other in cam.get_tree().root.find_children("*", "Camera3D", true, false):
		if other != cam and not other.has_meta(&"cc_target_texture") and other.get_viewport() == cam.get_viewport():
			other.make_current()
			return
	cam.current = false


## spriteFrame.originalSize / rect / offset / rotated: frames are textures
## (an AtlasTexture for a region of an atlas).
static func frame_original_size(f) -> Vector2:
	if f is AtlasTexture:
		return f.region.size + f.margin.size
	if f is Texture2D:
		return f.get_size()
	return _plain_get(f, "originalSize", Vector2())


static func frame_rect(f) -> Rect2:
	if f is AtlasTexture:
		return f.region
	if f is Texture2D:
		return Rect2(Vector2(), f.get_size())
	return _plain_get(f, "rect", Rect2())


static func frame_offset(f):
	if f is AtlasTexture:
		return f.margin.position
	if f is Texture2D:
		return Vector2()
	return _plain_get(f, "offset", Vector2())


static func frame_inset(f, key: String) -> float:
	if f is NinePatchRect:
		return float(f.get({"insetTop": "patch_margin_top", "insetBottom": "patch_margin_bottom", "insetLeft": "patch_margin_left", "insetRight": "patch_margin_right"}[key]))
	if f is Texture2D:
		return 0.0
	return float(_plain_get(f, key, 0.0))


static func frame_rotated(f) -> bool:
	if f is Texture2D:
		return false
	return bool(_plain_get(f, "rotated", false))


## new Texture2D(): an empty texture for reset() and uploadData().
static func new_texture() -> ImageTexture:
	return ImageTexture.create_from_image(Image.create(1, 1, false, Image.FORMAT_RGBA8))


## texture.uploadData(rgba): Cocos' rows run bottom-up.
static func texture_upload(t, data, _level = 0, _layer = 0) -> void:
	if not t is ImageTexture:
		return
	var w: int = t.get_width()
	var h: int = t.get_height()
	var bytes := PackedByteArray(data)
	if bytes.size() < w * h * 4:
		return
	var img := Image.create_from_data(w, h, false, Image.FORMAT_RGBA8, bytes.slice(0, w * h * 4))
	img.flip_y()
	t.update(img)


static var _director_root = null


## director.root: the parts scripts read (device capabilities and formats).
static func director_root() -> CCDirectorRoot:
	if _director_root == null:
		_director_root = CCDirectorRoot.new()
	return _director_root


class CCDirectorRoot extends RefCounted:
	var device := CCDevice.new()
	var batcher2D := CCBatcher2D.new()
	var frameTime: float:
		get:
			return Engine.get_main_loop().root.get_process_delta_time() if Engine.get_main_loop() else 0.0


## director.root.batcher2D.getFirstRenderCamera(node): the screen-sized UI camera.
class CCBatcher2D extends RefCounted:
	func getFirstRenderCamera(_node = null):
		var cam := CCRenderCamera.new()
		var tree: SceneTree = Engine.get_main_loop()
		cam.width = tree.root.get_visible_rect().size.x
		cam.height = tree.root.get_visible_rect().size.y
		return cam


class CCRenderCamera extends RefCounted:
	var width := 0.0
	var height := 0.0


class CCDevice extends RefCounted:
	var swapchainFormat := 0
	var capabilities := {"clipSpaceSignY": 1.0, "clipSpaceMinZ": -1.0, "screenSpaceSignY": 1.0, "maxTextureSize": 16384}
	var memoryStatus := {"textureSize": 0, "bufferSize": 0}

	var numDrawCalls: int:
		get:
			return int(Performance.get_monitor(Performance.RENDER_TOTAL_DRAW_CALLS_IN_FRAME))
	var numTris: int:
		get:
			return int(Performance.get_monitor(Performance.RENDER_TOTAL_PRIMITIVES_IN_FRAME))
	var numInstances: int:
		get:
			return int(Performance.get_monitor(Performance.RENDER_TOTAL_OBJECTS_IN_FRAME))

	func hasFeature(_feature) -> bool:
		return true


static func get_target_texture(cam):
	return cam.get_meta(&"cc_target_texture") if cam is Node and cam.has_meta(&"cc_target_texture") else null


## Scenes using render textures: cameras with a target, and sprites and
## materials showing one.
static func bind_render_textures(scene: Node) -> void:
	if scene == null:
		return
	var nodes: Array = [scene]
	nodes.append_array(scene.find_children("*", "", true, false))
	for n in nodes:
		if n.has_meta(&"cc_target_texture") and not n.has_meta(&"cc_rt_camera"):
			set_target_texture(n, n.get_meta(&"cc_target_texture"))
		if n is CanvasItem and "texture" in n:
			var t = n.get("texture")
			if _is_rt(t) or (t is AtlasTexture and _is_rt(t.atlas)):
				n.set("texture", rt_live(t))
		if n is GeometryInstance3D:
			var mats := [n.material_override]
			if n is MeshInstance3D:
				for i in n.get_surface_override_material_count():
					mats.append(n.get_surface_override_material(i))
				if n.mesh != null:
					for i in n.mesh.get_surface_count():
						mats.append(n.mesh.surface_get_material(i))
			for m in mats:
				if m is BaseMaterial3D and _is_rt(m.albedo_texture):
					m.albedo_texture = rt_live(m.albedo_texture)


## rt.readPixels(x, y, w, h): RGBA bytes of the last frame (Cocos' rows run bottom-up).
static func rt_read_pixels(t, x = 0, y = 0, w = -1, h = -1, _buffer = null) -> Array:
	var tex = rt_live(t)
	if not tex is Texture2D:
		return []
	var img: Image = tex.get_image()
	if img == null:
		return []
	img.convert(Image.FORMAT_RGBA8)
	img.flip_y()
	var rw: int = img.get_width() if int(w) < 0 else int(w)
	var rh: int = img.get_height() if int(h) < 0 else int(h)
	return Array(img.get_region(Rect2i(int(x), int(y), rw, rh)).get_data())
)GD";
}
