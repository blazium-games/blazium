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
		REGEX, // /pattern/flags, kept as "flags/pattern".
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

// Whether a "/" after this token starts a regular expression, not a division.
bool _regex_can_follow(const Toks &p_toks) {
	if (p_toks.size() == 0) {
		return true;
	}
	const Tok &k = p_toks[p_toks.size() - 1];
	if (k.type == Tok::PUNCT) {
		return k.s != ")" && k.s != "]" && k.s != "}" && k.s != "++" && k.s != "--";
	}
	return k.type == Tok::IDENT && (k.s == "return" || k.s == "case" || k.s == "typeof" || k.s == "in" || k.s == "of");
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
		int regex_end = -1;
		if (c == '/' && _regex_can_follow(out)) {
			bool in_class = false;
			for (int j = i + 1; j < len && src[j] != '\n'; j++) {
				if (src[j] == '\\') {
					j++;
				} else if (src[j] == '[') {
					in_class = true;
				} else if (src[j] == ']') {
					in_class = false;
				} else if (src[j] == '/' && !in_class) {
					regex_end = j;
					break;
				}
			}
		}
		if (regex_end > 0) {
			int j = regex_end + 1;
			while (j < len && _is_ident_char(src[j])) {
				j++;
			}
			t.type = Tok::REGEX;
			t.s = src.substr(regex_end + 1, j - regex_end - 1) + "/" + src.substr(i + 1, regex_end - i - 1);
			i = j;
		} else if (_is_ident_start(c)) {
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
		REGEX,
		BAD,
	};
	Kind kind = BAD;
	String s; // Name / literal / operator.
	LocalVector<int> kids;
	int depth = 1; // Of the tree below, with this node.
	LocalVector<String> params; // LAMBDA parameters; OBJECT keys.
	LocalVector<String> types; // LAMBDA parameter types.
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
	int start_pos;
	LocalVector<String> lambda_types; // Of the parameters read last.

	// Emitted code by node. Several attempts at one statement emit the same
	// parts: without this, a chain of calls costs exponential time and the
	// statements in its lambdas are counted more than once.
	HashMap<String, String> emitted;
	// "i++" inside a larger expression runs as a line of its own before or after
	// it, when the statement allows that (hoist) and nothing makes it optional.
	bool hoist = false;
	int conditional_depth = 0;
	LocalVector<String> lines_before;
	LocalVector<String> lines_after;

	Parser(const Toks &p_t, int p_start, int p_end) :
			t(p_t), pos(p_start), end_pos(p_end), start_pos(p_start) {}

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
		lambda_types.clear();
		while (!failed && !accept(")")) {
			const bool rest = accept("...");
			if (peek().type != Tok::IDENT) {
				return false;
			}
			r_params.push_back(peek().s);
			pos++;
			accept("?");
			String type;
			if (accept(":")) {
				const int from = pos;
				skip_type();
				for (int q = from; q < pos; q++) {
					type += t[q].s;
				}
			}
			lambda_types.push_back(rest ? "..." + type : type);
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
		nodes[n].types = lambda_types;
		lambda_types.clear();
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
		if (k.type == Tok::REGEX) {
			pos++;
			return add(Expr::REGEX, k.s);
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
				lambda_types.clear();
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
				nodes[o].params.push_back(key.s); // Numeric keys too: CC.at() finds them either way.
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

const char *GD_KEYWORDS[] = { "if", "elif", "else", "for", "while", "match", "break", "continue", "pass", "return", "class", "class_name", "extends", "is", "in", "as", "self", "signal", "func", "static", "const", "enum", "var", "breakpoint", "preload", "await", "yield", "assert", "void", "not", "and", "or", "super", "when", "PI", "TAU", "INF", "NAN", "node", "CC", "trait", "namespace", "struct", nullptr };

bool _is_gd_keyword(const String &s) {
	for (int i = 0; GD_KEYWORDS[i]; i++) {
		if (s == GD_KEYWORDS[i]) {
			return true;
		}
	}
	return false;
}

// Global functions the generated code calls by name.
bool _is_gd_function(const String &p_name) {
	for (const char *name : { "range", "len", "load", "char", "ord", "convert", "is_instance_of", "Color8", "assert", "type_exists", "print_debug", "print_stack", "get_stack", "inst_to_dict", "dict_to_inst" }) {
		if (p_name == name) {
			return true;
		}
	}
	return Variant::has_utility_function(p_name);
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
		for (const char *extra : { "__preload", "update", "lateUpdate", "onLoad", "start", "onEnable", "onDisable", "onDestroy" }) {
			names.erase(extra); // Lifecycle names are fine (Node has none of them).
		}
	}
	return names;
}

struct Ctx {
	HashMap<String, String> members; // TS member/method name -> GDScript name.
	HashMap<String, String> member_types; // TS member name -> TS type text.
	HashMap<String, String> method_types; // TS method name -> TS return type.
	HashSet<String> methods;
	HashMap<String, String> user_classes; // Other translated classes -> GDScript expression.
	// What translated classes declare, themselves or in a base class: member ->
	// type, and "method()" -> what it returns. Empty types are not known.
	HashMap<String, HashMap<String, String>> class_members;
	HashMap<String, int> base_params; // Method of a base script -> how many parameters it has.
	HashSet<String> base_rest; // Those that end with "...rest".
	HashMap<String, String> enum_names; // Enums that had to be renamed.
	HashSet<String> cocos_names; // Imported from 'cc'.
	HashSet<String> optional_members; // "x?: T" of the interfaces: may be missing.
	HashMap<String, String> super_names; // super.x() of a base class merged into this one.
	bool script_base = false; // The class extends another translated class.
	bool is_component = false;
	bool in_static = false; // There is no "self".
	HashSet<String> module_vars; // Of module_names: variables, not functions.
	String self_path; // The script being generated.
	HashMap<String, String> range_vars; // Loop variable -> the array whose indices it takes.

	// The loops around the current statement (within its function).
	struct Loop {
		bool is_switch = false; // The one-pass loop that lets "break" leave a switch.
		String continue_flag; // Switch: set when "continue" is meant for the loop around it.
		LocalVector<String> before_continue; // What JavaScript runs on "continue".
	};
	LocalVector<Loop> loops;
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
	bool in_scope(const String &p_gd) const {
		for (const HashMap<String, String> &scope : scopes) {
			for (const KeyValue<String, String> &kv : scope) {
				if (kv.value == p_gd) {
					return true;
				}
			}
		}
		return false;
	}
	String declare(const String &p_ts) {
		String g = p_ts.replace("$", "S_");
		while (_is_gd_keyword(g) || members.has(g) || _reserved_members().has(g) || _is_gd_function(g)) {
			g += "_";
		}
		// GDScript has no shadowing: an inner "x" needs a name of its own.
		const String base = g;
		for (int n = 2; in_scope(g); n++) {
			g = base + "_" + itos(n);
		}
		scopes[scopes.size() - 1][p_ts] = g;
		local_types.erase(g);
		range_vars.erase(g);
		return g;
	}
	void push_scope() { scopes.push_back(HashMap<String, String>()); }
	// p_same_block: the scope had no GDScript block of its own, so its names
	// stay taken in the block around it.
	void pop_scope(bool p_same_block = false) {
		const HashMap<String, String> last(scopes[scopes.size() - 1]);
		scopes.remove_at(scopes.size() - 1);
		if (p_same_block) {
			for (const KeyValue<String, String> &kv : last) {
				scopes[scopes.size() - 1]["\x01" + kv.value] = kv.value;
			}
		}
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
	s = s.replace("\\\r\n", "").replace("\\\n", "").replace("\r", "").replace("\n", "\\n").replace("\\0", "").replace("\\$", "$").replace("\\`", "`");
	return "\"" + s + "\"";
}

// Cocos node methods that are distinctive enough to rewrite on any receiver.
bool _is_component_method(const String &m) {
	return m == "getComponent" || m == "getComponentInChildren" || m == "getComponents" || m == "getComponentsInChildren" || m == "addComponent";
}

bool _is_node_method(const String &m) {
	static const char *names[] = { "rotate", "setParent", "getParent", "getChildren", "translate", "setPosition", "getPosition", "setScale", "getScale", "setRotationFromEuler", "addChild", "removeFromParent", "destroy", "getChildByName", "setSiblingIndex", "getWorldPosition", "setWorldPosition", "removeAllChildren", "destroyAllChildren", "setRotation", "getRotation", "lookAt", "setWorldRotation", "getWorldRotation", "getWorldScale", "setWorldScale", "getChildByPath", "insertChild", "getSiblingIndex", "isChildOf", "setWorldRotationFromEuler", nullptr };
	for (int i = 0; names[i]; i++) {
		if (m == names[i]) {
			return true;
		}
	}
	return _is_component_method(m);
}

String _decorator_type(const String &p_args, bool &r_array);

// A TypeScript type annotation reduced to a name; arrays keep their "[]":
// "Label", "number", "any[]", "Map", "object", "function". Empty if unknown.
String _type_name(const String &p_ts) {
	String ts = p_ts.strip_edges();
	if (ts.begins_with("(") && ts.contains("=>")) {
		return "function";
	}
	if (ts.contains("|") && !ts.contains("(") && !ts.contains("<")) {
		String kept;
		for (const String &part : ts.split("|")) {
			const String s = part.strip_edges();
			if (s == "null" || s == "undefined" || s.is_empty()) {
				continue;
			}
			if (!kept.is_empty()) {
				return String(); // A real union.
			}
			kept = s;
		}
		ts = kept;
	}
	if (ts.ends_with("[]")) {
		return ts.trim_prefix("cc.").trim_prefix("dragonBones.");
	}
	if (ts.begins_with("Array<") || ts.begins_with("ReadonlyArray<")) {
		return ts.get_slicec('<', 1).get_slicec('>', 0).trim_prefix("cc.") + "[]";
	}
	if (ts.begins_with("[")) {
		return "any[]";
	}
	if (ts.begins_with("{") || ts.begins_with("Record<")) {
		return "object";
	}
	if (ts == "any" || ts == "unknown" || ts == "void") {
		return String();
	}
	if (ts == "Function") {
		return "function";
	}
	return ts.get_slicec('<', 0).strip_edges().trim_prefix("cc.").trim_prefix("math.").trim_prefix("dragonBones.");
}

// GDScript copies these; JavaScript shares and changes them in place.
bool _is_value_type(const String &p_type) {
	return p_type == "Vec2" || p_type == "Vec3" || p_type == "Vec4" || p_type == "Color" || p_type == "Quat" || p_type == "Size" || p_type == "Rect" || p_type == "Mat4";
}

bool _is_vector_type(const String &p_type) {
	return p_type == "Vec2" || p_type == "Vec3" || p_type == "Vec4" || p_type == "Size";
}

// The Blazium classes a Cocos type is imported as. A member that none of them
// has is a Cocos API without a mapping: a TODO rather than a runtime error.
Vector<StringName> _native_classes(const String &p_type) {
	static const char *map[][3] = {
		{ "Node", "Node3D", "Control" },
		{ "Label", "Label", "" },
		{ "RichText", "RichTextLabel", "" },
		{ "Button", "BaseButton", "" },
		{ "Toggle", "BaseButton", "" },
		{ "EditBox", "LineEdit", "" },
		{ "Slider", "Slider", "" },
		{ "ProgressBar", "Range", "" },
		{ "ScrollView", "ScrollContainer", "" },
		{ "PageView", "ScrollContainer", "" },
		{ "UITransform", "Control", "" },
		{ "UIOpacity", "CanvasItem", "" },
		{ "Widget", "Control", "" },
		{ "Layout", "Control", "" },
		{ "Mask", "Control", "" },
		{ "Sprite", "TextureRect", "Sprite2D" },
		{ "Camera", "Camera3D", "Camera2D" },
		{ "DirectionalLight", "DirectionalLight3D", "" },
		{ "SphereLight", "OmniLight3D", "" },
		{ "SpotLight", "SpotLight3D", "" },
		{ "MeshRenderer", "MeshInstance3D", "" },
		{ "SkinnedMeshRenderer", "MeshInstance3D", "" },
		{ "RigidBody", "RigidBody3D", "" },
		{ "RigidBody2D", "RigidBody2D", "" },
		{ "Canvas", "Control", "" },
		{ "Collider", "CollisionObject3D", "" },
		{ "BoxCollider", "CollisionObject3D", "" },
		{ "SphereCollider", "CollisionObject3D", "" },
		{ "CapsuleCollider", "CollisionObject3D", "" },
		{ "CylinderCollider", "CollisionObject3D", "" },
		{ "MeshCollider", "CollisionObject3D", "" },
		{ "PlaneCollider", "CollisionObject3D", "" },
		{ "Collider2D", "CollisionObject2D", "" },
		{ "BoxCollider2D", "CollisionObject2D", "" },
		{ "CircleCollider2D", "CollisionObject2D", "" },
		{ "PolygonCollider2D", "CollisionObject2D", "" },
		{ "AudioSource", "AudioStreamPlayer", "" },
		{ "Animation", "AnimationPlayer", "" },
		{ "SkeletalAnimation", "AnimationPlayer", "" },
		{ "ParticleSystem", "CPUParticles3D", "" },
		{ "ParticleSystem2D", "CPUParticles2D", "" },
	};
	Vector<StringName> out;
	const String type = p_type.ends_with("Component") && p_type != "Component" ? p_type.trim_suffix("Component") : p_type;
	for (const auto &m : map) {
		if (type == m[0]) {
			out.push_back(m[1]);
			if (m[2][0]) {
				out.push_back(m[2]);
			}
		}
	}
	return out;
}

// Helper functions that return nothing: a lambda must not "return" them.
const HashSet<String> &_void_helpers() {
	static HashSet<String> names;
	if (names.is_empty()) {
		for (const String &l : CocosScript::helper_source().split("\n")) {
			if (l.begins_with("static func ") && l.contains("-> void:")) {
				names.insert("CC." + l.trim_prefix("static func ").get_slicec('(', 0));
			}
		}
	}
	return names;
}

// Members of the helper's own objects (PhysicsSystem, events...).
const HashSet<String> &_helper_members() {
	static HashSet<String> names;
	if (names.is_empty()) {
		for (const String &l : CocosScript::helper_source().split("\n")) {
			if (l.begins_with("\tvar ") || l.begins_with("\tfunc ")) {
				names.insert(l.strip_edges().get_slicec(' ', 1).get_slicec(':', 0).get_slicec('(', 0));
			}
		}
	}
	return names;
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
		{ "Label", "fontSize", "CC.get_font_size(%s)", "CC.set_font_size(%s, %v)" },
		{ "UITransform", "contentSize", "%s.size", "CC.set_content_size(%s, %v)" },
		{ "UITransform", "width", "%s.size.x", "CC.set_width(%s, %v)" },
		{ "UITransform", "height", "%s.size.y", "CC.set_height(%s, %v)" },
		{ "UITransform", "anchorPoint", "CC.get_anchor(%s)", "CC.set_anchor(%s, %v)" },
		{ "UIOpacity", "opacity", "CC.get_opacity(%s)", "CC.set_opacity(%s, %v)" },
		{ "AudioSource", "volume", "%s.volume_linear", "%s.volume_linear = %v" },
		{ "AudioSource", "clip", "%s.stream", "%s.stream = %v" },
		{ "AudioSource", "playing", "%s.playing", "%s.playing = %v" },
		{ "RigidBody", "linearDamping", "%s.linear_damp", "%s.linear_damp = %v" },
		{ "RigidBody", "angularDamping", "%s.angular_damp", "%s.angular_damp = %v" },
		{ "RigidBody", "mass", "%s.mass", "%s.mass = %v" },
		{ "RigidBody", "linearVelocity", "%s.linear_velocity", "%s.linear_velocity = %v" },
		{ "RigidBody", "angularVelocity", "%s.angular_velocity", "%s.angular_velocity = %v" },
		{ "RigidBody", "useGravity", "(%s.gravity_scale != 0.0)", "%s.gravity_scale = 1.0 if %v else 0.0" },
		{ "RigidBody", "isKinematic", "CC.is_body_type(%s, 4)", "CC.set_type(%s, 4 if %v else 1)" },
		{ "RigidBody", "isStatic", "CC.is_body_type(%s, 2)", "CC.set_type(%s, 2 if %v else 1)" },
		{ "RigidBody", "isDynamic", "CC.is_body_type(%s, 1)", "CC.set_type(%s, 1 if %v else 2)" },
		{ "RigidBody2D", "linearVelocity", "CC.get_linear_velocity(%s)", "CC.set_linear_velocity(%s, %v)" },
		{ "RigidBody2D", "angularVelocity", "CC.get_angular_velocity(%s)", "CC.set_angular_velocity(%s, %v)" },
		{ "RigidBody2D", "gravityScale", "%s.gravity_scale", "%s.gravity_scale = %v" },
		{ "Camera", "fov", "%s.fov", "%s.fov = %v" },
		{ "Camera", "orthoHeight", "CC.get_ortho_height(%s)", "CC.set_ortho_height(%s, %v)" },
		{ "Camera", "near", "%s.near", "%s.near = %v" },
		{ "Camera", "far", "%s.far", "%s.far = %v" },
		{ "AudioSource", "loop", "CC.get_loop(%s)", "CC.set_loop(%s, %v)" },
		{ "SphereLight", "size", "%s.light_size", "%s.light_size = %v" },
		{ "SphereLight", "luminance", "(%s.light_energy * 1700.0)", "%s.light_energy = (%v) / 1700.0" },
		{ "SpotLight", "luminance", "(%s.light_energy * 1700.0)", "%s.light_energy = (%v) / 1700.0" },
		{ "DirectionalLight", "illuminance", "(%s.light_energy * 65000.0)", "%s.light_energy = (%v) / 65000.0" },
		{ "SphereLight", "range", "%s.omni_range", "%s.omni_range = %v" },
		{ "PointLight", "range", "%s.omni_range", "%s.omni_range = %v" },
		{ "SpotLight", "size", "%s.light_size", "%s.light_size = %v" },
		{ "SpotLight", "range", "%s.spot_range", "%s.spot_range = %v" },
		{ "SpotLight", "spotAngle", "(%s.spot_angle * 2.0)", "%s.spot_angle = (%v) / 2.0" },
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
	bool plain_index = false; // Assigning to "a[i].x": elements are read in place.

	Emitter(Parser &p_p, Ctx &p_c) :
			p(p_p), c(p_c) {}

	String fail() {
		ok = false;
		return String();
	}

	const Expr &n(int id) const { return p.nodes[id]; }

	bool is_this_node(int id) const {
		const Expr &e = n(id);
		return e.kind == Expr::MEMBER && e.s == "node" && n(e.kids[0]).kind == Expr::THIS && !_own_node();
	}
	// A class that isn't a component can have a field called "node".
	bool _own_node() const { return !c.is_component && c.members.has("node"); }

	// The translated class whose member "x" is in "<id>.x": that of the value, or
	// the class itself for a static one. Empty if it isn't known.
	String receiver_class(int id) {
		const Expr &e = n(id);
		if (e.kind == Expr::THIS) {
			return String();
		}
		if (e.kind == Expr::IDENT && c.class_members.has(e.s) && c.local(e.s).is_empty()) {
			return e.s;
		}
		const String type = type_of(id);
		return c.class_members.has(type) ? type : String();
	}
	// Whether an "a.b" is a member that a translated class declares. It comes
	// before everything Cocos has under that name.
	bool is_user_member(int id) {
		const Expr &e = n(id);
		if (e.kind != Expr::MEMBER) {
			return false;
		}
		const Expr &recv = n(e.kids[0]);
		if (recv.kind == Expr::IDENT && recv.s == c.class_name && c.local(recv.s).is_empty()) {
			return false; // The class' own static members have their own case.
		}
		const String owner = receiver_class(e.kids[0]);
		return !owner.is_empty() && c.class_members[owner].has(e.s);
	}
	String emit_user_member(int id) {
		const Expr &e = n(id);
		const Expr &recv = n(e.kids[0]);
		const String *cls = recv.kind == Expr::IDENT && c.local(recv.s).is_empty() ? c.user_classes.getptr(recv.s) : nullptr;
		return (cls ? *cls : emit(e.kids[0])) + "." + gd_member_name_of(e.s);
	}

	// An expression that is safe to evaluate twice (a?.b becomes "a.b if a").
	bool is_pure(int id) const {
		const Expr &e = n(id);
		if (e.kind == Expr::IDENT || e.kind == Expr::THIS) {
			return true;
		}
		if (e.kind == Expr::INDEX) {
			return is_pure(e.kids[0]) && (is_pure(e.kids[1]) || n(e.kids[1]).kind == Expr::NUM || n(e.kids[1]).kind == Expr::STR);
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

	bool global_class(const String &p_name) const {
		return c.local(p_name).is_empty() && !c.module_names.has(p_name);
	}

	// Best-effort Cocos type of an expression ("Label", "ProgressBar"...).
	HashMap<int, String> known_types;
	String type_of(int id) {
		const Expr::Kind kind = n(id).kind;
		if (kind != Expr::MEMBER && kind != Expr::CALL) {
			return find_type(id);
		}
		// Long chains ask for the type of each part several times.
		if (const String *known = known_types.getptr(id)) {
			return *known;
		}
		const String type = find_type(id);
		known_types[id] = type;
		return type;
	}
	String find_type(int id) {
		const Expr &e = n(id);
		switch (e.kind) {
			case Expr::NUM:
				return "number";
			case Expr::BOOL:
				return "boolean";
			case Expr::ARRAY:
				return "any[]";
			case Expr::OBJECT:
				return "object";
			case Expr::LAMBDA:
				return "function";
			case Expr::NEW:
				return e.s == "Array" ? String("any[]") : e.s.trim_prefix("cc.").trim_prefix("math.");
			case Expr::POSTFIX:
			case Expr::PREFIX:
				return "number";
			case Expr::UNARY:
				return e.s == "!" ? String("boolean") : (e.s == "await" ? String() : String("number"));
			case Expr::TERNARY: {
				const String a = type_of(e.kids[1]);
				return a == type_of(e.kids[2]) ? a : String();
			}
			case Expr::BINARY: {
				if (e.s == "==" || e.s == "===" || e.s == "!=" || e.s == "!==" || e.s == "<" || e.s == ">" || e.s == "<=" || e.s == ">=" || e.s == "in" || e.s == "instanceof") {
					return "boolean";
				}
				const String a = type_of(e.kids[0]);
				const String b = type_of(e.kids[1]);
				if (e.s == "&&" || e.s == "||" || e.s == "??") {
					return a == b ? a : String();
				}
				if (e.s == "+") {
					return a == "string" || b == "string" ? String("string") : (a == "number" && b == "number" ? a : String());
				}
				return "number"; // The other operators only take numbers.
			}
			default:
				break;
		}
		if (e.kind == Expr::MEMBER || (e.kind == Expr::CALL && n(e.kids[0]).kind == Expr::MEMBER)) {
			const Expr &member = e.kind == Expr::MEMBER ? e : n(e.kids[0]);
			const String owner = receiver_class(member.kids[0]);
			if (!owner.is_empty()) {
				if (const String *type = c.class_members[owner].getptr(e.kind == Expr::MEMBER ? member.s : member.s + "()")) {
					return *type;
				}
			}
			if (member.kids[0] >= 0 && n(member.kids[0]).kind != Expr::THIS && type_of(member.kids[0]) == "object" && member.s != "hasOwnProperty" && member.s != "toString") {
				return String(); // Its keys only look like Cocos properties.
			}
		}
		if (e.kind == Expr::MEMBER && n(e.kids[0]).kind == Expr::THIS) {
			if (e.s == "node" && !_own_node()) {
				return "Node";
			}
			const String *ts = c.member_types.getptr(e.s);
			if (!ts) {
				return String();
			}
			if ((ts->contains("{") || ts->contains("(")) && !ts->contains("=>")) {
				bool arr = false;
				const String dt = _decorator_type(*ts, arr);
				return arr ? dt + "[]" : dt;
			}
			return _type_name(*ts);
		}
		if (e.kind == Expr::INDEX) {
			const String at = type_of(e.kids[0]);
			const String item = at.ends_with("[]") ? at.trim_suffix("[]").trim_prefix("cc.").trim_prefix("dragonBones.") : String();
			return item == "any" ? String() : item;
		}
		if (e.kind == Expr::IDENT) {
			const String l = c.local(e.s);
			const String *ts = !l.is_empty() ? c.local_types.getptr(l) : (c.module_names.has(e.s) ? c.member_types.getptr("\x01" + e.s) : nullptr);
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
			if (m == "toFixed" || m == "toString" || m == "replaceAll" || m == "trimStart" || m == "trimEnd" || m == "stringify" || m == "fromCharCode" || m == "join" || m == "substring" || m == "substr" || m == "toUpperCase" || m == "toLowerCase" || m == "trim" || m == "padStart" || m == "padEnd" || m == "charAt") {
				return "string";
			}
		}
		if (e.kind == Expr::CALL && n(e.kids[0]).kind == Expr::IDENT) {
			const String &fn = n(e.kids[0]).s;
			static const char *results[][2] = { { "String", "string" }, { "Number", "number" }, { "parseInt", "number" }, { "parseFloat", "number" }, { "isNaN", "boolean" }, { "isValid", "boolean" }, { "v2", "Vec2" }, { "v3", "Vec3" }, { "color", "Color" }, { "quat", "Quat" }, { "find", "Node" }, { "randomRange", "number" }, { "randomRangeInt", "number" }, { "clamp", "number" }, { "clamp01", "number" }, { "lerp", "number" }, { "toRadian", "number" }, { "toDegree", "number" } };
			if (global(fn)) {
				for (const auto &res : results) {
					if (fn == res[0]) {
						return res[1];
					}
				}
			}
			return String();
		}
		if (e.kind == Expr::CALL && n(e.kids[0]).kind == Expr::MEMBER) {
			const Expr &callee = n(e.kids[0]);
			const String &m = callee.s;
			const Expr &r = n(callee.kids[0]);
			if (r.kind == Expr::THIS) {
				const String *ts = c.method_types.getptr(m);
				return ts ? _type_name(*ts) : String();
			}
			if (r.kind == Expr::IDENT && global(r.s) && (r.s == "Math" || r.s == "math" || r.s == "Date" || r.s == "performance")) {
				return "number";
			}
			static const char *results[][2] = { { "getPosition", "Vec3" }, { "getWorldPosition", "Vec3" }, { "getScale", "Vec3" }, { "getWorldScale", "Vec3" }, { "getRotation", "Quat" }, { "getWorldRotation", "Quat" }, { "getLocation", "Vec2" }, { "getUILocation", "Vec2" }, { "getDelta", "Vec2" }, { "getUIDelta", "Vec2" }, { "getPreviousLocation", "Vec2" }, { "getStartLocation", "Vec2" }, { "getUIStartLocation", "Vec2" }, { "getChildByName", "Node" }, { "getChildByPath", "Node" }, { "getParent", "Node" }, { "getChildren", "Node[]" }, { "split", "string[]" }, { "indexOf", "number" }, { "lastIndexOf", "number" }, { "findIndex", "number" }, { "charCodeAt", "number" }, { "includes", "boolean" }, { "startsWith", "boolean" }, { "endsWith", "boolean" }, { "has", "boolean" }, { "hasOwnProperty", "boolean" }, { "some", "boolean" }, { "every", "boolean" }, { "map", "any[]" }, { "getComponents", "any[]" }, { "getComponentsInChildren", "any[]" }, { "keys", "any[]" }, { "values", "any[]" }, { "splice", "any[]" }, { "getLocationX", "number" }, { "getLocationY", "number" }, { "getDeltaX", "number" }, { "getDeltaY", "number" }, { "getSiblingIndex", "number" }, { "lengthSqr", "number" }, { "dot", "number" } };
			for (const auto &res : results) {
				if (m == res[0]) {
					return res[1];
				}
			}
			const String recv = type_of(callee.kids[0]);
			if (m == "clone" || (recv.ends_with("[]") && (m == "filter" || m == "concat" || m == "slice" || m == "sort" || m == "reverse"))) {
				return recv;
			}
			if (recv.ends_with("[]") && (m == "pop" || m == "shift" || m == "find")) {
				const String item = recv.trim_suffix("[]");
				return item == "any" ? String() : item;
			}
			if (recv == "string" && (m == "replace" || m == "slice" || m == "repeat" || m == "concat")) {
				return "string";
			}
			if (_is_value_type(recv) && (m == "add" || m == "subtract" || m == "multiplyScalar" || m == "normalize" || m == "lerp" || m == "negative" || m == "set")) {
				return recv;
			}
			if (_is_value_type(recv) && m == "length") {
				return "number";
			}
			return String();
		}
		if (e.kind == Expr::MEMBER) {
			static const char *results[][2] = { { "position", "Vec3" }, { "worldPosition", "Vec3" }, { "scale", "Vec3" }, { "worldScale", "Vec3" }, { "eulerAngles", "Vec3" }, { "worldRotation", "Quat" }, { "color", "Color" }, { "node", "Node" }, { "parent", "Node" }, { "children", "Node[]" }, { "anchorPoint", "Vec2" }, { "length", "number" }, { "width", "number" }, { "height", "number" }, { "activeInHierarchy", "boolean" }, { "active", "boolean" }, { "enabled", "boolean" } };
			for (const auto &res : results) {
				if (e.s == res[0]) {
					return res[1];
				}
			}
			if (_is_value_type(type_of(e.kids[0])) && e.s.length() == 1) {
				return "number";
			}
			const Expr &r = n(e.kids[0]);
			if (r.kind == Expr::IDENT && (r.s == "Vec2" || r.s == "Vec3") && global(r.s)) {
				return r.s;
			}
			if (r.kind == Expr::IDENT && c.enums.has(r.s)) {
				return "number";
			}
			if (r.kind == Expr::IDENT && r.s == "Math") {
				return "number";
			}
		}
		return String();
	}

	// A condition with JavaScript's idea of true: empty arrays and objects and
	// zero vectors are true there and false in GDScript.
	String emit_cond(int id) {
		const Expr &e = n(id);
		if (e.kind == Expr::BINARY && (e.s == "&&" || e.s == "||")) {
			const String a = emit_cond(e.kids[0]);
			p.conditional_depth++;
			const String b = emit_cond(e.kids[1]);
			p.conditional_depth--;
			return "(" + a + (e.s == "&&" ? " and " : " or ") + b + ")";
		}
		if (e.kind == Expr::UNARY && e.s == "!") {
			return "not (" + emit_cond(e.kids[0]) + ")";
		}
		const String code = emit(id);
		if (e.kind == Expr::NULLV || e.kind == Expr::NUM) {
			return code;
		}
		const String ts = type_of(id);
		if (ts.ends_with("[]") || ts == "object" || ts.begins_with("Map") || _is_value_type(ts)) {
			return "(" + code + " != null)";
		}
		if (ts.is_empty() || ts == "Set") {
			return "CC.truthy(" + code + ")";
		}
		return code;
	}

	// "a || b" and "a && b" give one of the operands, not a boolean.
	String emit_logical_value(int id) {
		const Expr &e = n(id);
		const bool is_or = e.s == "||";
		if (type_of(e.kids[0]) == "boolean" && type_of(e.kids[1]) == "boolean") {
			return emit_cond(id);
		}
		const String a = emit(e.kids[0]);
		p.conditional_depth++;
		const String b = emit(e.kids[1]);
		p.conditional_depth--;
		if (is_pure(e.kids[0])) {
			const String cond = emit_cond(e.kids[0]);
			return is_or ? "(" + a + " if " + cond + " else " + b + ")" : "(" + b + " if " + cond + " else " + a + ")";
		}
		if (b.contains("\n") || b.contains("await ")) {
			return fail();
		}
		return String(is_or ? "CC.js_or(" : "CC.js_and(") + a + ", func(): return " + b + ")";
	}

	// The text JavaScript makes of a value when it is added to a string.
	String emit_text(int id) {
		return type_of(id) == "string" ? emit(id) : "CC.text(" + emit(id) + ")";
	}

	// JavaScript divides numbers as floats: 5 / 2 is 2.5.
	String emit_divisor(int id) {
		const Expr &e = n(id);
		const String code = emit(id);
		if (e.kind == Expr::NUM) {
			return code.is_valid_int() ? code + ".0" : code;
		}
		return "float(" + code + ")";
	}

	// In-place vector method m as the value it leaves in the vector; empty if unknown.
	String vector_method(const String &p_type, const String &m, const String &p_recv, const Expr &p_call) {
		const int argc = p_call.kids.size() - 1;
		auto a = [&](int k) { return emit(p_call.kids[k]); };
		if (m == "set" && argc == 1) {
			return a(1);
		}
		if (m == "set" && argc >= 2) {
			if (p_type == "Color") {
				return "Color8(" + args(p_call) + ")";
			}
			if (p_type == "Quat") {
				return argc == 4 ? "Quaternion(" + args(p_call) + ")" : String();
			}
			if (p_type == "Rect") {
				return argc == 4 ? "Rect2(" + args(p_call) + ")" : String();
			}
			const int want = p_type == "Vec3" ? 3 : (p_type == "Vec4" ? 4 : 2);
			String v = args(p_call);
			for (int k = argc; k < want; k++) {
				v += ", 0";
			}
			return argc > want ? String() : String(want == 3 ? "Vector3(" : (want == 4 ? "Vector4(" : "Vector2(")) + v + ")";
		}
		if (m == "normalize" && argc == 0) {
			return p_recv + ".normalized()";
		}
		if (m == "transformMat4" && argc == 1 && p_type == "Vec3") {
			return "(" + a(1) + " * " + p_recv + ")";
		}
		if (m == "transformQuat" && argc == 1 && p_type == "Vec3") {
			return "(" + a(1) + " * " + p_recv + ")";
		}
		if (!_is_vector_type(p_type)) {
			return m == "lerp" && argc == 2 ? p_recv + ".lerp(" + args(p_call) + ")" : String();
		}
		if ((m == "add" || m == "subtract" || m == "multiply" || m == "divide" || m == "multiplyScalar" || m == "scale") && argc == 1) {
			const char *op = m == "add" ? " + " : (m == "subtract" ? " - " : (m == "divide" ? " / " : " * "));
			return "(" + p_recv + op + a(1) + ")";
		}
		if ((m == "negative" || m == "negate") && argc == 0) {
			return "(-" + p_recv + ")";
		}
		if (m == "lerp" && argc == 2) {
			return p_recv + ".lerp(" + args(p_call) + ")";
		}
		if (m == "cross" && argc == 1 && p_type == "Vec3") {
			return p_recv + ".cross(" + a(1) + ")";
		}
		return String();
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
		const String type = type_of(id);
		return type.begins_with("Tween") && !type.ends_with("[]");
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
				out += (out.is_empty() ? "" : " + ") + String("CC.text(") + code + ")";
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
		if (e.kind == Expr::IDENT) {
			if (const String *cls = c.user_classes.getptr(e.s)) {
				return *cls; // The script: also finds the classes that extend it.
			}
		}
		return _quote(type_text(id));
	}

	String type_text(int id) {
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
			return "CC.get_component(" + obj + ", " + type_name(call.kids[1]) + ")";
		}
		if (m == "getComponentInChildren" && argc == 1) {
			return "CC.get_component_in_children(" + obj + ", " + type_name(call.kids[1]) + ")";
		}
		if (m == "addChild" && argc == 1) {
			return "CC.set_parent(" + args(call) + ", " + obj + ")"; // Also moves a node that has a parent.
		}
		if (m == "removeFromParent") {
			return "CC.remove_from_parent(" + obj + ")";
		}
		if (m == "destroy") {
			const String ts = obj == "node" ? String("Node") : type_of(n(call.kids[0]).kids[0]);
			const bool component = c.user_classes.has(ts) || (ts != "Node" && !_native_classes(ts).is_empty());
			return String(component ? "CC.destroy_component(" : "CC.destroy(") + obj + ")"; // Assets are freed when unreferenced.
		}
		if (m == "getChildByName" && argc == 1) {
			return "CC.child(" + obj + ", " + args(call) + ")";
		}
		if (m == "setSiblingIndex" && argc == 1) {
			return "CC.set_sibling_index(" + obj + ", " + args(call) + ")";
		}
		if (m == "removeAllChildren" || m == "destroyAllChildren") {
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
			return "CC.set_parent(" + obj + ", " + args(call) + ")";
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
			return "CC.child(" + obj + ", " + args(call) + ")";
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
			return String(m == "getComponents" ? "CC.get_components(" : "CC.get_components_in_children(") + obj + ", " + type_name(call.kids[1]) + ")";
		}
		if (m == "addComponent" && argc == 1) {
			const Expr &ty = n(call.kids[1]);
			if (ty.kind == Expr::IDENT && c.imports.has(ty.s)) {
				return "CC.add_component(" + obj + ", " + c.imports[ty.s] + ")";
			}
			return "CC.add_component(" + obj + ", " + type_name(call.kids[1]) + ")";
		}
		return fail();
	}

	// Whether "return <code>" is valid: calls that return nothing are not values.
	static bool _returns_value(const String &p_code) {
		if (p_code.contains("\n")) {
			return false;
		}
		const String fn = p_code.get_slicec('(', 0);
		if (_void_helpers().has(fn)) {
			return false;
		}
		static const char *voids[] = { "print", "prints", "push_warning", "push_error", "set_process", "queue_free", nullptr };
		for (int i = 0; voids[i]; i++) {
			if (fn == voids[i]) {
				return false;
			}
		}
		return !p_code.begins_with("get_tree().") && !p_code.contains(" = ");
	}

	String emit_call(int id) {
		const Expr &call = n(id);
		const Expr &callee = n(call.kids[0]);
		const int argc = call.kids.size() - 1;

		if (callee.kind == Expr::MEMBER) {
			const String m = callee.s;
			const int recv = callee.kids[0];
			const Expr &r = n(recv);

			if (r.kind == Expr::IDENT && r.s == "super") {
				if (const String *merged = c.super_names.getptr(m)) {
					return *merged + "(" + args(call) + ")";
				}
				if (!c.script_base || !c.methods.has(m)) {
					return "CC.noop()"; // Cocos' own Component method.
				}
				return "super." + c.members[m] + "(" + args(call) + ")";
			}
			if (r.kind == Expr::REGEX || type_of(recv) == "RegExp") {
				if ((m == "test" || m == "exec") && argc == 1) {
					return emit(recv) + "." + m + "(" + args(call) + ")";
				}
				return fail();
			}
			if (is_user_member(call.kids[0])) {
				return emit_user_member(call.kids[0]) + "(" + args(call) + ")";
			}
			if (r.kind != Expr::THIS && type_of(recv) == "object" && m != "hasOwnProperty" && m != "toString") {
				return "CC.prop(" + emit(recv) + ", " + _quote(m) + ").call(" + args(call) + ")"; // A function in an object.
			}
			if (r.kind != Expr::THIS && c.user_classes.has(type_of(recv)) && !_is_component_method(m) && m != "on" && m != "off" && m != "once" && m != "emit" && m != "destroy") {
				return emit(recv) + "." + gd_member_name_of(m) + "(" + args(call) + ")"; // Another translated class.
			}
			if (r.kind == Expr::IDENT && c.user_classes.has(r.s) && global_class(r.s)) {
				return emit(recv) + "." + gd_member_name_of(m) + "(" + args(call) + ")"; // Its static function.
			}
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
					return "CC.at(" + o + ", " + args(call) + ")";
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
					return argc == 1 && type_of(call.kids[1]) == "number" ? "print(CC.text(" + args(call) + "))" : String(argc > 1 ? "prints(" : "print(") + args(call) + ")";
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
					// Whole results are integers, so they work as text, keys and cases.
					if ((m == "floor" || m == "ceil") && argc == 1) {
						return String(m == "floor" ? "floori(" : "ceili(") + args(call) + ")";
					}
					if (m == "round" && argc == 1) {
						return "floori(" + args(call) + " + 0.5)"; // Halves go up, also below zero.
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
						return "CC.load_scene(" + a + ")";
					}
					if (m == "preloadScene" && argc >= 1) {
						return "CC.preload_scene(" + a + ")";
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
						return String("CC.set_paused(") + (m == "pause" ? "true" : "false") + ")";
					}
					if (m == "isPaused" && argc == 0) {
						return "CC.paused";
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
					if (m == "emit" && argc >= 1 && argc <= 4) {
						return "CC.director_emit(" + args(call) + ")";
					}
					return fail();
				}
				if (ns == "game") {
					if ((m == "pause" || m == "resume") && argc == 0) {
						return String("CC.set_paused(") + (m == "pause" ? "true" : "false") + ")";
					}
					if (m == "isPaused" && argc == 0) {
						return "CC.paused";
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
					return "CC.get_component(node, " + type_name(call.kids[1]) + ")";
				}
				if (m == "getComponentInChildren" && argc == 1) {
					return "CC.get_component_in_children(node, " + type_name(call.kids[1]) + ")";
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
				if (m == "destroy" && argc == 0 && c.is_component) {
					return "CC.destroy_component(self)";
				}
				if (const String *held = c.members.getptr(m)) {
					return "CC.call_fn(" + *held + ", [" + args(call) + "])"; // A callback kept in a field.
				}
				return fail();
			}
			// Value types: changed in place in JavaScript, new values in GDScript.
			if (_is_value_type(type_of(recv))) {
				const String ts = type_of(recv);
				if (m == "lengthSqr" && argc == 0) {
					return emit(recv) + ".length_squared()";
				}
				if (m == "dot" && argc == 1) {
					return emit(recv) + ".dot(" + args(call) + ")";
				}
				if (m == "angle" && argc == 1) {
					return emit(recv) + ".angle_to(" + args(call) + ")";
				}
				if (m == "strictEquals" && argc == 1) {
					return "(" + emit(recv) + " == " + args(call) + ")";
				}
				const String o = emit(recv);
				const String v = vector_method(ts, m, o, call);
				if (!v.is_empty()) {
					const bool temporary = r.kind == Expr::CALL || r.kind == Expr::NEW;
					if (!temporary) {
						// The variable changes too: do that on a line before.
						if (!p.hoist || p.conditional_depth > 0 || !(r.kind == Expr::IDENT || (r.kind == Expr::MEMBER && n(r.kids[0]).kind == Expr::THIS)) || o.contains("(")) {
							return fail();
						}
						p.lines_before.push_back(o + " = " + v);
						return o;
					}
					return v;
				}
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
				return "CC.text(" + emit(recv) + ")";
			}
			if (m == "push" && argc >= 1) {
				if (argc > 1) {
					return "CC.push(" + emit(recv) + ", [" + args(call) + "])";
				}
				return emit(recv) + ".append(" + args(call) + ")";
			}
			if (m == "replace" && argc == 2) {
				return "CC.str_replace(" + emit(recv) + ", " + args(call) + ")";
			}
			if (m == "replaceAll" && argc == 2) {
				return emit(recv) + ".replace(" + args(call) + ")";
			}
			if (m == "match" && argc == 1 && (n(call.kids[1]).kind == Expr::REGEX || type_of(call.kids[1]) == "RegExp")) {
				return emit(call.kids[1]) + ".match_(" + emit(recv) + ")";
			}
			if (m == "split" && argc == 1) {
				return "CC.split(" + emit(recv) + ", " + args(call) + ")";
			}
			if (m == "slice" && argc <= 2) {
				return "CC.slice(" + emit(recv) + (argc ? ", " + args(call) : String()) + ")";
			}
			if ((m == "getTime" || m == "valueOf") && argc == 0 && type_of(recv) == "Date") {
				return emit(recv);
			}
			if (m == "playOneShot" && argc >= 1) {
				return "CC.play_one_shot(" + emit(recv) + ", " + args(call) + ")";
			}
			if ((m == "convertToNodeSpaceAR" || m == "convertToWorldSpaceAR") && argc == 1) {
				return String(m == "convertToNodeSpaceAR" ? "CC.to_node_space(" : "CC.to_world_space(") + emit(recv) + ", " + args(call) + ")";
			}
			if (m == "indexOf" && argc == 1) {
				return emit(recv) + ".find(" + args(call) + ")";
			}
			if (m == "includes" && argc == 1) {
				return "(" + args(call) + " in " + emit(recv) + ")"; // Arrays and strings.
			}
			if (m == "toFixed" && argc == 1) {
				return "((\"%.\" + str(" + emit(call.kids[1]) + ") + \"f\") % float(" + emit(recv) + "))";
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
				static const char *body_methods[][2] = { { "applyLocalForce", "apply_local_force" }, { "applyLocalImpulse", "apply_local_impulse" }, { "applyLocalTorque", "apply_local_torque" }, { "applyForce", "apply_force" }, { "applyForceToCenter", "apply_central_force" }, { "applyImpulse", "apply_impulse" }, { "applyLinearImpulse", "apply_impulse" }, { "applyLinearImpulseToCenter", "apply_central_impulse" }, { "applyTorque", "apply_torque" }, { "applyAngularImpulse", "apply_torque_impulse" }, { "setLinearVelocity", "set_linear_velocity" }, { "getLinearVelocity", "get_linear_velocity" }, { "setAngularVelocity", "set_angular_velocity" }, { "getAngularVelocity", "get_angular_velocity" }, { "wakeUp", "wake_up" }, { "sleep", "sleep" }, { "clearState", "clear_state" } };
				for (const auto &bm : body_methods) {
					if (m == bm[0]) {
						if (String(bm[0]).begins_with("get") && argc != 0) {
							return fail(); // getLinearVelocity(out): a statement.
						}
						return "CC." + String(bm[1]) + "(" + emit(recv) + (argc ? ", " + args(call) : String()) + ")";
					}
				}
			}
			if (m == "setTexture" && argc == 1) {
				return "CC.set_texture(" + emit(recv) + ", " + args(call) + ")"; // 2.x sprite frame.
			}
			// JavaScript arrays and strings.
			{
				const String o = emit(recv);
				const String a = args(call);
				if (m == "forEach" && argc == 1) {
					return "CC.for_each(" + o + ", " + a + ")";
				}
				if ((m == "map" || m == "filter" || m == "some" || m == "every" || m == "reduce") && (argc == 1 || (m == "reduce" && argc == 2))) {
					return "CC.array_" + m + "(" + o + ", " + a + ")"; // The callback also gets the index.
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
					return "CC.char_at(" + o + ", " + a + ")";
				}
				if (m == "charCodeAt" && argc == 1) {
					return o + ".unicode_at(" + a + ")";
				}
				if ((m == "padStart" || m == "padEnd") && argc == 2) {
					return "CC.text(" + o + ")" + (m == "padStart" ? ".lpad(" : ".rpad(") + a + ")";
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
				if (m == "initialize" && argc == 1 && (n(call.kids[1]).kind == Expr::OBJECT || type_of(recv).begins_with("Material"))) {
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
			// A Cocos component or value: only methods its Blazium class has work.
			const String recv_type = type_of(recv);
			const Vector<StringName> natives = _native_classes(recv_type);
			if (!natives.is_empty()) {
				bool known = false;
				for (const StringName &cls : natives) {
					known = known || ClassDB::has_method(cls, m);
				}
				if (!known) {
					return fail();
				}
			}
			if (_is_value_type(recv_type) || recv_type == "string" || recv_type == "number" || recv_type.ends_with("[]")) {
				static const HashMap<String, Variant::Type> types = { { "Vec2", Variant::VECTOR2 }, { "Size", Variant::VECTOR2 }, { "Vec3", Variant::VECTOR3 }, { "Vec4", Variant::VECTOR4 }, { "Color", Variant::COLOR }, { "Quat", Variant::QUATERNION }, { "Rect", Variant::RECT2 }, { "Mat4", Variant::TRANSFORM3D }, { "string", Variant::STRING }, { "number", Variant::FLOAT } };
				const Variant::Type *vt = types.getptr(recv_type);
				if (!Variant::has_builtin_method(vt ? *vt : Variant::ARRAY, m)) {
					return fail();
				}
			}
			// A method of another script or a GDScript object: resolved at runtime.
			if (recv_type.is_empty() && gd_member_name_of(m) != m) {
				return "CC.call_member(" + emit(recv) + ", " + _quote(m) + ", [" + args(call) + "])"; // Which has it under another name.
			}
			return emit(recv) + "." + m + "(" + args(call) + ")";
		}
		if (callee.kind == Expr::IDENT) {
			const String f = callee.s;
			if (!c.local(f).is_empty()) {
				return "CC.call_fn(" + c.local(f) + ", [" + args(call) + "])"; // A function held in a variable.
			}
			if (f == "super") {
				if (const String *merged = c.super_names.getptr("constructor")) {
					return *merged + "(" + args(call) + ")";
				}
				return c.script_base ? "super(" + args(call) + ")" : String("CC.noop()");
			}
			if (const String *imp = c.imports.getptr(f)) {
				return *imp + "(" + args(call) + ")";
			}
			if (const String *mod = c.module_names.getptr(f)) {
				if (c.module_vars.has(f)) {
					return "CC.call_fn(" + *mod + ", [" + args(call) + "])";
				}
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
			if (f == "Number" && argc == 1) {
				return "CC.num(" + emit(call.kids[1]) + ")";
			}
			if (f == "parseFloat" && argc == 1) {
				return "float(" + emit(call.kids[1]) + ")";
			}
			if (f == "String" && argc == 1) {
				return "CC.text(" + emit(call.kids[1]) + ")";
			}
			if (f == "isValid" && argc >= 1) {
				return "CC.is_valid(" + emit(call.kids[1]) + ")";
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
		if (!ok) {
			return String();
		}
		const bool was_ok = ok;
		const String key = itos(id) + "/" + itos(c.depth) + (plain_index ? "p" : "");
		if (const String *done = p.emitted.getptr(key)) {
			return *done;
		}
		String r = emit_node(id);
		if (c.in_static && (n(id).kind == Expr::CALL || n(id).kind == Expr::MEMBER)) {
			r = r.replace("(self,", "(null,").replace("(self)", "(null)"); // The helper takes the current scene.
		}
		if (ok) {
			p.emitted[key] = r;
		}
		if (was_ok && !ok && fail_reason.is_empty()) {
			const Expr &e = n(id);
			static const char *kinds[] = { "ident", "num", "str", "this", "null", "bool", "array", "object", "call", "member", "index", "unary", "binary", "ternary", "new", "assign", "postfix", "prefix", "optchain", "lambda", "template", "regex", "bad" };
			String what = String(kinds[MIN((int)e.kind, 22)]) + " " + e.s;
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
				return c.in_static ? fail() : String("self");
			case Expr::IDENT: {
				const String l = c.local(e.s);
				if (!l.is_empty()) {
					return l;
				}
				if (c.enums.has(e.s)) {
					const String *renamed = c.enum_names.getptr(e.s);
					return renamed ? *renamed : e.s;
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
			case Expr::REGEX:
				return String("CC.regex(\"") + e.s.substr(e.s.find_char('/') + 1).replace("\\", "\\\\").replace("\"", "\\\"") + "\", \"" + e.s.get_slicec('/', 0) + "\")";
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
				if (const String *user = c.user_classes.getptr(e.s)) {
					return *user + ".new(" + a + ")";
				}
				if (e.s == c.class_name && !e.s.is_empty()) {
					return String("load(\"") + c.self_path + "\").new(" + a + ")";
				}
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
				if (cls == "Date" && e.kids.is_empty()) {
					return "int(Time.get_unix_time_from_system() * 1000.0)"; // As the number most code makes of it.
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
					if (e.s == "node" && !_own_node()) {
						return "node";
					}
					if (const String *g = c.members.getptr(e.s)) {
						return *g;
					}
					if (e.s == "enabled") {
						return "CC.get_enabled(self)";
					}
					if (e.s == "enabledInHierarchy") {
						return "(CC.get_enabled(self) and CC.is_active_in_hierarchy(node))";
					}
					if (e.s == "isValid") {
						return "CC.is_valid(self)";
					}
					return fail();
				}
				if (is_user_member(id)) {
					return emit_user_member(id);
				}
				if (r.kind == Expr::IDENT && c.user_classes.has(r.s) && global_class(r.s)) {
					return c.user_classes[r.s] + "." + gd_member_name_of(e.s); // Its static member.
				}
				if (type_of(recv) == "object") {
					// Its keys can have the names of Cocos properties, or be missing.
					return plain_index ? emit(recv) + "[" + _quote(e.s) + "]" : "CC.prop(" + emit(recv) + ", " + _quote(e.s) + ")";
				}
				if (r.kind != Expr::THIS && c.user_classes.has(type_of(recv)) && e.s != "node" && e.s != "enabled" && e.s != "isValid" && e.s != "name" && e.s != "uuid") {
					return emit(recv) + "." + gd_member_name_of(e.s); // Another translated class.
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
						if (e.s != "canvas") {
							return fail();
						}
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
						if (e.s == "language" || e.s == "languageCode") {
							return "OS.get_locale_language()";
						}
						if (e.s == "localStorage") {
							return "CC.local_storage()";
						}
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
					return emit(recv) + "." + e.s;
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
				if (e.s == "activeInHierarchy") {
					return "CC.is_active_in_hierarchy(" + obj + ")";
				}
				if (e.s == "isValid") {
					return "CC.is_valid(" + obj + ")";
				}
				if ((e.s == "forward" || e.s == "up" || e.s == "right") && (node_recv || type_of(recv) == "Node")) {
					return "CC.node_axis(" + obj + ", \"" + e.s + "\")";
				}
				if (e.s.length() == 1 && String("rgba").contains(e.s) && type_of(recv) == "Color") {
					return obj + "." + e.s + "8"; // Cocos colors count from 0 to 255.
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
						return "CC.is_active(" + obj + ")";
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
						return "CC.get_parent(" + obj + ")";
					}
					if (e.s == "children") {
						return "CC.get_children(" + obj + ")";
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
				if (e.s == "isTrigger" || e.s == "attachedRigidBody") {
					return String(e.s == "isTrigger" ? "CC.is_trigger(" : "CC.rigid_body_of(") + obj + ")";
				}
				if (e.s == "json") {
					return "CC.json_of(" + obj + ")";
				}
				if ((obj.begins_with("CC.physics_3d()") || obj.begins_with("CC.physics_2d()")) && !_helper_members().has(e.s)) {
					return fail(); // Not one of the settings the helper has.
				}
				const Vector<StringName> natives = _native_classes(type_of(recv));
				if (!natives.is_empty()) {
					bool known = false;
					for (const StringName &cls : natives) {
						known = known || ClassDB::has_property(cls, e.s);
					}
					if (!known) {
						return fail(); // A Cocos property without a mapping.
					}
				}
				static const char *cocos_props[] = { "uiTransform", "anchorX", "anchorY", "worldMatrix", "layer", "linearVelocity", "angularVelocity", nullptr };
				for (int k = 0; cocos_props[k]; k++) {
					if (e.s == cocos_props[k]) {
						return fail();
					}
				}
				if (!plain_index && c.optional_members.has(e.s) && type_of(recv) != "Node") {
					return "CC.prop(" + obj + ", " + _quote(e.s) + ")"; // null when it isn't there.
				}
				if (!plain_index && type_of(recv).is_empty() && gd_member_name_of(e.s) != e.s) {
					return "CC.member(" + obj + ", " + _quote(e.s) + ")"; // Another script has it under another name.
				}
				return obj + "." + e.s;
			}
			case Expr::OPTCHAIN: {
				if (!is_pure(e.kids[0])) {
					// a call()?.b: GDScript has no optional chaining and the base
					// can't be evaluated twice, so it is read as a plain access.
					return emit(e.kids[1]);
				}
				p.conditional_depth++;
				const String chain = emit(e.kids[1]);
				p.conditional_depth--;
				return "(" + chain + " if CC.exists(" + emit(e.kids[0]) + ") else null)";
			}
			case Expr::LAMBDA: {
				c.push_scope();
				p.conditional_depth++;
				String sig = "func(";
				for (uint32_t i = 0; i < e.params.size(); i++) {
					const String name = c.declare(e.params[i]);
					if (i < e.types.size() && e.types[i].begins_with("...")) {
						c.local_types[name] = "any[]";
						sig += (i ? ", ..." : "...") + name;
						continue;
					}
					if (i < e.types.size() && !_type_name(e.types[i]).is_empty()) {
						c.local_types[name] = _type_name(e.types[i]);
					}
					sig += (i ? ", " : "") + name + " = null";
				}
				sig += "):";
				String res;
				const Expr *body = e.block ? nullptr : &n(e.kids[0]);
				bool value_body = body && body->kind != Expr::ASSIGN && body->kind != Expr::POSTFIX && body->kind != Expr::PREFIX;
				if (value_body && (body->kind == Expr::CALL || body->kind == Expr::OPTCHAIN || body->kind == Expr::UNARY)) {
					// Its result may be used: return it unless there is none. Some
					// calls only exist as statements (out parameters).
					const bool was_ok = ok;
					const String reason = fail_reason;
					const String code = emit(e.kids[0]);
					value_body = ok && _returns_value(code);
					if (was_ok && !ok) {
						ok = true;
						fail_reason = reason;
					}
				}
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
				p.conditional_depth--;
				c.pop_scope();
				return res;
			}
			case Expr::INDEX: {
				const String obj = emit(e.kids[0]);
				const String index = emit(e.kids[1]);
				if (const Expr &list = n(e.kids[0]); !plain_index && list.kind == Expr::IDENT && c.enums.has(list.s) && c.local(list.s).is_empty()) {
					return "CC.enum_at(" + obj + ", " + index + ")"; // State[1] is "RUN".
				}
				const String *over = c.range_vars.getptr(index);
				if (plain_index || (over && *over == obj)) {
					return obj + "[" + index + "]";
				}
				return "CC.at(" + obj + ", " + index + ")"; // null past the end, like undefined.
			}
			case Expr::POSTFIX:
			case Expr::PREFIX: {
				// a[i++]: the count changes on a line of its own, if the statement
				// always runs it and doesn't read the variable elsewhere.
				const Expr &v = n(e.kids[0]);
				if (!p.hoist || p.conditional_depth > 0 || v.kind != Expr::IDENT || c.local(v.s).is_empty()) {
					return fail();
				}
				int uses = 0;
				for (int q = p.start_pos; q < p.end_pos; q++) {
					uses += p.t[q].type == Tok::IDENT && p.t[q].s == v.s && (q == p.start_pos || p.t[q - 1].s != ".") ? 1 : 0;
				}
				if (uses != 1) {
					return fail();
				}
				const String name = emit(e.kids[0]);
				(e.kind == Expr::PREFIX ? p.lines_before : p.lines_after).push_back(name + (e.s == "++" ? " += 1" : " -= 1"));
				return name;
			}
			case Expr::CALL:
				return emit_call(id);
			case Expr::UNARY: {
				if (e.s == "!") {
					return "(" + emit_cond(id) + ")";
				}
				const String v = emit(e.kids[0]);
				if (e.s == "await") {
					return "await " + v;
				}
				if (e.s == "~") {
					return "(~int(" + v + "))";
				}
				if (e.s == "+" && type_of(e.kids[0]) != "number") {
					return "CC.num(" + v + ")";
				}
				return e.s + v;
			}
			case Expr::TERNARY: {
				const String cond = emit_cond(e.kids[0]);
				p.conditional_depth++;
				const String res = "(" + emit(e.kids[1]) + " if " + cond + " else " + emit(e.kids[2]) + ")";
				p.conditional_depth--;
				return res;
			}
			case Expr::BINARY: {
				String op = e.s;
				if (op == "===") {
					op = "==";
				} else if (op == "!==") {
					op = "!=";
				} else if (op == "&&" || op == "||") {
					return emit_logical_value(id);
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
				} else if (op == "instanceof") {
					const Expr &cls = n(e.kids[1]);
					if (cls.kind == Expr::IDENT && c.user_classes.has(cls.s)) {
						return "is_instance_of(" + emit(e.kids[0]) + ", " + c.user_classes[cls.s] + ")";
					}
					return fail();
				} else if (op == ">>>") {
					return "((int(" + emit(e.kids[0]) + ") & 0xFFFFFFFF) >> int(" + emit(e.kids[1]) + "))";
				} else if (op == "/") {
					return "(" + emit(e.kids[0]) + " / " + emit_divisor(e.kids[1]) + ")";
				}
				if (op == "%" && !(n(e.kids[0]).kind == Expr::NUM && n(e.kids[1]).kind == Expr::NUM && n(e.kids[0]).s.is_valid_int() && n(e.kids[1]).s.is_valid_int())) {
					return "CC.mod(" + emit(e.kids[0]) + ", " + emit(e.kids[1]) + ")"; // JS % works on floats.
				}
				if (op == "|" || op == "&" || op == "^" || op == "<<" || op == ">>") {
					// JS bitwise operators work on any number (as 32-bit integers).
					auto as_int = [&](int k) { return (n(k).kind == Expr::NUM && n(k).s.is_valid_int()) ? emit(k) : "int(" + emit(k) + ")"; };
					const String bits = as_int(e.kids[0]) + " " + op + " " + as_int(e.kids[1]);
					return op == "<<" ? "CC.i32(" + bits + ")" : "(" + bits + ")";
				}
				if (op == "+" && (type_of(e.kids[0]) == "string" || type_of(e.kids[1]) == "string")) {
					// String concatenation: GDScript needs both sides as strings.
					return "(" + emit_text(e.kids[0]) + " + " + emit_text(e.kids[1]) + ")";
				}
				if (op == "+" && (type_of(e.kids[0]).is_empty() || type_of(e.kids[1]).is_empty())) {
					return "CC.add(" + emit(e.kids[0]) + ", " + emit(e.kids[1]) + ")"; // Either may be text.
				}
				if (op == "==" || op == "!=") {
					const String a = type_of(e.kids[0]);
					const String b = type_of(e.kids[1]);
					const bool nothing = n(e.kids[0]).kind == Expr::NULLV || n(e.kids[1]).kind == Expr::NULLV;
					const String no = op == "!=" ? "not " : "";
					if (!nothing && (a == "object" || b == "object" || a.ends_with("[]") || b.ends_with("[]"))) {
						return "(" + no + "is_same(" + emit(e.kids[0]) + ", " + emit(e.kids[1]) + "))"; // Not by their content.
					}
					if (!nothing && a != b && ((a == "string" && (b.is_empty() || b == "number")) || (b == "string" && (a.is_empty() || a == "number")))) {
						return "(" + no + "CC.eq(" + emit(e.kids[0]) + ", " + emit(e.kids[1]) + "))"; // GDScript can't compare text with numbers.
					}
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
	static const char *ops[] = { "+", "-", "*", "/", "%", "=", "==", "===", "!=", "!==", "<", ">", "<=", ">=", "&&", "||", "??", "?", ":", ",", ".", "(", "[", "{", "+=", "-=", "*=", "/=", "&", "|", "^", "=>", "?.", "**", "<<", ">>", ">>>", "%=", "|=", "&=", "^=", "<<=", ">>=", "**=", "?\?=", "||=", "&&=", nullptr };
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
	int todo_count = 0; // Statements kept as TODOs.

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
		const LocalVector<Ctx::Loop> outer_loops(self->c.loops); // "break" can't leave a function.
		self->c.loops.clear();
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
		self->c.loops = outer_loops;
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

	bool cond_expr(int from, int to, String &r_code) {
		Parser p(t, from, to);
		const int root = p.expression();
		if (p.failed || p.pos != to) {
			return false;
		}
		Emitter e(p, c);
		r_code = e.emit_cond(root);
		return e.ok;
	}

	// Set by lvalue() for targets assigned through a pattern ("%v" = value).
	String set_pattern;

	// Assignable target: a local, a member, an element or a property.
	bool lvalue(Parser &p, int id, String &r_code, String &r_setter, String &r_setter_obj) {
		const Expr &e = p.nodes[id];
		Emitter em(p, c);
		em.plain_index = true;
		if (em.is_user_member(id)) {
			r_code = em.emit_user_member(id);
			return em.ok;
		}
		if (p.nodes[id].kind == Expr::MEMBER && p.nodes[p.nodes[id].kids[0]].kind != Expr::THIS && em.type_of(p.nodes[id].kids[0]) == "object") {
			r_code = em.emit(id);
			return em.ok;
		}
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
				set_pattern = "CC.set_enabled(self, %v)";
				r_code = "CC.get_enabled(self)";
				return true;
			}
			if (e.s == "active") {
				const String obj = em.is_this_node(recv) ? String("node") : em.emit(recv);
				set_pattern = "CC.set_active(" + obj + ", %v)";
				r_code = "CC.is_active(" + obj + ")";
				return em.ok;
			}
			if (e.s == "string") {
				set_pattern = em.emit(recv) + ".text = %v"; // The value is made text when it isn't.
				r_code = em.emit(recv) + ".text";
				return em.ok;
			}
			if (e.s.length() == 1 && String("rgba").contains(e.s) && em.type_of(recv) == "Color" && em.is_pure(recv)) {
				const String obj = em.emit(recv);
				r_code = obj + "." + e.s + "8";
				return em.ok && !obj.contains("(");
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
			const String setters[][2] = { { "position", "CC.set_position" }, { "scale", "CC.set_scale" }, { "eulerAngles", "CC.set_euler" }, { "angle", "CC.set_angle" }, { "worldPosition", "CC.set_world_position" }, { "parent", "CC.set_parent" }, { "color", "CC.set_color" }, { "contentSize", "CC.set_content_size" }, { "enabled", "CC.set_enabled" }, { "material", "CC.set_material" }, { "sharedMaterial", "CC.set_material" }, { "customMaterial", "CC.set_material" }, { "materials", "CC.set_materials" }, { "sharedMaterials", "CC.set_materials" }, { "isChecked", "CC.set_checked" }, { "allowSleep", "CC.set_allow_sleep" }, { "grayscale", "CC.set_grayscale" }, { "priority", "CC.set_priority" }, { "texture", "CC.set_texture" }, { "progress", "CC.set_progress" }, { "useCCD", "CC.set_ccd" }, { "targetTexture", "CC.set_target_texture" }, { "name", "CC.set_node_name" }, { "spriteFrame", "CC.set_texture" }, { "anchorX", "CC.set_anchor_x" }, { "anchorY", "CC.set_anchor_y" }, { "type", "CC.set_type" }, { "rotation", "CC.set_rotation" } };
			for (const auto &st : setters) {
				if (e.s == st[0] && p.nodes[recv].kind != Expr::THIS) {
					r_setter = st[1];
					em.plain_index = false;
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
		if (e.s == "=" && p.nodes[e.kids[0]].kind == Expr::MEMBER && p.nodes[e.kids[0]].s == "length" && !em.is_user_member(e.kids[0]) && em.type_of(p.nodes[e.kids[0]].kids[0]) != "object") {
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
		const Expr &target = p.nodes[e.kids[0]];
		if (e.s == "=" && target.kind == Expr::INDEX && p.nodes[rhs_id].kind != Expr::ASSIGN) {
			// JavaScript arrays grow when written past their end.
			const String obj = em.emit(target.kids[0]);
			const String code = "CC.put(" + obj + ", " + em.emit(target.kids[1]) + ", " + em.emit(rhs_id) + ")";
			if (!em.ok) {
				return false;
			}
			line(d, code);
			return true;
		}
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
		const String target_type = em.type_of(e.kids[0]);
		if ((e.s == "=" || e.s == "+=") && ((target.kind == Expr::MEMBER && target.s == "string" && !em.is_user_member(e.kids[0]) && em.type_of(target.kids[0]) != "object") || (e.s == "+=" && target_type == "string"))) {
			rhs = em.emit_text(rhs_id);
			if (e.s == "=" && !rhs.begins_with("CC.text(") && p.nodes[rhs_id].kind != Expr::STR && p.nodes[rhs_id].kind != Expr::TEMPLATE && p.nodes[rhs_id].kind != Expr::BINARY) {
				rhs = "CC.text(" + rhs + ")"; // Typed as a string, but possibly not set yet.
			}
		}
		if (e.s == "/=") {
			rhs = em.emit_divisor(rhs_id);
		}
		if (!em.ok) {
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
			const String bits = "int(" + lhs + ") " + e.s.substr(0, e.s.length() - 1) + " int(" + rhs + ")";
			line(d, lhs + " = " + (e.s == "<<=" ? "CC.i32(" + bits + ")" : bits));
			return true;
		}
		if (e.s == "+=" && target_type.is_empty() && em.is_pure(e.kids[0])) {
			line(d, lhs + " = CC.add(" + lhs + ", " + rhs + ")"); // Either may be text.
			return true;
		}
		line(d, lhs + " " + e.s + " " + rhs);
		return true;
	}

	bool expression_statement(int from, int to, int d) {
		if (t[from].type == Tok::IDENT && t[from].s == "delete") {
			// delete map[key] / delete map.key
			Parser dp(t, from + 1, to);
			const int root = dp.expression();
			if (dp.failed || dp.pos != to || (dp.nodes[root].kind != Expr::INDEX && dp.nodes[root].kind != Expr::MEMBER)) {
				return false;
			}
			const Expr &e = dp.nodes[root];
			Emitter em(dp, c);
			const String code = em.emit(e.kids[0]) + ".erase(" + (e.kind == Expr::INDEX ? em.emit(e.kids[1]) : _quote(e.s)) + ")";
			if (em.ok) {
				line(d, code);
			}
			return em.ok;
		}
		Parser p(t, from, to);
		p.hoist = true;
		const int root = p.expression();
		if (p.failed || p.pos != to) {
			return false;
		}
		const int at = out.length();
		if (!statement_node(p, root, d)) {
			return false;
		}
		hoisted(p, at, d);
		return true;
	}

	// Lines for the "i++" and "v.add(x)" inside a statement emitted at p_at.
	void hoisted(const Parser &p, int p_at, int d) {
		String before;
		for (const String &l : p.lines_before) {
			before += indent(d) + l + "\n";
			code_lines++;
		}
		if (!before.is_empty()) {
			out = out.insert(p_at, before);
		}
		for (const String &l : p.lines_after) {
			line(d, l);
		}
	}

	bool statement_node(Parser &p, int root, int d) {
		const Expr &e = p.nodes[root];
		Emitter em(p, c);
		if (e.kind == Expr::BINARY && (e.s == "&&" || e.s == "||")) {
			// ready && this.go(): an if.
			const String cond = em.emit_cond(e.kids[0]);
			if (!em.ok) {
				return false;
			}
			line(d, "if " + (e.s == "&&" ? cond : "not (" + cond + ")") + ":");
			return optional_node(p, e.kids[1], d + 1);
		}
		if (e.kind == Expr::TERNARY) {
			const String cond = em.emit_cond(e.kids[0]);
			if (!em.ok) {
				return false;
			}
			line(d, "if " + cond + ":");
			if (!optional_node(p, e.kids[1], d + 1)) {
				return false;
			}
			line(d, "else:");
			return optional_node(p, e.kids[2], d + 1);
		}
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
			line(d, "if CC.exists(" + base + "):");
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
				const String recv_type = em.type_of(callee.kids[0]);
				if (r.kind != Expr::THIS && _is_value_type(recv_type) && r.kind != Expr::CALL && r.kind != Expr::NEW) {
					String target, s1, s2;
					if (!lvalue(p, callee.kids[0], target, s1, s2) || !s1.is_empty() || !set_pattern.is_empty()) {
						// node.position.add(v) changes a copy in Blazium: keep it as a TODO.
						return false;
					}
					const String v = em.vector_method(recv_type, m, target, e);
					if (!em.ok || v.is_empty()) {
						return false;
					}
					line(d, target + " = " + v);
					return true;
				}
				if ((m == "set" || m == "normalize" || m == "add" || m == "subtract" || m == "multiplyScalar") && r.kind != Expr::THIS && recv_type.is_empty() && !(r.kind == Expr::IDENT && em.global(r.s))) {
					// Unknown type: a vector, a Map or another object, seen at runtime.
					String target, s1, s2;
					if (lvalue(p, callee.kids[0], target, s1, s2) && s1.is_empty() && set_pattern.is_empty()) {
						const String rhs = "CC.change(" + target + ", \"" + m + "\", [" + em.args(e) + "])";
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

	bool optional_node(Parser &p, int id, int d) {
		const int prev_depth = c.depth;
		c.depth = d;
		p.conditional_depth++;
		const bool done = statement_node(p, id, d);
		p.conditional_depth--;
		c.depth = prev_depth;
		return done;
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
		const int before_translated = stats.translated;
		const int before_todos = todo_count;
		const uint32_t before_scopes = c.scopes.size();
		const uint32_t before_loops = c.loops.size();
		fail_reason = String();
		auto give_up = [&]() {
			out = out.substr(0, before);
			code_lines = before_lines;
			stats.translated = before_translated; // What was translated inside is gone, too.
			todo_count = before_todos + 1;
			while (c.scopes.size() > before_scopes) {
				c.scopes.remove_at(c.scopes.size() - 1);
			}
			while (c.loops.size() > before_loops) {
				c.loops.remove_at(c.loops.size() - 1);
			}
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
			c.push_scope();
			block(i + 1, m < 0 ? end : m, d);
			c.pop_scope(true);
			return m < 0 ? end : m + 1;
		}
		if (k.type == Tok::IDENT && k.s == "if") {
			if (t[i + 1].s != "(") {
				return give_up();
			}
			const int close = match_close(i + 1, end);
			String cond;
			if (close < 0 || !cond_expr(i + 2, close, cond)) {
				return give_up();
			}
			line(d, "if " + cond + ":");
			int j = body(close + 1, end, d + 1);
			while (j < end && t[j].s == "else") {
				if (t[j + 1].s == "if" && t[j + 2].s == "(") {
					const int c2 = match_close(j + 2, end);
					String cond2;
					if (c2 < 0 || !cond_expr(j + 3, c2, cond2)) {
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
			if (close < 0 || !cond_expr(i + 2, close, cond)) {
				return give_up();
			}
			line(d, "while " + cond + ":");
			const int j = loop_body(close + 1, end, d + 1);
			if (todo_count > before_todos) {
				return give_up(); // The missing line may be the one that ends the loop.
			}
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
				c.push_scope();
				const String var = c.declare(t[h].s);
				line(d, "for " + var + " in CC.keys(" + iter + "):");
				const int j = loop_body(close + 1, end, d + 1);
				c.scopes.remove_at(c.scopes.size() - 1);
				stats.translated++;
				return j;
			}
			if (t[h].type == Tok::IDENT && t[h + 1].s == "of") {
				String iter;
				if (!expr(h + 2, close, iter)) {
					return give_up();
				}
				c.push_scope();
				const String var = c.declare(t[h].s);
				Parser ip(t, h + 2, close);
				const int iroot = ip.expression();
				const String iter_type = Emitter(ip, c).type_of(iroot);
				if (iter_type.ends_with("[]") && iter_type != "any[]") {
					c.local_types[var] = _type_name(iter_type.trim_suffix("[]"));
				}
				line(d, "for " + var + " in " + iter + ":");
				const int j = loop_body(close + 1, end, d + 1);
				c.scopes.remove_at(c.scopes.size() - 1);
				stats.translated++;
				return j;
			}
			return for_loop(i, close, end, d, [&]() { return give_up(); }, before_todos);
		}
		if (k.type == Tok::IDENT && k.s == "switch") {
			const int close = t[i + 1].s == "(" ? match_close(i + 1, end) : -1;
			if (close < 0 || t[close + 1].s != "{") {
				return give_up();
			}
			const int bclose = match_close(close + 1, end);
			if (bclose < 0 || !switch_chain(i + 2, close, close + 2, bclose, d)) {
				return give_up();
			}
			stats.translated++;
			return bclose + 1;
		}
		if (k.type == Tok::IDENT && (k.s == "let" || k.s == "const" || k.s == "var")) {
			int next;
			const int se = simple_end(i, end, next);
			// let a (: T)? (= e)? (, b ...)*
			int j = i + 1;
			LocalVector<String> declared_ts;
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
						ts_type = _type_name(src.substr(t[type_from].start, t[j - 1].end - t[type_from].start));
					}
				}
				String init;
				LocalVector<String> after;
				if (j < se && t[j].s == "=") {
					int depth = 0;
					int k2 = j + 1;
					while (k2 < se && !(depth == 0 && t[k2].s == ",")) {
						if (t[k2].s == "(" || t[k2].s == "[" || t[k2].s == "{") {
							depth++;
						} else if (t[k2].s == ")" || t[k2].s == "]" || t[k2].s == "}") {
							depth--;
						} else if (t[k2].s == "<" && t[k2 - 1].type == Tok::IDENT && t[k2 - 2].s == "new") {
							// The types of "new Map<string, number>()".
							int nested = 0;
							for (int q = k2; q < se; q++) {
								nested += t[q].s == "<" ? 1 : 0;
								nested -= t[q].type == Tok::PUNCT && (t[q].s == ">" || t[q].s == ">>" || t[q].s == ">>>") ? t[q].s.length() : 0;
								if (nested <= 0) {
									k2 = q;
									break;
								}
							}
						}
						k2++;
					}
					Parser ip(t, j + 1, k2);
					ip.hoist = true;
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
					for (const String &l : ip.lines_before) {
						line(d, l);
					}
					after = ip.lines_after;
					j = k2;
				}
				const String g = c.declare(name_ts);
				if (!ts_type.is_empty()) {
					c.local_types[g] = ts_type;
				}
				line(d, "var " + g + (init.is_empty() ? String() : " = " + init));
				for (const String &l : after) {
					line(d, l);
				}
				declared_ts.push_back(name_ts);
				if (j < se && t[j].s == ",") {
					j++;
				}
			}
			if (declared_ts.is_empty()) {
				return give_up();
			}
			stats.translated++;
			return next;
		}
		if (k.type == Tok::IDENT && (k.s == "return" || k.s == "break" || k.s == "continue")) {
			int next;
			const int se = simple_end(i, end, next);
			if (k.s != "return" && se != i + 1) {
				return give_up(); // A label.
			}
			if (k.s == "continue") {
				emit_continue(c.loops.size(), d);
				stats.translated++;
				return next;
			}
			if (k.s != "return" || se == i + 1) {
				line(d, k.s);
				stats.translated++;
				return next;
			}
			String v;
			if (!expr(i + 1, se, v)) {
				return give_up();
			}
			if (_void_helpers().has(v.get_slicec('(', 0)) || v == "CC.noop()") {
				line(d, v); // Nothing to return.
				v = "null";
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
			for (int q = m + 1; q < stmt_end && has_word(i + 2, m, "return"); q++) {
				if (t[q].type == Tok::IDENT && t[q].s == "finally" && t[q + 1].s == "{") {
					return give_up(); // The finally body would never run.
				}
			}
			c.push_scope();
			block(i + 2, m, d);
			c.pop_scope(true);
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
					c.push_scope();
					block(b + 1, bm, d);
					c.pop_scope(true);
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
			if (pc < 0 || !cond_expr(m + 3, pc, cond)) {
				return give_up();
			}
			line(d, "while true:");
			Ctx::Loop loop;
			loop.before_continue.push_back("if not (" + cond + "):"); // "continue" checks the condition, too.
			loop.before_continue.push_back("\tbreak");
			c.loops.push_back(loop);
			c.push_scope();
			block(i + 2, m, d + 1);
			c.pop_scope();
			c.loops.remove_at(c.loops.size() - 1);
			line(d + 1, "if not (" + cond + "):");
			line(d + 2, "break");
			if (todo_count > before_todos) {
				return give_up(); // The missing line may be the one that ends the loop.
			}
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

	bool has_word(int from, int to, const char *p_word) const {
		for (int q = from; q < to; q++) {
			if (t[q].type == Tok::IDENT && t[q].s == p_word && t[q - 1].s != ".") {
				return true;
			}
		}
		return false;
	}

	// Whether [from, to) changes the variable or property p_name.
	bool assigns(int from, int to, const String &p_name) const {
		for (int q = from; q < to; q++) {
			if (t[q].type != Tok::IDENT || t[q].s != p_name) {
				continue;
			}
			const String &after = t[q + 1].s;
			const String &prev = t[q - 1].s;
			if (after == "++" || after == "--" || prev == "++" || prev == "--" || (t[q + 1].type == Tok::PUNCT && after.ends_with("=") && after != "==" && after != "===" && after != "!=" && after != "!==" && after != "<=" && after != ">=")) {
				return true;
			}
		}
		return false;
	}

	int loop_body(int i, int end, int d, const Ctx::Loop &p_loop = Ctx::Loop()) {
		c.loops.push_back(p_loop);
		const int j = body(i, end, d);
		c.loops.remove_at(c.loops.size() - 1);
		return j;
	}

	// "continue" for the innermost of the first p_loops loops.
	void emit_continue(uint32_t p_loops, int d) {
		if (p_loops > 0) {
			const Ctx::Loop &loop = c.loops[p_loops - 1];
			if (loop.is_switch) {
				line(d, loop.continue_flag + " = true");
				line(d, "break");
				return;
			}
			for (const String &l : loop.before_continue) {
				line(d, l);
			}
		}
		line(d, "continue");
	}

	// for (init; condition; update). "for i in range()" when the loop provably
	// counts like that; otherwise a while loop, which evaluates every part as often
	// as JavaScript does.
	template <typename G>
	int for_loop(int i, int close, int end, int d, G p_give_up, int p_before_todos) {
		int semi1 = -1;
		int semi2 = -1;
		int depth = 0;
		for (int q = i + 2; q < close; q++) {
			const String &s = t[q].s;
			if (t[q].type != Tok::PUNCT) {
				continue;
			}
			depth += (s == "(" || s == "[" || s == "{") ? 1 : ((s == ")" || s == "]" || s == "}") ? -1 : 0);
			if (s == ";" && depth == 0) {
				(semi1 < 0 ? semi1 : semi2) = q;
			}
		}
		if (semi1 < 0 || semi2 < 0) {
			return p_give_up();
		}
		const int body_end = statement_end(close + 1, end);
		int h = i + 2;
		if (t[h].s == "let" || t[h].s == "var") {
			// let i = <int>; i < <int or list.length>; i++ / i += <int>
			h++;
			const String name = t[h].s;
			const bool counts = t[semi2 + 1].s == name ? (t[semi2 + 2].s == "++" || t[semi2 + 2].s == "--") && semi2 + 3 == close : (t[semi2 + 1].s == "++" || t[semi2 + 1].s == "--") && t[semi2 + 2].s == name && semi2 + 3 == close;
			const bool steps = !counts && t[semi2 + 1].s == name && t[semi2 + 2].s == "+=" && t[semi2 + 3].type == Tok::NUM && t[semi2 + 3].s.is_valid_int() && t[semi2 + 3].s.to_int() > 0 && semi2 + 4 == close;
			const bool down = counts && (t[semi2 + 1].s == "--" || t[semi2 + 2].s == "--");
			const String cmp = t[semi1 + 2].s;
			bool simple = (counts || steps) && t[h].type == Tok::IDENT && t[h + 1].s == "=" && t[semi1 + 1].s == name && (down ? (cmp == ">" || cmp == ">=") : (cmp == "<" || cmp == "<=")) && !assigns(close + 1, body_end, name);
			auto fixed = [&](int from, int to, String &r_list) {
				// An integer that the body can't change.
				if (to - from == 1 && t[from].type == Tok::NUM) {
					return t[from].s.is_valid_int();
				}
				int q = from;
				if (to - from == 3 && (t[from + 1].s == "+" || t[from + 1].s == "-") && t[from].type == Tok::NUM && t[from + 2].type == Tok::NUM) {
					return t[from].s.is_valid_int() && t[from + 2].s.is_valid_int();
				}
				int tail = to;
				if (to - from >= 5 && t[to - 2].s == "-" && t[to - 1].type == Tok::NUM && t[to - 1].s.is_valid_int()) {
					tail = to - 2; // list.length - 1
				}
				bool of_this = false;
				while (q + 1 < tail && t[q].type == Tok::IDENT && t[q + 1].s == ".") {
					of_this = of_this || t[q].s == "this";
					q += 2;
				}
				if (q != tail - 1 || q == from || t[q].s != "length") {
					return false;
				}
				const String list = t[q - 2].s;
				r_list = src.substr(t[from].start, t[q - 2].end - t[from].start);
				for (int b = close + 1; b < body_end; b++) {
					if (t[b].type != Tok::IDENT) {
						continue;
					}
					if (t[b + 1].s == "(" && (t[b].s == "splice" || t[b].s == "push" || t[b].s == "pop" || t[b].s == "shift" || t[b].s == "unshift")) {
						return false;
					}
					if (of_this && t[b + 1].s == "(" && t[b - 1].s == "." && t[b - 2].s == "this") {
						return false; // A method that may change the list.
					}
					if (of_this && t[b].s == list && t[b + 1].s == "[") {
						// this.items[i].die(), which may take it out of the list.
						const int m = match_close(b + 1, body_end);
						if (m > 0 && t[m + 1].s == "." && t[m + 3].s == "(") {
							for (const KeyValue<String, HashMap<String, String>> &kv : c.class_members) {
								if (kv.value.has(t[m + 2].s + "()")) {
									return false;
								}
							}
						}
					}
					if (t[b].s == list && t[b + 1].s == ".") {
						if (t[b + 2].s == "length" && t[b + 3].s == "=") {
							return false;
						}
					}
				}
				return !assigns(close + 1, body_end, list);
			};
			String list, list_from;
			simple = simple && fixed(h + 2, semi1, list_from) && fixed(semi1 + 3, semi2, list);
			String from, to;
			if (simple && expr(h + 2, semi1, from) && expr(semi1 + 3, semi2, to)) {
				if (cmp == "<=" || cmp == ">=") {
					to += down ? " - 1" : " + 1";
				}
				c.push_scope();
				const String var = c.declare(name);
				c.local_types[var] = "number";
				if (!list.is_empty() && !down && from == "0" && to.begins_with("len(") && cmp == "<") {
					c.range_vars[var] = to.substr(4, to.length() - 5);
				}
				const String step = down ? String("-1") : (steps ? t[semi2 + 3].s : String());
				line(d, "for " + var + " in range(" + (from == "0" && step.is_empty() ? String() : from + ", ") + to + (step.is_empty() ? String() : ", " + step) + "):");
				const int j = loop_body(close + 1, end, d + 1);
				c.pop_scope();
				stats.translated++;
				return j;
			}
		}
		c.push_scope();
		if (semi1 > i + 2) {
			const int todos = todo_count;
			const int counted = stats.statements;
			const int counted_ok = stats.translated;
			statement(i + 2, semi1 + 1, d);
			stats.statements = counted;
			stats.translated = counted_ok;
			if (todo_count > todos) {
				return p_give_up();
			}
		}
		String cond = "true";
		if (semi2 > semi1 + 1 && !cond_expr(semi1 + 1, semi2, cond)) {
			return p_give_up();
		}
		Ctx::Loop loop;
		int from = semi2 + 1;
		while (from < close) {
			// Each part of "i++, j--".
			int to = from;
			int nested = 0;
			while (to < close && !(nested == 0 && t[to].s == ",")) {
				nested += (t[to].s == "(" || t[to].s == "[") ? 1 : ((t[to].s == ")" || t[to].s == "]") ? -1 : 0);
				to++;
			}
			const String kept = out;
			const int kept_lines = code_lines;
			out = String();
			const bool done = expression_statement(from, to, 0);
			const String update = out;
			out = kept;
			code_lines = kept_lines;
			if (!done) {
				return p_give_up();
			}
			for (const String &l : update.split("\n", false)) {
				loop.before_continue.push_back(l);
			}
			from = to + 1;
		}
		line(d, "while " + cond + ":");
		const int j = loop_body(close + 1, end, d + 1, loop);
		if (loop.before_continue.is_empty() && todo_count > p_before_todos) {
			return p_give_up(); // The missing line may be the one that ends the loop.
		}
		for (const String &l : loop.before_continue) {
			line(d + 1, l);
		}
		c.pop_scope(true);
		stats.translated++;
		return j;
	}

	// Start of the last statement in [from, to), or -1.
	int last_statement(int from, int to) const {
		int last = -1;
		int q = from;
		while (q < to) {
			if (t[q].s == ";") {
				q++;
				continue;
			}
			last = q;
			const int next = statement_end(q, to);
			q = next > q ? next : q + 1;
		}
		return last;
	}

	// Whether running [from, to) never reaches its end.
	bool leaves(int from, int to) const {
		const int last = last_statement(from, to);
		if (last < 0) {
			return false;
		}
		const String &s = t[last].s;
		if (s == "break" || s == "return" || s == "continue" || s == "throw") {
			return true;
		}
		if (s == "{") {
			const int m = match_close(last, to);
			return m > 0 && leaves(last + 1, m);
		}
		if (s == "if" && t[last + 1].s == "(") {
			const int then = match_close(last + 1, to) + 1;
			const int other = statement_end(then, to);
			return then > 0 && other < to && t[other].s == "else" && leaves(then, other) && leaves(other + 1, to);
		}
		return false;
	}

	// A "break" that leaves the switch from inside another statement.
	bool has_break(int from, int to) const {
		int q = from;
		while (q < to) {
			if (t[q].type == Tok::IDENT && t[q - 1].s != "." && (t[q].s == "for" || t[q].s == "while" || t[q].s == "do" || t[q].s == "switch")) {
				const int next = statement_end(q, to);
				q = next > q ? next : q + 1;
				continue;
			}
			if (t[q].type == Tok::IDENT && t[q].s == "break") {
				return true;
			}
			q++;
		}
		return false;
	}

	// switch -> if/elif/else on ==. A GDScript "match" would tell 1 from 1.0.
	bool switch_chain(int subject_from, int subject_to, int from, int to, int d) {
		struct Clause {
			LocalVector<Pair<int, int>> labels;
			bool is_default = false;
			int from = 0, to = 0;
			bool ends = false;
		};
		LocalVector<Clause> clauses;
		int j = from;
		while (j < to) {
			Clause cl;
			while (j < to && (t[j].s == "case" || (t[j].s == "default" && t[j + 1].s == ":"))) {
				if (t[j].s == "default") {
					cl.is_default = true;
					j += 2;
					continue;
				}
				int colon = j + 1;
				int depth = 0;
				while (colon < to && !(depth == 0 && t[colon].s == ":" && t[colon].type == Tok::PUNCT)) {
					depth += (t[colon].s == "(" || t[colon].s == "[" || t[colon].s == "?") ? 1 : ((t[colon].s == ")" || t[colon].s == "]" || (depth > 0 && t[colon].s == ":")) ? -1 : 0);
					colon++;
				}
				cl.labels.push_back(Pair<int, int>(j + 1, colon));
				j = colon + 1;
			}
			if (cl.labels.is_empty() && !cl.is_default) {
				return false;
			}
			cl.from = j;
			int depth = 0;
			while (j < to && !(depth == 0 && t[j].type == Tok::IDENT && (t[j].s == "case" || (t[j].s == "default" && t[j + 1].s == ":")))) {
				depth += (t[j].type == Tok::PUNCT && (t[j].s == "{" || t[j].s == "(" || t[j].s == "[")) ? 1 : ((t[j].type == Tok::PUNCT && (t[j].s == "}" || t[j].s == ")" || t[j].s == "]")) ? -1 : 0);
				j++;
			}
			cl.to = j;
			if (cl.from < cl.to && t[cl.from].s == "{" && match_close(cl.from, cl.to) == cl.to - 1) {
				cl.from++;
				cl.to--;
			}
			cl.ends = leaves(cl.from, cl.to);
			const int last = last_statement(cl.from, cl.to);
			if (last >= 0 && t[last].s == "break") {
				cl.to = last;
			}
			clauses.push_back(cl);
		}

		c.push_scope();
		Parser sp(t, subject_from, subject_to);
		const int root = sp.expression();
		if (sp.failed || sp.pos != subject_to) {
			return false;
		}
		Emitter em(sp, c);
		String subject = em.emit(root);
		if (!em.ok) {
			return false;
		}
		if (!em.is_pure(root)) {
			const String var = c.declare("_value");
			line(d, "var " + var + " = " + subject);
			subject = var;
		}
		bool wrap = false;
		for (const Clause &cl : clauses) {
			wrap = wrap || has_break(cl.from, cl.to);
		}
		String flag;
		int bd = d;
		if (wrap) {
			// One pass, so that a "break" inside an "if" leaves the switch only.
			Ctx::Loop loop;
			loop.is_switch = true;
			if (has_word(from, to, "continue")) {
				flag = c.declare("_continue");
				line(d, "var " + flag + " = false");
			}
			loop.continue_flag = flag;
			line(d, "while true:");
			c.loops.push_back(loop);
			bd = d + 1;
		}
		auto emit_clause = [&](uint32_t p_first) {
			const int lines_before = code_lines;
			c.push_scope();
			for (uint32_t q = p_first; q < clauses.size(); q++) {
				block(clauses[q].from, clauses[q].to, bd + 1);
				if (clauses[q].ends) {
					break; // Otherwise the next clause's body runs, too.
				}
			}
			c.pop_scope();
			if (code_lines == lines_before) {
				line(bd + 1, "pass");
			}
		};
		bool with_text = false;
		bool all_text = true;
		for (const Clause &cl : clauses) {
			for (const Pair<int, int> &label : cl.labels) {
				with_text = with_text || t[label.first].type == Tok::STR;
				all_text = all_text && t[label.first].type == Tok::STR;
			}
		}
		with_text = em.type_of(root) == "string" ? !all_text : with_text;
		int default_clause = -1;
		bool first = true;
		for (uint32_t q = 0; q < clauses.size(); q++) {
			if (clauses[q].is_default) {
				default_clause = q; // Its other labels go there anyway.
				continue;
			}
			String cond;
			for (const Pair<int, int> &label : clauses[q].labels) {
				String value;
				if (!expr(label.first, label.second, value)) {
					return false;
				}
				cond += (cond.is_empty() ? "" : " or ") + (with_text ? "CC.eq(" + subject + ", " + value + ")" : subject + " == " + value);
			}
			line(bd, (first ? "if " : "elif ") + cond + ":");
			first = false;
			emit_clause(q);
		}
		if (default_clause >= 0) {
			line(bd, first ? "if true:" : "else:");
			emit_clause(default_clause);
		} else if (first) {
			line(bd, "pass");
		}
		if (wrap) {
			line(bd, "break");
			c.loops.remove_at(c.loops.size() - 1);
			if (!flag.is_empty()) {
				line(d, "if " + flag + ":");
				emit_continue(c.loops.size(), d + 1);
			}
		}
		c.pop_scope(true);
		return true;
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
	String ts_name; // Merged from a base class and renamed: what it was called.
	int level = 0; // Merged from the base class this many levels up.
	LocalVector<String> params;
	LocalVector<String> param_types;
	LocalVector<Pair<int, int>> param_defaults; // Token ranges, (-1,-1) if none.
	LocalVector<String> property_params; // constructor(private x): also fields.
	String return_type;
	int body_from = -1, body_to = -1;
	bool expression_body = false; // "f = (x) => x + 1": the body is a value.
	bool is_static = false;
	bool accessor = false;
	bool rest = false; // The last parameter is "...x".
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

// ---------------------------------------------------------------------------
// Reading classes and modules
// ---------------------------------------------------------------------------

int _match_close(const Toks &t, int i, int end) {
	int depth = 0;
	for (int j = i; j < end; j++) {
		if (t[j].type != Tok::PUNCT) {
			continue;
		}
		if (t[j].s == "(" || t[j].s == "[" || t[j].s == "{") {
			depth++;
		} else if (t[j].s == ")" || t[j].s == "]" || t[j].s == "}") {
			if (--depth == 0) {
				return j;
			}
		}
	}
	return -1;
}

// "(a: T, private b = 1, {x, y})", with p_open and p_close at the parentheses.
void _parse_params(const Toks &t, const String &src, int p_open, int p_close, Method &r_method) {
	int start = p_open + 1;
	int depth = 0;
	for (int q = p_open + 1; q <= p_close; q++) {
		const String &s = t[q].s;
		if (q < p_close && t[q].type == Tok::PUNCT) {
			if (s == "(" || s == "[" || s == "{" || s == "<") {
				depth++;
			} else if (s == ")" || s == "]" || s == "}" || s == ">") {
				depth--;
			}
		}
		if (!(q == p_close || (s == "," && depth == 0))) {
			continue;
		}
		int a = start;
		start = q + 1;
		if (a >= q) {
			continue; // Trailing comma, or no parameters.
		}
		bool property = false;
		while (a + 1 < q && t[a].type == Tok::IDENT && t[a + 1].type == Tok::IDENT && (t[a].s == "public" || t[a].s == "private" || t[a].s == "protected" || t[a].s == "readonly")) {
			property = true;
			a++;
		}
		if (t[a].s == "...") {
			r_method.rest = true;
			a++;
		}
		if (t[a].s == "this") {
			continue; // Only a type.
		}
		String type;
		Pair<int, int> value(-1, -1);
		int nested = 0;
		int type_from = -1;
		int name_end = a + 1;
		if (t[a].type != Tok::IDENT) {
			const int m = _match_close(t, a, q);
			name_end = m < 0 ? q : m + 1;
		}
		for (int b = name_end; b < q; b++) {
			if (t[b].type == Tok::PUNCT) {
				if (nested == 0 && t[b].s == ":" && type_from < 0) {
					type_from = b + 1;
				} else if (nested == 0 && t[b].s == "=") {
					value = Pair<int, int>(b + 1, q);
					if (type_from >= 0) {
						type = src.substr(t[type_from].start, t[b - 1].end - t[type_from].start);
					}
					type_from = -1;
					break;
				}
				nested += (t[b].s == "(" || t[b].s == "[" || t[b].s == "{" || t[b].s == "<") ? 1 : ((t[b].s == ")" || t[b].s == "]" || t[b].s == "}" || t[b].s == ">") ? -1 : 0);
			}
		}
		if (type_from >= 0 && type_from < q) {
			type = src.substr(t[type_from].start, t[q - 1].end - t[type_from].start);
		}
		// A destructured parameter keeps its place, so the others stay right.
		const String name = t[a].type == Tok::IDENT ? t[a].s : "_arg" + itos(r_method.params.size());
		r_method.params.push_back(name);
		r_method.param_types.push_back(type);
		r_method.param_defaults.push_back(value);
		if (property) {
			r_method.property_params.push_back(name);
		}
	}
}

// Past a ": Type" at i, up to the "{" of a body, "=>" or the end.
int _skip_return_type(const Toks &t, int i, int end) {
	if (t[i].s != ":") {
		return i;
	}
	int j = i + 1;
	bool operand = true; // A "{" here is an object type, not the body.
	while (j < end) {
		const String &s = t[j].s;
		if (s == "{" && !operand) {
			return j;
		}
		if (s == "=>" || s == ";") {
			return j;
		}
		if (s == "{" || s == "(" || s == "[") {
			const int m = _match_close(t, j, end);
			if (m < 0) {
				return end;
			}
			j = m + 1;
			operand = false;
			continue;
		}
		operand = s == "|" || s == "&" || s == "<" || s == ",";
		j++;
	}
	return j;
}

// The type an initial value shows, for fields without an annotation.
String _type_of_init(const Toks &t, int from, int to) {
	if (from < 0 || from >= to) {
		return String();
	}
	const Tok &k = t[from];
	if (to - from == 1 || (to - from == 2 && k.s == "-")) {
		if (k.type == Tok::NUM || k.s == "-") {
			return "number";
		}
		if (k.s == "true" || k.s == "false") {
			return "boolean";
		}
		if (k.type == Tok::STR || k.type == Tok::TEMPLATE) {
			return "string";
		}
	}
	if (k.s == "[" && _match_close(t, from, to) == to - 1) {
		return "any[]";
	}
	if (k.s == "{" && _match_close(t, from, to) == to - 1) {
		return "object";
	}
	if (k.s == "new" && t[from + 1].type == Tok::IDENT) {
		int n = from + 1;
		while (n + 2 < to && t[n + 1].s == ".") {
			n += 2;
		}
		// Not "new Vec3().length()".
		int j = n + 1;
		int angle = 0;
		while (j < to && (t[j].s == "<" || angle > 0)) {
			angle += t[j].s == "<" ? 1 : (t[j].s == ">" ? -1 : (t[j].s == ">>" ? -2 : 0));
			j++;
		}
		if (j >= to || (t[j].s == "(" && _match_close(t, j, to) == to - 1)) {
			return t[n].s == "Array" ? String("any[]") : t[n].s;
		}
	}
	if (to - from >= 3 && t[from + 1].s == "(" && _match_close(t, from + 1, to) == to - 1) {
		if (k.s == "v3") {
			return "Vec3";
		}
		if (k.s == "v2") {
			return "Vec2";
		}
		if (k.s == "color") {
			return "Color";
		}
		if (k.s == "quat") {
			return "Quat";
		}
	}
	return String();
}

struct ClassDecl {
	String name;
	String base; // Name after "extends", without "cc.".
	int open = -1, close = -1;
	bool decorated = false; // Has @ccclass.
	LocalVector<Field> fields;
	LocalVector<Method> methods;

	bool has_method(const String &p_name) const {
		for (const Method &m : methods) {
			if (m.name == p_name) {
				return true;
			}
		}
		return false;
	}
	bool has_field(const String &p_name) const {
		for (const Field &f : fields) {
			if (f.name == p_name) {
				return true;
			}
		}
		return false;
	}
};

// Every class declared at the top level of the file.
LocalVector<ClassDecl> _find_classes(const Toks &t, const String &p_file_name) {
	LocalVector<ClassDecl> out;
	const int n = t.size() - 1;
	bool decorated = false;
	int depth = 0;
	for (int i = 0; i < n; i++) {
		if (t[i].type == Tok::PUNCT) {
			if (t[i].s == "@" && depth == 0 && (t[i + 1].s == "ccclass" || t[i + 1].s == "ccclass_")) {
				decorated = true;
			}
			depth += (t[i].s == "{" || t[i].s == "(") ? 1 : ((t[i].s == "}" || t[i].s == ")") ? -1 : 0);
			if (t[i].s == ";" && depth == 0) {
				decorated = false;
			}
			continue;
		}
		if (depth != 0 || t[i].type != Tok::IDENT || t[i].s != "class") {
			continue;
		}
		ClassDecl cd;
		int j = i + 1;
		if (t[j].type == Tok::IDENT && t[j].s != "extends") {
			cd.name = t[j].s;
			j++;
		} else {
			cd.name = p_file_name.validate_ascii_identifier(); // export default class extends ...
		}
		while (j < n && t[j].s != "{") {
			if (t[j].s == "extends" && t[j + 1].type == Tok::IDENT) {
				j++;
				while (t[j + 1].s == "." && t[j + 2].type == Tok::IDENT) {
					j += 2;
				}
				cd.base = t[j].s;
			}
			j++;
		}
		cd.open = j;
		cd.close = j < n ? _match_close(t, j, n) : -1;
		cd.decorated = decorated;
		decorated = false;
		out.push_back(cd);
		if (cd.close < 0) {
			break;
		}
		i = cd.close;
	}
	return out;
}

// The class scenes know the file by: its component. Cocos allows one per file.
int _main_class(const LocalVector<ClassDecl> &p_classes, const String &p_file_name) {
	if (p_classes.is_empty()) {
		return -1;
	}
	int best = 0;
	int best_score = -1;
	for (uint32_t i = 0; i < p_classes.size(); i++) {
		const ClassDecl &cd = p_classes[i];
		const int score = (!cd.base.is_empty() ? 4 : 0) + (cd.decorated ? 2 : 0) + (cd.name == p_file_name ? 1 : 0);
		if (score >= best_score + (cd.name == p_file_name || best_score < 0 ? 0 : 1)) {
			best = i;
			best_score = score;
		}
	}
	return best;
}

void _parse_members(const Toks &t, const String &p_source, ClassDecl &r_class) {
	const int class_close = r_class.close;
	int i = r_class.open + 1;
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
				const int close = _match_close(t, i, class_close);
				if (close < 0) {
					return;
				}
				args = p_source.substr(t[i].start + 1, t[close].start - t[i].start - 1);
				i = close + 1;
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
		if (t[i].s == "<") {
			// Generic method: name<T>(...).
			int angle = 0;
			while (i < class_close) {
				angle += t[i].s == "<" ? 1 : (t[i].s == ">" ? -1 : 0);
				i++;
				if (angle == 0) {
					break;
				}
			}
		}
		if (t[i].s == "(") {
			Method m;
			m.name = accessor ? (t[i - 2].s + "_" + name) : name;
			m.is_static = is_static;
			m.accessor = accessor;
			const int close = _match_close(t, i, class_close);
			if (close < 0) {
				return;
			}
			_parse_params(t, p_source, i, close, m);
			const int j = _skip_return_type(t, close + 1, class_close);
			if (j > close + 2) {
				m.return_type = p_source.substr(t[close + 2].start, t[j - 1].end - t[close + 2].start);
			}
			pending_export = false;
			pending_decorator = String();
			if (t[j].s == "{") {
				const int b = _match_close(t, j, class_close);
				if (b < 0) {
					return;
				}
				m.body_from = j + 1;
				m.body_to = b;
				i = b + 1;
				r_class.methods.push_back(m);
			} else {
				i = j + 1; // An overload or an abstract method: only a declaration.
			}
			continue;
		}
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
				if (depth == 0 && (s == "=" || s == ";" || (t[i].line > t[i - 1].line && t[i - 1].s != "|" && s != "|" && i > from))) {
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
				if (t[i].type == Tok::PUNCT) {
					if (s == "(" || s == "[" || s == "{") {
						depth++;
					} else if (s == ")" || s == "]" || s == "}") {
						depth--;
					}
				}
				i++;
			}
			f.init_to = i;
			// "onHit = (e) => { ... }" is a method, unless something replaces it.
			int a = f.init_from;
			if (t[a].s == "async") {
				a++;
			}
			if (t[a].s == "function") {
				a += t[a + 1].type == Tok::IDENT ? 2 : 1;
			}
			Method m;
			m.name = name;
			m.is_static = is_static;
			int after = -1;
			if (t[a].s == "(") {
				const int close = _match_close(t, a, f.init_to);
				if (close > 0) {
					_parse_params(t, p_source, a, close, m);
					after = _skip_return_type(t, close + 1, f.init_to);
				}
			} else if (t[a].type == Tok::IDENT && t[a + 1].s == "=>") {
				m.params.push_back(t[a].s);
				m.param_types.push_back(String());
				m.param_defaults.push_back(Pair<int, int>(-1, -1));
				after = a + 1;
			}
			const bool arrow = after > 0 && t[after].s == "=>";
			const int body = arrow ? after + 1 : after;
			if (after > 0 && (arrow || t[a - 1].s == "function" || t[a - 2].s == "function")) {
				if (t[body].s == "{" && _match_close(t, body, f.init_to) == f.init_to - 1) {
					m.body_from = body + 1;
					m.body_to = f.init_to - 1;
				} else if (arrow && t[body].s != "{") {
					m.body_from = body;
					m.body_to = f.init_to;
					m.expression_body = true;
				}
			}
			bool replaced = false;
			for (int q = r_class.open; q < class_close; q++) {
				replaced = replaced || (t[q].s == name && t[q - 1].s == "." && t[q - 2].s == "this" && t[q + 1].s == "=");
			}
			if (m.body_from >= 0 && !replaced && !f.exported) {
				r_class.methods.push_back(m);
				continue;
			}
		}
		r_class.fields.push_back(f);
	}
	// constructor(private x: T): a field that the constructor fills.
	for (const Method &m : r_class.methods) {
		for (const String &p : m.property_params) {
			if (!r_class.has_field(p)) {
				Field f;
				f.name = p;
				for (uint32_t q = 0; q < m.params.size(); q++) {
					if (m.params[q] == p) {
						f.ts_type = m.param_types[q];
					}
				}
				r_class.fields.push_back(f);
			}
		}
	}
}

static String output_source_root;
static String output_root;

// The .ts file an import names, or an empty string (packages, 'cc').
String _resolve_import(const String &p_from, const String &p_spec) {
	String path;
	if (p_spec.begins_with(".")) {
		path = p_from.get_base_dir().path_join(p_spec).simplify_path();
	} else if (p_spec.begins_with("db://assets/") && !output_source_root.is_empty()) {
		path = output_source_root.path_join(p_spec.trim_prefix("db://assets/")).simplify_path();
	} else {
		return String();
	}
	if (!path.ends_with(".ts")) {
		path = FileAccess::exists(path + ".ts") ? path + ".ts" : path.path_join("index.ts");
	}
	return FileAccess::exists(path) && path != p_from ? path : String();
}

struct ImportedName {
	String local, orig; // orig: "*" for a namespace import, "default".
	String spec;
};

// The names each "import ... from" statement brings in.
LocalVector<ImportedName> _read_imports(const Toks &t) {
	LocalVector<ImportedName> out;
	const int n = t.size() - 1;
	int depth = 0;
	for (int i = 0; i < n; i++) {
		if (t[i].type == Tok::PUNCT) {
			depth += t[i].s == "{" ? 1 : (t[i].s == "}" ? -1 : 0);
			continue;
		}
		if (depth != 0 || t[i].type != Tok::IDENT || t[i].s != "import" || t[i + 1].s == "(" || t[i + 1].s == "." || t[i - 1].s == ".") {
			continue;
		}
		int j = i + 1;
		if (t[j].s == "type" && t[j + 1].s != "from") {
			while (j < n && t[j].type != Tok::STR) {
				j++;
			}
			i = j;
			continue;
		}
		LocalVector<ImportedName> names;
		auto add = [&](const String &p_local, const String &p_orig) {
			ImportedName in;
			in.local = p_local;
			in.orig = p_orig;
			names.push_back(in);
		};
		if (t[j].type == Tok::IDENT && t[j].s != "from") {
			add(t[j].s, "default");
			j++;
			if (t[j].s == ",") {
				j++;
			}
		}
		if (t[j].s == "*" && t[j + 1].s == "as") {
			add(t[j + 2].s, "*");
			j += 3;
		}
		if (t[j].s == "{") {
			j++;
			while (j < n && t[j].s != "}") {
				if (t[j].type == Tok::IDENT && !(t[j].s == "type" && t[j + 1].type == Tok::IDENT && t[j + 1].s != "as")) {
					const String orig = t[j].s;
					String local = orig;
					if (t[j + 1].s == "as" && t[j + 2].type == Tok::IDENT) {
						local = t[j + 2].s;
						j += 2;
					}
					add(local, orig);
				}
				j++;
			}
			j++;
		}
		if (t[j].s == "from") {
			j++;
		}
		if (t[j].type == Tok::STR) {
			for (ImportedName &in : names) {
				in.spec = t[j].s;
				out.push_back(in);
			}
			i = j;
		}
	}
	return out;
}

// Another module, as far as this one needs to know it.
// Names declared as "name?: type" in the file's interfaces and object types.
void _optional_members(const Toks &t, HashSet<String> &r_names) {
	for (uint32_t i = 0; i + 2 < t.size(); i++) {
		if (t[i].type != Tok::IDENT || t[i + 1].type != Tok::IDENT || !(t[i].s == "interface" || (t[i].s == "type" && t[i + 2].s == "="))) {
			continue;
		}
		uint32_t k = i + 2;
		while (k < t.size() && t[k].s != "{" && t[k].s != ";" && t[k].s != "}") {
			k++;
		}
		if (k >= t.size() || t[k].s != "{") {
			continue;
		}
		int depth = 0;
		for (; k + 2 < t.size(); k++) {
			if (t[k].type == Tok::PUNCT) {
				depth += t[k].s == "{" || t[k].s == "(" ? 1 : (t[k].s == "}" || t[k].s == ")" ? -1 : 0);
				if (depth <= 0) {
					break;
				}
			} else if (t[k].type == Tok::IDENT && t[k + 1].s == "?" && t[k + 2].s == ":" && t[k - 1].s != "(" && t[k - 1].s != ",") {
				r_names.insert(t[k].s);
			}
		}
		i = k;
	}
}

struct Module {
	String path;
	bool has_content = false; // Anything that produces a script (not only types).
	HashSet<String> namespaces;
	HashSet<String> names; // Everything declared at the top level, and imports.
	LocalVector<ClassDecl> classes;
	int main = -1;
	LocalVector<ImportedName> imports;
	HashSet<String> optional_members;

	const ClassDecl *main_class() const { return main < 0 ? nullptr : &classes[main]; }
};

Module _load_module(const String &p_path) {
	Module mod;
	mod.path = p_path;
	const String source = FileAccess::get_file_as_string(p_path);
	const Toks t = _tokenize(source);
	_optional_members(t, mod.optional_members);
	mod.classes = _find_classes(t, p_path.get_file().get_basename());
	mod.main = _main_class(mod.classes, p_path.get_file().get_basename());
	for (ClassDecl &cd : mod.classes) {
		if (cd.close > 0) {
			_parse_members(t, source, cd);
		}
		mod.names.insert(cd.name);
		mod.has_content = true;
	}
	mod.imports = _read_imports(t);
	for (const ImportedName &in : mod.imports) {
		mod.names.insert(in.local);
	}
	int depth = 0;
	for (uint32_t q = 0; q + 1 < t.size(); q++) {
		if (t[q].type == Tok::PUNCT) {
			depth += t[q].s == "{" ? 1 : (t[q].s == "}" ? -1 : 0);
			continue;
		}
		if (t[q].type != Tok::IDENT || depth != 0 || t[q + 1].type != Tok::IDENT) {
			continue;
		}
		const String &s = t[q].s;
		if ((s == "module" || s == "namespace") && t[q + 2].s == "{") {
			mod.namespaces.insert(t[q + 1].s);
			mod.has_content = true;
		} else if (s == "enum" || s == "function" || s == "const" || s == "let" || s == "var") {
			mod.names.insert(t[q + 1].s);
			mod.has_content = true;
		}
	}
	return mod;
}

// Classes of 'cc' that are not components: their subclasses are plain objects.
bool _is_plain_cocos_class(const String &p_name) {
	for (const char *name : { "EventTarget", "Event", "Asset", "CCObject", "ValueType", "ScriptableObject", "Tween", "Error", "Array", "Map" }) {
		if (p_name == name) {
			return true;
		}
	}
	return false;
}

} // namespace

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
	String g = p_name.replace("$", "S_");
	// A member named like an engine class (this.ProgressBar) would read as the class.
	while (_is_gd_keyword(g) || _is_gd_function(g) || _reserved_members().has(g) || ClassDB::class_exists(g)) {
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

const char *CocosScript::event_binder_path() {
	return "res://cocos_runtime/cc_events.gd";
}

String CocosScript::event_binder_source() {
	return String("# Added by the Cocos Creator importer to scenes with EditBox event handlers:\n") +
			"# calls them with the edit box, as Cocos does.\n" +
			"extends Node\n\n\n" +
			"func _ready() -> void:\n" +
			"\tvar root: Node = owner if owner != null else get_parent()\n" +
			"\tfor ev in root.get_meta(&\"cocos_edit_events\", []):\n" +
			"\t\tvar edit := root.get_node_or_null(ev.control)\n" +
			"\t\tvar target := root.get_node_or_null(ev.target)\n" +
			"\t\tif edit == null or target == null:\n" +
			"\t\t\tcontinue\n" +
			"\t\tvar handler := Callable(target, ev.method)\n" +
			"\t\tvar custom: String = str(ev.custom)\n" +
			"\t\tmatch ev.signal:\n" +
			"\t\t\t\"text_changed\":\n" +
			"\t\t\t\tedit.text_changed.connect(func(text): _call(handler, [text, edit, custom]))\n" +
			"\t\t\t\"text_submitted\":\n" +
			"\t\t\t\tedit.text_submitted.connect(func(_text): _call(handler, [edit, custom]))\n" +
			"\t\t\t_:\n" +
			"\t\t\t\tedit.connect(ev.signal, func(): _call(handler, [edit, custom]))\n\n\n" +
			"func _call(handler: Callable, args: Array) -> void:\n" +
			"\tif handler.is_valid():\n" +
			"\t\thandler.callv(args.slice(0, handler.get_argument_count()))\n";
}

const char *CocosScript::helper_path() {
	return "res://cocos_runtime/cc.gd";
}

String CocosScript::translate(const String &p_source, const String &p_source_path, const HashMap<String, PropertyHint> &p_hints, Stats &r_stats, String &r_class_name) {
	const Toks t = _tokenize(p_source);
	const int n = t.size() - 1; // Excluding END.
	const String file_name = p_source_path.get_file().get_basename();

	LocalVector<Pair<int, int>> top_enums; // [start, end) of "enum X { ... }"
	for (int i = 0; i < n; i++) {
		if (t[i].type == Tok::IDENT && t[i].s == "enum" && i + 2 < n && t[i + 1].type == Tok::IDENT && t[i + 2].s == "{") {
			int j = i + 2;
			while (j < n && t[j].s != "}") {
				j++;
			}
			top_enums.push_back(Pair<int, int>(i, j + 1));
		}
	}
	LocalVector<ClassDecl> classes = _find_classes(t, file_name);
	for (ClassDecl &cd : classes) {
		if (cd.close < 0) {
			r_class_name = cd.name;
			r_stats.unreadable = true;
			return String();
		}
		_parse_members(t, p_source, cd);
	}
	const int main_index = _main_class(classes, file_name);
	const String class_name = main_index >= 0 ? classes[main_index].name : String();
	r_class_name = class_name;

	// Module level: imports, functions and variables outside the classes.
	struct Import {
		String local, orig, gd_path;
		bool is_class = false, is_namespace = false, is_ts_module = false;
	};
	HashMap<String, Module> modules; // By path; also the base classes' files.
	auto module_at = [&](const String &p_path) -> const Module & {
		if (!modules.has(p_path)) {
			modules[p_path] = _load_module(p_path);
		}
		return modules[p_path];
	};
	LocalVector<String> namespaces;
	LocalVector<Pair<String, Method>> namespace_functions; // (TS name inside the namespace, method)
	LocalVector<Import> imports;
	LocalVector<Method> module_functions;
	LocalVector<Field> module_vars;
	HashSet<String> cocos_names;
	HashSet<String> optional_members;
	_optional_members(t, optional_members);
	HashMap<String, Pair<String, String>> import_of; // Local name -> (path, name there).
	LocalVector<Pair<int, int>> untranslated; // Statements of the module itself.

	for (const ImportedName &in : _read_imports(t)) {
		if (in.spec == "cc") {
			cocos_names.insert(in.local);
			continue;
		}
		const String ts_path = _resolve_import(p_source_path, in.spec);
		if (ts_path.is_empty()) {
			continue;
		}
		const Module &info = module_at(ts_path);
		for (const String &name : info.optional_members) {
			optional_members.insert(name);
		}
		if (!info.has_content) {
			continue; // Types only: nothing to preload.
		}
		const String main = info.main_class() ? info.main_class()->name : String();
		if (!r_stats.dependencies.has(ts_path)) {
			r_stats.dependencies.push_back(ts_path);
		}
		Import im;
		im.local = in.local;
		im.orig = in.orig == "default" ? main : in.orig;
		im.gd_path = _gd_path_for(ts_path);
		im.is_namespace = in.orig == "*";
		im.is_class = !im.is_namespace && !main.is_empty() && im.orig == main;
		im.is_ts_module = !im.is_namespace && info.namespaces.has(im.orig);
		if (!im.is_namespace && !im.is_class && !im.is_ts_module && !info.names.has(im.orig)) {
			continue; // An interface or a type.
		}
		imports.push_back(im);
		import_of[in.local] = Pair<String, String>(ts_path, im.orig);
	}
	{
		Ctx scan_ctx;
		CocosScript::Stats scan_stats;
		Translator scan(p_source, t, scan_ctx, scan_stats);
		int i = 0;
		while (i < n) {
			bool skipped = false;
			for (const ClassDecl &cd : classes) {
				if (i >= cd.open && i <= cd.close) {
					i = cd.close + 1;
					skipped = true;
				}
			}
			for (const Pair<int, int> &en : top_enums) {
				if (i >= en.first && i < en.second) {
					i = en.second;
					skipped = true;
				}
			}
			if (skipped) {
				continue;
			}
			const Tok &k = t[i];
			if (k.s == ";" || (k.type == Tok::IDENT && (k.s == "export" || k.s == "declare" || k.s == "default" || k.s == "abstract"))) {
				i++;
				continue;
			}
			if (k.type == Tok::IDENT && k.s == "class") {
				while (i < n && t[i].s != "{") {
					i++;
				}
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
			if (k.type == Tok::IDENT && (k.s == "import" || k.s == "interface" || (k.s == "type" && t[i + 1].type == Tok::IDENT))) {
				const bool braces = k.s == "interface";
				if (braces) {
					while (i < n && t[i].s != "{") {
						i++;
					}
				}
				const int nx = scan.statement_end(i, n);
				i = nx > i ? nx : i + 1;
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
						_parse_params(t, p_source, q + 2, pc, m);
						const int b = _skip_return_type(t, pc + 1, close);
						const int bm = b < close && t[b].s == "{" ? scan.match_close(b, close) : -1;
						if (bm < 0) {
							break;
						}
						m.body_from = b + 1;
						m.body_to = bm;
						namespace_functions.push_back(Pair<String, Method>(t[q + 1].s, m));
						q = bm + 1;
						continue;
					}
					if (t[q].type == Tok::IDENT && (t[q].s == "const" || t[q].s == "let" || t[q].s == "var")) {
						const int nx = scan.statement_end(q, close);
						untranslated.push_back(Pair<int, int>(q, nx));
						q = MAX(nx, q + 1);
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
				const bool is_fn = t[j].s == "function";
				if (is_fn) {
					j += t[j + 1].type == Tok::IDENT ? 2 : 1;
				}
				if (t[j].s == "(") {
					const int pc = scan.match_close(j, n);
					const int after = pc > 0 ? _skip_return_type(t, pc + 1, n) : -1;
					if (pc > 0 && (is_fn ? t[after].s == "{" : t[after].s == "=>")) {
						fn_name = i + 1;
						fn_open = j;
					}
				}
			}
			if (fn_open >= 0) {
				Method m;
				m.name = t[fn_name].s;
				m.is_static = true;
				const int close = scan.match_close(fn_open, n);
				if (close < 0) {
					break;
				}
				_parse_params(t, p_source, fn_open, close, m);
				int b = _skip_return_type(t, close + 1, n);
				if (t[b].s == "=>") {
					b++;
					if (t[b].s != "{") {
						int next;
						m.body_from = b;
						m.body_to = scan.simple_end(b, n, next);
						m.expression_body = true;
						module_functions.push_back(m);
						i = MAX(next, b + 1);
						continue;
					}
				}
				const int bm = t[b].s == "{" ? scan.match_close(b, n) : -1;
				if (bm < 0) {
					i = MAX(b, i + 1); // An overload's declaration.
					continue;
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
				if (t[i + 2].s == ":" && j > i + 3) {
					f.ts_type = p_source.substr(t[i + 3].start, t[j - 1].end - t[i + 3].start);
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
			// "const { ccclass, property } = _decorator" is bookkeeping.
			if (!(t[i + 1].s == "{" && nx >= 2 && (t[nx - 1].s == "_decorator" || t[nx - 2].s == "_decorator")) && k.type != Tok::PUNCT) {
				untranslated.push_back(Pair<int, int>(i, MAX(nx, i + 1)));
			}
			i = nx > i ? nx : i + 1;
		}
	}
	if (classes.is_empty() && module_functions.is_empty() && module_vars.is_empty() && top_enums.is_empty() && namespace_functions.is_empty()) {
		return String(); // Types only (interfaces, declarations).
	}
	for (const Pair<String, Method> &nf : namespace_functions) {
		module_functions.push_back(nf.second);
	}

	// Whether a class, by the name it has in a module, is a component.
	const auto class_in = [&](const LocalVector<ClassDecl> &p_classes, const String &p_name) -> const ClassDecl * {
		for (const ClassDecl &cd : p_classes) {
			if (cd.name == p_name) {
				return &cd;
			}
		}
		return nullptr;
	};
	// The base of p_class: in the same file (r_path empty) or in another.
	const auto base_of = [&](const LocalVector<ClassDecl> &p_classes, const LocalVector<ImportedName> &p_imports, const String &p_path, const ClassDecl &p_class, String &r_path) -> const ClassDecl * {
		r_path = String();
		if (p_class.base.is_empty() || p_class.base == p_class.name) {
			return nullptr;
		}
		if (const ClassDecl *cd = class_in(p_classes, p_class.base)) {
			return cd;
		}
		for (const ImportedName &in : p_imports) {
			if (in.local != p_class.base) {
				continue;
			}
			const String path = _resolve_import(p_path, in.spec);
			if (path.is_empty() || path == p_source_path) {
				return nullptr;
			}
			const Module &mod = module_at(path);
			const ClassDecl *cd = in.orig == "default" ? mod.main_class() : class_in(mod.classes, in.orig);
			if (cd) {
				r_path = path;
			}
			return cd;
		}
		return nullptr;
	};
	const LocalVector<ImportedName> own_imports = _read_imports(t);
	struct Ancestor {
		const ClassDecl *decl = nullptr;
		String path; // Empty: this file.
	};
	// The translated classes p_class extends, nearest first.
	const auto ancestors_of = [&](const ClassDecl &p_class, bool &r_component) {
		LocalVector<Ancestor> out;
		const ClassDecl *cd = &p_class;
		String path;
		for (int guard = 0; guard < 32; guard++) {
			String next_path;
			const ClassDecl *base = nullptr;
			if (path.is_empty()) {
				base = base_of(classes, own_imports, p_source_path, *cd, next_path);
			} else {
				const Module &mod = modules[path];
				base = base_of(mod.classes, mod.imports, path, *cd, next_path);
				if (base && next_path.is_empty()) {
					next_path = path;
				}
			}
			if (!base) {
				r_component = !cd->base.is_empty() && !_is_plain_cocos_class(cd->base);
				return out;
			}
			Ancestor a;
			a.decl = base;
			a.path = next_path;
			out.push_back(a);
			cd = base;
			path = next_path;
		}
		r_component = false;
		return out;
	};

	// What all classes of the file share.
	Ctx shared;
	shared.self_path = _gd_path_for(p_source_path);
	shared.cocos_names = cocos_names;
	shared.optional_members = optional_members;
	shared.ui_script = p_source.contains("UITransform") || p_source.contains("Sprite") || p_source.contains("Label") || p_source.contains("Canvas") || p_source.contains("Graphics");
	shared.push_scope();
	for (const Pair<int, int> &en : top_enums) {
		shared.enums.insert(t[en.first + 1].s);
	}

	// The main class: with the members of base classes in this file merged in
	// (a script can't extend a class of its own), and extending the script of a
	// base class from another file.
	ClassDecl main_class;
	bool main_component = false;
	LocalVector<Ancestor> main_ancestors;
	HashSet<String> merged_classes;
	HashSet<String> inherited_names; // GDScript names the base scripts already use.
	if (main_index >= 0) {
		main_class = classes[main_index];
		LocalVector<Ancestor> all = ancestors_of(main_class, main_component);
		int level = 0;
		uint32_t first_script = 0;
		for (; first_script < all.size() && all[first_script].path.is_empty(); first_script++) {
			const ClassDecl &base = *all[first_script].decl;
			merged_classes.insert(base.name);
			level++;
			for (const Field &f : base.fields) {
				if (!main_class.has_field(f.name)) {
					main_class.fields.push_back(f);
				}
			}
			for (const Method &m : base.methods) {
				Method copy = m;
				copy.level = level;
				if (main_class.has_method(m.name)) {
					copy.ts_name = m.name;
					copy.name = "_super" + itos(level) + "_" + m.name; // Reached by super.x().
				}
				main_class.methods.push_back(copy);
			}
			main_class.base = base.base;
		}
		for (uint32_t q = first_script; q < all.size(); q++) {
			main_ancestors.push_back(all[q]);
			for (const Field &f : all[q].decl->fields) {
				inherited_names.insert(gd_member_name(f.name));
			}
			for (const Method &m : all[q].decl->methods) {
				inherited_names.insert(m.accessor ? gd_member_name(m.name.substr(4)) : gd_member_name(m.name));
			}
			for (const String &name : modules[all[q].path].names) {
				inherited_names.insert(name);
				inherited_names.insert(gd_member_name(name));
				inherited_names.insert("_" + name);
			}
			inherited_names.insert("_mod_" + all[q].path.get_file().get_basename().validate_ascii_identifier());
		}
	}
	const bool script_base = !main_ancestors.is_empty();
	// TypeScript keeps a field "Foo" and an imported class "Foo" apart; a script can't.
	for (const Field &f : main_class.fields) {
		inherited_names.insert(gd_member_name(f.name));
	}
	for (const Method &m : main_class.methods) {
		inherited_names.insert(gd_member_name(m.accessor ? m.name.substr(4) : m.name));
	}
	const auto free_name = [&](String p_name) {
		while (inherited_names.has(p_name)) {
			p_name += "_";
		}
		return p_name;
	};

	for (const Pair<int, int> &en : top_enums) {
		const String ename = t[en.first + 1].s;
		if (inherited_names.has(ename)) {
			shared.enum_names[ename] = free_name(ename); // The base script's file has one, too.
		}
	}
	for (const Method &m : module_functions) {
		shared.module_names[m.name] = free_name(gd_member_name(m.name));
	}
	for (const Field &f : module_vars) {
		shared.module_names[f.name] = free_name(gd_member_name(f.name));
		shared.module_vars.insert(f.name);
		const String type = f.ts_type.is_empty() ? _type_of_init(t, f.init_from, f.init_to) : _type_name(f.ts_type);
		if (!type.is_empty()) {
			shared.member_types["\x01" + f.name] = type;
		}
	}
	for (const String &ns : namespaces) {
		shared.namespaces[ns] = ns + "_";
	}
	for (const Pair<String, Method> &nf : namespace_functions) {
		// Inside the namespace, siblings are called by their bare names.
		if (!shared.module_names.has(nf.first)) {
			shared.module_names[nf.first] = shared.module_names.has(nf.second.name) ? shared.module_names[nf.second.name] : gd_member_name(nf.second.name);
		}
	}
	// Classes of this file: the main one is the script, the others are inside it.
	for (uint32_t q = 0; q < classes.size(); q++) {
		if (int(q) != main_index && !merged_classes.has(classes[q].name)) {
			shared.user_classes[classes[q].name] = free_name(gd_member_name(classes[q].name));
		}
	}
	// Imports: a class is its script; other names live in the module's script.
	String import_lines;
	HashSet<String> plain_classes; // User classes that aren't nodes.
	{
		HashMap<String, String> module_consts; // .gd path -> const name.
		HashSet<String> used;
		for (const Import &im : imports) {
			if (shared.module_names.has(im.local)) {
				continue;
			}
			if (im.is_class) {
				String name = im.local;
				while (_is_gd_keyword(name) || _reserved_members().has(name) || name == "CC" || used.has(name) || inherited_names.has(name) || ClassDB::class_exists(name)) {
					name = "_" + name;
				}
				used.insert(name);
				import_lines += "const " + name + " = preload(\"" + im.gd_path + "\")\n";
				shared.imports[im.local] = name;
				shared.user_classes[im.local] = name;
			} else {
				if (!module_consts.has(im.gd_path)) {
					String name = "_mod_" + im.gd_path.get_file().get_basename().validate_ascii_identifier();
					while (used.has(name) || inherited_names.has(name)) {
						name += "_";
					}
					used.insert(name);
					module_consts[im.gd_path] = name;
					import_lines += "const " + name + " = preload(\"" + im.gd_path + "\")\n";
				}
				if (im.is_ts_module) {
					shared.namespaces[im.local] = module_consts[im.gd_path] + "." + im.orig + "_";
					continue;
				}
				shared.imports[im.local] = im.is_namespace ? module_consts[im.gd_path] : module_consts[im.gd_path] + "." + gd_member_name(im.orig);
			}
			// Whether it is a component, for the types of fields.
			const Pair<String, String> *source = import_of.getptr(im.local);
			const ClassDecl *cd = source ? class_in(modules[source->first].classes, source->second) : nullptr;
			if (cd) {
				shared.user_classes[im.local] = shared.imports[im.local];
				String path = source->first;
				const ClassDecl *top = cd;
				for (int guard = 0; guard < 32; guard++) {
					String next;
					const Module &mod = module_at(path);
					const ClassDecl *base = base_of(mod.classes, mod.imports, path, *top, next);
					if (!base) {
						break;
					}
					top = base;
					path = next.is_empty() ? path : next;
				}
				if (top->base.is_empty() || _is_plain_cocos_class(top->base)) {
					plain_classes.insert(im.local);
				}
			}
		}
	}
	for (uint32_t q = 0; q < classes.size(); q++) {
		bool component = false;
		ancestors_of(classes[q], component);
		if (!component) {
			plain_classes.insert(classes[q].name);
		}
	}
	// What the classes that this file can reach declare.
	struct Reachable {
		String name; // As this file (or the class that led here) calls it.
		String path; // Empty: this file.
		const ClassDecl *decl = nullptr;
		int depth = 0;
	};
	LocalVector<Reachable> reachable;
	for (const ClassDecl &cd : classes) {
		Reachable known;
		known.name = cd.name;
		known.decl = &cd;
		reachable.push_back(known);
	}
	for (const KeyValue<String, Pair<String, String>> &kv : import_of) {
		Reachable known;
		known.name = kv.key;
		known.path = kv.value.first;
		const Module &mod = module_at(known.path);
		known.decl = kv.value.second == "default" ? mod.main_class() : class_in(mod.classes, kv.value.second);
		if (known.decl) {
			reachable.push_back(known);
		}
	}
	for (uint32_t q = 0; q < reachable.size(); q++) {
		const Reachable known = reachable[q];
		if (shared.class_members.has(known.name)) {
			continue;
		}
		HashMap<String, String> members;
		const ClassDecl *cd = known.decl;
		String path = known.path;
		for (int guard = 0; cd && guard < 32; guard++) {
			LocalVector<String> types;
			// "static instance = null" and "static get instance()" of a singleton.
			const auto own_type = [&](const String &p_name, bool p_static) {
				const String lower = p_name.to_lower();
				return p_static && (lower.contains("instance") || lower == "ins" || lower == "inst" || lower == "i") ? known.name : String();
			};
			const auto add = [&](const String &p_name, String p_type, bool p_static) {
				if (p_type.is_empty()) {
					p_type = own_type(p_name.trim_suffix("()"), p_static);
				}
				if (!members.has(p_name)) {
					members[p_name] = p_type;
					types.push_back(p_type.trim_suffix("[]"));
				}
			};
			for (const Field &f : cd->fields) {
				String type = _type_name(f.ts_type);
				if (type.is_empty() && !f.decorator_args.is_empty()) {
					bool list = false;
					type = _decorator_type(f.decorator_args, list);
					type += list && !type.is_empty() ? "[]" : "";
				}
				if (type.is_empty() && f.ts_type.is_empty() && path.is_empty()) {
					type = _type_of_init(t, f.init_from, f.init_to);
				}
				add(f.name, type, f.is_static);
			}
			for (const Method &m : cd->methods) {
				if (m.accessor) {
					if (m.name.begins_with("get_") || !cd->has_method("get_" + m.name.substr(4))) {
						add(m.name.substr(4), _type_name(m.return_type), m.is_static);
					}
				} else if (m.name != "constructor") {
					add(m.name + "()", _type_name(m.return_type), m.is_static);
					add(m.name, "function", false);
				}
			}
			// The classes of its members, which can be unknown in this file.
			for (const String &type : types) {
				if (known.depth >= 2 || type.is_empty() || shared.class_members.has(type)) {
					continue;
				}
				Reachable next;
				next.name = type;
				next.depth = known.depth + 1;
				const Module *mod = path.is_empty() ? nullptr : &module_at(path);
				next.decl = class_in(mod ? mod->classes : classes, type);
				next.path = path;
				if (!next.decl) {
					for (const ImportedName &in : mod ? mod->imports : own_imports) {
						if (in.local == type) {
							next.path = _resolve_import(mod ? path : p_source_path, in.spec);
							if (!next.path.is_empty() && next.path != p_source_path) {
								const Module &other = module_at(next.path);
								next.decl = in.orig == "default" ? other.main_class() : class_in(other.classes, in.orig);
							}
							break;
						}
					}
				}
				if (next.decl) {
					reachable.push_back(next);
				}
			}
			String next_path;
			const Module *mod = path.is_empty() ? nullptr : &module_at(path);
			const ClassDecl *base = mod ? base_of(mod->classes, mod->imports, path, *cd, next_path) : base_of(classes, own_imports, p_source_path, *cd, next_path);
			path = next_path.is_empty() ? path : next_path;
			cd = base;
		}
		shared.class_members[known.name] = members;
	}
	shared.lambda_body = &Translator::lambda_thunk;
	shared.template_code = &Translator::template_thunk;

	String out;
	out += "# Generated by the Cocos Creator importer from " + p_source_path.get_file() + ".\n";
	out += "# TypeScript that could not be translated safely is kept as \"# TODO(cocos):\"\n";
	out += "# comments. Cocos API calls go through " + String(helper_path()) + ", which converts\n";
	out += "# between Cocos' Y-up coordinates and Blazium's.\n";
	if (script_base) {
		const Ancestor &base = main_ancestors[0];
		const ClassDecl *file_class = modules[base.path].main_class();
		out += "extends \"" + _gd_path_for(base.path) + "\"" + (file_class && file_class->name != base.decl->name ? "." + gd_member_name(base.decl->name) : String()) + "\n\n";
	} else {
		out += (main_component || main_index < 0) ? "extends Node\n\n" : "extends RefCounted\n\n";
		out += "const CC = preload(\"" + String(helper_path()) + "\")\n";
	}
	out += import_lines + "\n";
	for (const Pair<int, int> &en : top_enums) {
		// "enum X { A, B = 2 }" is valid GDScript once members stop naming their
		// enum ("X.A + X.B"); string-valued enums become a constant dictionary.
		const String ename = t[en.first + 1].s;
		const String *renamed = shared.enum_names.getptr(ename);
		const String gd_ename = renamed ? *renamed : ename;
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
					Parser vp(t, r + 1, v);
					const int root = vp.expression();
					Emitter vem(vp, shared);
					if (!vp.failed && vp.pos == v && vp.nodes[root].kind == Expr::MEMBER && vp.nodes[vp.nodes[root].kids[0]].s == "KeyCode") {
						value = vem.emit(root);
					}
					if (value.is_empty()) {
						value = p_source.substr(t[r + 1].start, t[v - 1].end - t[r + 1].start);
					}
					value = value.replace(ename + ".", "").replace("\r", " ").replace("\n", " ").replace("\t", " ");
				}
				r = v;
			}
			items.push_back(Pair<String, String>(item, value));
			q = r + 1;
		}
		if (string_valued) {
			out += "const " + gd_ename + " = {";
			for (uint32_t k = 0; k < items.size(); k++) {
				out += (k ? ", " : "") + _quote(items[k].first) + ": " + (items[k].second.is_empty() ? itos(k) : items[k].second);
			}
			out += "}\n";
		} else {
			out += "enum " + gd_ename + " {";
			for (uint32_t k = 0; k < items.size(); k++) {
				out += (k ? ", " : " ") + items[k].first + (items[k].second.is_empty() ? String() : " = " + items[k].second);
			}
			out += " }\n";
		}
	}
	if (!top_enums.is_empty()) {
		out += "\n";
	}

	const auto emit_function = [&](Ctx &c, const Method &m, const String &p_name, const String &p_first_lines) -> String {
		Translator tr(p_source, t, c, r_stats);
		c.translator = &tr;
		c.in_static = m.is_static;
		c.loops.clear();
		c.push_scope();
		String sig = String(m.is_static ? "static func " : "func ") + p_name + "(";
		String lost;
		// JavaScript lets an override leave parameters out.
		const auto pad = [&]() {
			const int *wanted = m.is_static ? nullptr : c.base_params.getptr(m.name);
			for (int i = m.params.size() - (m.rest ? 1 : 0); wanted && i < *wanted; i++) {
				sig += (sig.ends_with("(") ? "" : ", ") + c.declare("_unused" + itos(i)) + " = null";
			}
		};
		for (uint32_t i = 0; i < m.params.size(); i++) {
			const String pg = c.declare(m.params[i]);
			const String type = _type_name(m.param_types[i]);
			if (!type.is_empty()) {
				c.local_types[pg] = type;
			}
			if (m.rest && i + 1 == m.params.size()) {
				if (type.is_empty()) {
					c.local_types[pg] = "any[]";
				}
				pad();
				sig += (sig.ends_with("(") ? "..." : ", ...") + pg;
				continue;
			}
			String def = "null";
			const Pair<int, int> &dr = m.param_defaults[i];
			String v;
			if (dr.first >= 0 && tr.expr(dr.first, dr.second, v) && !v.contains("\n")) {
				def = v;
				if (type.is_empty() && !_type_of_init(t, dr.first, dr.second).is_empty()) {
					c.local_types[pg] = _type_of_init(t, dr.first, dr.second);
				}
			} else if (dr.first >= 0) {
				lost += "\t# TODO(cocos): default value: " + pg + " = " + p_source.substr(t[dr.first].start, t[dr.second - 1].end - t[dr.first].start).strip_edges().replace("\n", " ") + "\n";
			}
			sig += (i ? ", " : "") + pg + " = " + def;
		}
		if (!m.rest) {
			pad();
			if (!m.is_static && c.base_rest.has(m.name)) {
				sig += (sig.ends_with("(") ? "..." : ", ...") + c.declare("_rest");
			}
		}
		String text = sig + "):\n" + lost + p_first_lines;
		tr.code_lines = p_first_lines.is_empty() ? 0 : 1;
		for (const String &p : m.property_params) {
			tr.line(1, c.members[p] + " = " + c.local(p));
		}
		if (m.expression_body) {
			String v;
			r_stats.statements++;
			if (tr.expr(m.body_from, m.body_to, v) && Emitter::_returns_value(v)) {
				tr.line(1, "return " + v);
				r_stats.translated++;
			} else if (tr.expression_statement(m.body_from, m.body_to, 1)) {
				r_stats.translated++;
			} else {
				tr.todo(1, m.body_from, m.body_to);
			}
		} else if (m.body_from >= 0) {
			tr.block(m.body_from, m.body_to, 1);
		}
		if (tr.code_lines == 0) {
			tr.out += "\tpass\n";
		}
		c.pop_scope();
		c.in_static = false;
		c.translator = nullptr;
		return text + tr.out + "\n";
	};

	// The members of a class, as GDScript at no indentation.
	const auto emit_class = [&](const ClassDecl &cd, bool p_component, bool p_script_base, const LocalVector<Ancestor> &p_ancestors, Ctx &c) -> String {
		String text;
		c.class_name = cd.name;
		c.is_component = p_component;
		c.script_base = p_script_base;
		HashSet<String> inherited; // TS names of the base scripts' members.
		LocalVector<String> accessor_props;
		const auto know_member = [&](const Field &f) {
			c.members[f.name] = gd_member_name(f.name);
			c.member_types[f.name] = !f.ts_type.is_empty() ? f.ts_type : (f.decorator_args.is_empty() ? _type_of_init(t, f.init_from, f.init_to) : f.decorator_args);
		};
		const auto know_method = [&](const Method &m, bool p_own) {
			const String gname = m.name == "constructor" ? String("_init") : gd_member_name(m.name);
			c.members[m.name] = gname;
			c.methods.insert(m.name);
			c.method_types[m.name] = m.return_type;
			if (m.accessor) {
				const String prop = m.name.substr(4);
				if (!c.members.has(prop)) {
					c.members[prop] = gd_member_name(prop);
					if (p_own) {
						accessor_props.push_back(prop);
					}
				}
				if (m.name.begins_with("get_")) {
					c.member_types[prop] = m.return_type;
				}
			}
		};
		for (int64_t q = int64_t(p_ancestors.size()) - 1; q >= 0; q--) {
			for (const Field &f : p_ancestors[q].decl->fields) {
				c.members[f.name] = gd_member_name(f.name);
				c.member_types[f.name] = f.ts_type.is_empty() ? f.decorator_args : f.ts_type;
				inherited.insert(f.name);
			}
			for (const Method &m : p_ancestors[q].decl->methods) {
				know_method(m, false);
				const int count = m.params.size() - (m.rest ? 1 : 0);
				c.base_params[m.name] = MAX(count, c.base_params.has(m.name) ? c.base_params[m.name] : 0);
				if (m.rest) {
					c.base_rest.insert(m.name);
				}
				inherited.insert(m.name);
				if (m.accessor) {
					inherited.insert(m.name.substr(4));
				}
			}
		}
		for (const Field &f : cd.fields) {
			know_member(f);
		}
		for (const Method &m : cd.methods) {
			know_method(m, true);
		}

		if (p_component) {
			if (!p_script_base) {
				text += "## The node this component lives on (the node itself, or the parent when the\n";
				text += "## component was imported as a child of a node with several scripts).\n";
				text += "var node:\n\tget:\n\t\treturn get_parent() if has_meta(&\"cocos_component_host\") else self\n\n";
			}
			text += "func _cc_classes() -> Array:\n\treturn [\"" + cd.name + "\"";
			for (const String &name : merged_classes) {
				text += main_class.name == cd.name ? ", \"" + name + "\"" : String();
			}
			for (const Ancestor &a : p_ancestors) {
				text += ", \"" + a.decl->name + "\"";
			}
			text += "]\n\n";
		}

		String init_lines; // Values for fields the base script declares.
		for (const Field &f : cd.fields) {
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
			const String simple = ts_type.get_slicec('|', 0).strip_edges();
			if (gtype.is_empty() && !simple.is_empty() && is_ascii_upper_case(simple[0]) && !plain_classes.has(simple) && !shared.enums.has(simple) && !simple.contains("<")) {
				gtype = "Node"; // Another component class.
			}
			// A plain class in a property: the scene's values become dictionaries,
			// which read the same ("item.id").
			const bool plain_array = plain_classes.has(simple.trim_suffix("[]")) && simple.ends_with("[]");
			const bool plain_value = plain_classes.has(simple);
			if (plain_array) {
				gtype = "Array";
			} else if (plain_value && f.exported) {
				// "= new X()": the object itself, which the scene's values go into.
				gtype = f.init_from >= 0 && t[f.init_from].s == "new" ? String() : String("Dictionary");
			}
			if (const PropertyHint *h = plain_array || plain_value ? nullptr : p_hints.getptr(f.name)) {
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
					if (!em.ok || init.contains("\n")) {
						init = String();
					}
				}
			}
			const bool init_null = init == "null" || (f.init_to - f.init_from == 1 && f.init_from >= 0 && t[f.init_from].s == "undefined");
			if (init_null) {
				init = String();
			}
			const bool can_export = f.exported && !gtype.is_empty() && !f.is_static && p_component;
			// Integer-looking defaults on float exports stay floats. Others keep
			// the whole number, like JavaScript.
			if (gtype == "float" && can_export && !init.is_empty() && init.is_valid_int()) {
				init += ".0";
			}
			if (inherited.has(f.name)) {
				if (f.init_from >= 0 && !f.is_static && (init_null || !init.is_empty())) {
					init_lines += "\t" + gname + " = " + (init_null ? String("null") : init) + "\n";
				} else if (f.init_from >= 0) {
					text += "# TODO(cocos): " + String(f.is_static ? "static " : "") + "value over the base class': " + f.name + " = " + p_source.substr(t[f.init_from].start, t[f.init_to - 1].end - t[f.init_from].start).strip_edges().replace("\n", " ") + "\n";
				}
				continue;
			}
			String decl = String(f.is_static ? "static var " : (can_export ? "@export var " : "var ")) + gname;
			if (!gtype.is_empty() && can_export) {
				decl += ": " + gtype; // Exports need a type; private fields stay dynamic.
			}
			if (init.is_empty() && !gtype.is_empty() && !_default_for(gtype).is_empty() && !can_export && f.init_from < 0) {
				init = gtype == "float" ? String("0") : _default_for(gtype);
			}
			if (!can_export) {
				gtype = String();
			}
			if (!init.is_empty()) {
				// A typed var needs a compatible value; drop the type if unsure.
				const bool literal_ok = gtype.is_empty() || (gtype == "float" && (init.is_valid_float() || init.begins_with("-") || init.begins_with("("))) || (gtype == "int" && init.is_valid_int()) || (gtype == "String" && init.begins_with("\"")) || (gtype == "bool" && (init == "true" || init == "false")) || (gtype != "float" && gtype != "int" && gtype != "String" && gtype != "bool" && init.begins_with(gtype)) || (gtype.begins_with("Array") && init == "[]") || (gtype == "Dictionary" && init.begins_with("{"));
				if (!literal_ok) {
					init = String();
				}
				if (!init.is_empty()) {
					decl += " = " + init;
				}
			}
			if (init.is_empty() && f.init_from >= 0 && f.init_to > f.init_from && !(f.init_to - f.init_from <= 2 && (t[f.init_from].s == "null" || t[f.init_from].s == "undefined"))) {
				text += "# TODO(cocos): initial value: " + p_source.substr(t[f.init_from].start, t[f.init_to - 1].end - t[f.init_from].start).strip_edges().replace("\n", " ") + "\n";
			}
			if (f.exported && !can_export && p_component && !plain_value) {
				text += "# TODO(cocos): @property " + f.name + (ts_type.is_empty() ? String() : ": " + ts_type.replace("\n", " ")) + " has no Blazium export type.\n";
			}
			text += decl + "\n";
		}
		for (const String &prop : accessor_props) {
			String parts;
			bool is_static = false;
			for (const Method &m : cd.methods) {
				is_static = is_static || (m.accessor && m.is_static && m.name.substr(4) == prop);
			}
			if (c.methods.has("get_" + prop)) {
				parts = "get = " + c.members["get_" + prop];
			}
			if (c.methods.has("set_" + prop)) {
				parts += (parts.is_empty() ? "" : ", ") + String("set = ") + c.members["set_" + prop];
			}
			text += String(is_static ? "static var " : "var ") + c.members[prop] + ":\n\t" + parts + "\n";
		}
		text += "\n";

		// Lifecycle: the helper calls onLoad, onEnable, start, onDisable and
		// onDestroy when Cocos would (see CC.component_ready).
		const auto any_method = [](const ClassDecl &p_class, std::initializer_list<const char *> p_names) {
			for (const char *name : p_names) {
				if (p_class.has_method(name)) {
					return true;
				}
			}
			return false;
		};
		const std::initializer_list<const char *> hooks = { "__preload", "onLoad", "onEnable", "start", "update", "lateUpdate", "onDisable", "onDestroy" };
		bool base_hooks = false;
		bool base_updates = false;
		for (const Ancestor &a : p_ancestors) {
			base_hooks = base_hooks || any_method(*a.decl, hooks);
			base_updates = base_updates || any_method(*a.decl, { "update", "lateUpdate" });
		}
		if (p_component && !base_hooks && any_method(cd, hooks)) {
			text += "func _ready() -> void:\n\tCC.component_ready(self)\n\n";
			text += "func _enter_tree() -> void:\n\tCC.component_enter(self)\n\n";
			text += "func _exit_tree() -> void:\n\tCC.component_exit(self)\n\n";
		}
		if (p_component && any_method(cd, { "update", "lateUpdate" })) {
			text += "func _process(delta: float) -> void:\n\tif CC.paused:\n\t\treturn\n";
			for (const char *name : { "update", "lateUpdate" }) {
				const Method *found = nullptr;
				for (const Method &m : cd.methods) {
					found = !found && m.name == name && !m.is_static ? &m : found;
				}
				for (const Ancestor &a : p_ancestors) {
					for (const Method &m : a.decl->methods) {
						found = !found && m.name == name && !m.is_static ? &m : found;
					}
				}
				if (found) {
					text += "\t" + c.members[name] + (found->params.is_empty() ? String("()") : String("(delta)")) + "\n";
				}
			}
			text += "\n";
		}
		if (!init_lines.is_empty() && !cd.has_method("constructor")) {
			text += "func _init():\n" + init_lines + "\n";
		}
		for (const Method &m : cd.methods) {
			c.super_names.clear();
			const String own = m.ts_name.is_empty() ? m.name : m.ts_name;
			for (const Method &other : cd.methods) {
				// The nearest declaration above m's own.
				const String name = other.ts_name.is_empty() ? other.name : other.ts_name;
				if (other.level > m.level && !c.super_names.has(name)) {
					c.super_names[name] = c.members[other.name];
				}
			}
			text += emit_function(c, m, c.members[m.name], own == "constructor" ? init_lines : String());
		}
		c.super_names.clear();
		return text;
	};

	Ctx c = shared;
	c.class_name = class_name;
	String main_text;
	if (main_index >= 0) {
		main_text = emit_class(main_class, main_component, script_base, main_ancestors, c);
	}

	// Module-level variables: shared, like a module's variables in TypeScript.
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
	for (const Pair<int, int> &u : untranslated) {
		// Code the module runs when it is loaded.
		Translator tr(p_source, t, shared, r_stats);
		r_stats.statements++;
		tr.todo(0, u.first, u.second);
		out += tr.out;
	}
	if (!untranslated.is_empty()) {
		out += "\n";
	}

	// The file's other classes.
	for (uint32_t q = 0; q < classes.size(); q++) {
		const ClassDecl &cd = classes[q];
		if (int(q) == main_index || merged_classes.has(cd.name)) {
			continue;
		}
		bool component = false;
		const LocalVector<Ancestor> ancestors = ancestors_of(cd, component);
		String base = component ? "Node" : "RefCounted";
		if (!ancestors.is_empty()) {
			const Ancestor &a = ancestors[0];
			if (a.path.is_empty() && (a.decl->name == class_name || merged_classes.has(a.decl->name))) {
				Translator tr(p_source, t, shared, r_stats);
				r_stats.statements++;
				tr.out = "# TODO(cocos): move this class to its own file; a class can't extend the script it is in.\n";
				tr.todo(0, cd.open - 1, cd.close + 1);
				out += tr.out + "\n";
				continue;
			}
			if (a.path.is_empty()) {
				base = shared.user_classes[a.decl->name];
			} else {
				const ClassDecl *file_class = modules[a.path].main_class();
				base = "\"" + _gd_path_for(a.path) + "\"" + (file_class && file_class->name != a.decl->name ? "." + gd_member_name(a.decl->name) : String());
			}
		}
		Ctx inner = shared;
		for (KeyValue<String, String> &kv : inner.module_names) {
			// An inner class doesn't see the static members of the script around it.
			kv.value = String("load(\"") + shared.self_path + "\")." + kv.value;
		}
		String text = emit_class(cd, component, !ancestors.is_empty(), ancestors, inner);
		out += "class " + shared.user_classes[cd.name] + " extends " + base + ":\n";
		bool code = false;
		for (const String &l : text.split("\n")) {
			out += l.is_empty() ? String("\n") : "\t" + l + "\n";
			code = code || (!l.is_empty() && !l.begins_with("#"));
		}
		out += code ? "\n" : "\tpass\n\n";
	}
	out += main_text;

	for (const Method &m : module_functions) {
		if (c.module_names.has(m.name)) {
			out += emit_function(c, m, c.module_names[m.name], String());
		}
	}
	return out;
}

String CocosScript::helper_source() {
	// In parts: some compilers limit the length of one literal.
	return String(R"GD(# Runtime helper for scripts generated by the Cocos Creator importer.
# Cocos is Y-up; Blazium 2D is Y-down. These functions take and return Cocos-style
# values (Vector3 positions, degrees) so translated code keeps its meaning.
extends RefCounted


static func get_position(n) -> Vector3:
	if n is Node3D:
		return n.position
	if n is Control:
		# Cocos positions the anchor point relative to the parent's anchor point.
		var p: Vector2 = n.position + n.pivot_offset
		var parent = n.get_parent()
		if parent is Control:
			p -= parent.pivot_offset
		elif parent == null and n.has_meta(&"_cc_detached"):
			return n.get_meta(&"_cc_detached")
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
		elif parent == null:
			# set_parent() places it. Without a parent, one that stretches with it
			# has no size to keep.
			n.set_meta(&"_cc_detached", v)
			if n.anchor_left != n.anchor_right or n.anchor_top != n.anchor_bottom:
				return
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
			# The anchor point is what Cocos positions; it doesn't move when the node turns or scales.
			n.position = _parent_transform(n).affine_inverse() * target - n.pivot_offset
		else:
			n.global_position = target


static func _parent_transform(n: CanvasItem) -> Transform2D:
	var parent = n.get_parent()
	return parent.get_global_transform() if parent is CanvasItem else Transform2D()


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
		# The angles that were set, as long as nothing else turned the node.
		var known: Array = n.get_meta(&"_cc_euler", [])
		if known.size() == 2 and known[1].is_equal_approx(n.quaternion):
			return known[0]
		return quat_to_euler(n.quaternion)
	if n is CanvasItem:
		return Vector3(0, 0, -rad_to_deg(n.rotation))
	return Vector3()


static func set_euler(n, a, b = null, c = null) -> void:
	var v: Vector3 = Vector3(a.x, a.y, a.z) if b == null else Vector3(a, b, c if c != null else 0.0)
	if n is Node3D:
		n.quaternion = quat_from_euler(v.x, v.y, v.z)
		n.set_meta(&"_cc_euler", [v, n.quaternion])
	elif n is CanvasItem:
		n.rotation = -deg_to_rad(v.z)


static func get_angle(n) -> float:
	return -rad_to_deg(n.rotation) if n is CanvasItem else float(_plain_get(n, "angle", 0.0))


# A property of something that is not a scene node (a script object or a
# dictionary standing in for a Cocos value).
## An optional member of a plain object: null when it is missing.
static func prop(n, key: String):
	return _plain_get(n, key, null)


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


## getChildByName / getChildByPath: names as Cocos had them.
static func child(n, path):
	if n is CCCollider:
		n = n.node
	if not n is Node:
		return null
	return n.get_node_or_null(NodePath(str(path))) if n.has_node(NodePath(str(path))) else find(n, str(path), n)


static func get_children(n) -> Array:
	if n is CCCollider:
		n = n.node
	if n is Node:
		return n.get_children().filter(func(x): return not x.has_meta(&"cocos_component_host"))
	return _plain_get(n, "children", [])


## .color: a tint on 2D/UI nodes, a light's colour, or a plain property.
static func get_color(n) -> Color:
	if n is Label:
		return n.get_theme_color(&"font_color") * n.self_modulate
	if n is RichTextLabel:
		return n.get_theme_color(&"default_color") * n.self_modulate
	if n is CanvasItem:
		return n.self_modulate
	if n is Light3D:
		return n.light_color
	return _plain_get(n, "color", Color.WHITE)


static func set_color(n, c) -> void:
	if n is Label or n is RichTextLabel:
		n.add_theme_color_override(&"font_color" if n is Label else &"default_color", c)
		n.self_modulate = Color.WHITE
	elif n is CanvasItem:
		n.self_modulate = c # Like Cocos, a tint is not passed on to the children.
	elif n is Light3D:
		n.light_color = c
	elif n != null:
		_plain_set(n, "color", c)


## component.enabled: a translated component stops processing; a renderer
## (sprite, label, mesh, light...) is hidden.
static func get_enabled(n) -> bool:
	if n is CCCollider:
		n = n.node
	if _is_component(n):
		return not n.get_meta(&"cocos_disabled", false)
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
	if _is_component(n):
		if get_enabled(n) != on:
			n.set_meta(&"cocos_disabled", not on)
			_update_component(n)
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
			n.position += n.quaternion * v # Not scaled.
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


## node.parent = p / setParent(p, keepWorldTransform) / p.addChild(node). The
## local position is kept, relative to the new parent's anchor point.
static func set_parent(n, parent, keep_world = false) -> void:
	if not n is Node:
		return
	if parent is CCCollider:
		parent = parent.node
	if parent == null:
		remove_from_parent(n)
		return
	if n.get_parent() == parent:
		return
	var inside: bool = n.is_inside_tree() and parent.is_inside_tree()
	var local = get_position(n) if n is CanvasItem else null
	var world = world_matrix(n) if inside and bool(keep_world) else null
	var spot = get_world_position(n) if inside and bool(keep_world) else null
	if inside:
		_moving += 1 # Not a removal: no onDisable, no onDestroy.
		n.get_parent().remove_child(n)
	elif n.get_parent():
		remove_from_parent(n)
	# onLoad runs once the node is in its place, so that it can move it.
	var outer = _held
	_held = []
	parent.add_child(n)
	n.remove_meta(&"_cc_detached")
	if world != null and n is Node3D:
		n.global_transform = world
	elif spot != null:
		set_world_position(n, spot)
	elif local != null:
		set_position(n, local)
	if inside:
		_moving -= 1
	var added: Array = _held
	_held = outer
	for c in added:
		if is_instance_valid(c):
			component_ready(c)
	# Its new parents can be on when the old ones were off, or the reverse.
	if outer == null and is_instance_valid(n):
		for c in _components_under(n):
			if is_instance_valid(c) and c.has_meta(&"_cc_state"):
				_update_component(c)


)GD"
				  R"GD(static func remove_from_parent(n) -> void:
	if n is Node and n.get_parent():
		var local = get_position(n) if n is CanvasItem else null
		_detaching += 1 # onDisable, but not onDestroy: it can come back.
		n.get_parent().remove_child(n)
		_detaching -= 1
		if local != null and is_instance_valid(n):
			set_position(n, local)


static func remove_all_children(n) -> void:
	for c in get_children(n):
		remove_from_parent(c)
		destroy(c)


# ---------------------------------------------------------------------------
# Component lifecycle. Cocos calls onLoad once the node is first active,
# onEnable whenever node and component are both on, start before the first
# update, onDisable when either goes off and onDestroy when the node is freed.
# ---------------------------------------------------------------------------

static var _moving := 0
static var _detaching := 0
static var _held = null # While set_parent() adds a node: components that are new.
static var _waiting := {} # A node that isn't ready -> the components to start after it.
static var _launching := false # During the onLoad calls of a new scene.
static var paused := false # director.pause()


static func _is_component(n) -> bool:
	return n is Node and n.has_method(&"_cc_classes")


## node.active / node.activeInHierarchy.
static func is_active(n) -> bool:
	if n is CCCollider:
		n = n.node
	if not n is Node:
		return bool(_plain_get(n, "active", n != null))
	return n.process_mode != Node.PROCESS_MODE_DISABLED and not (n is CanvasItem and not n.visible)


static func is_active_in_hierarchy(n) -> bool:
	if n is CCCollider:
		n = n.node
	if not n is Node or not n.is_inside_tree():
		return false
	while n is Node:
		if n.process_mode == Node.PROCESS_MODE_DISABLED:
			return false
		n = n.get_parent()
	return true


static func set_active(n, value) -> void:
	if n is CCCollider:
		n = n.node
	if not n is Node:
		if n != null:
			_plain_set(n, "active", value)
		return
	var on := bool(value)
	if "visible" in n:
		n.visible = on
	# Stops scripts, input, timers and physics below it, too.
	n.process_mode = Node.PROCESS_MODE_INHERIT if on else Node.PROCESS_MODE_DISABLED
	for c in _components_under(n):
		if is_instance_valid(c):
			_update_component(c)


static func _components_under(n: Node, out: Array = []) -> Array:
	if _is_component(n):
		out.append(n)
	# A node's own components come before its child nodes.
	var children := n.get_children()
	for c in children:
		if c.has_meta(&"cocos_component_host"):
			_components_under(c, out)
	for c in children:
		if not c.has_meta(&"cocos_component_host"):
			_components_under(c, out)
	return out


# Where a component is in its life. Copies of a node start their own.
static func _state_of(c: Node) -> Dictionary:
	var state: Dictionary = c.get_meta(&"_cc_state", {})
	if state.get("id", 0) != c.get_instance_id():
		state = {"id": c.get_instance_id()}
		c.set_meta(&"_cc_state", state)
	return state


# Nodes inside of dictionaries are saved as paths.
static func _resolve_nodes(from: Node, v):
	if v is NodePath:
		return from.get_node_or_null(v)
	if v is Array:
		return v.map(func(x): return _resolve_nodes(from, x))
	if v is Dictionary:
		var out := {}
		for k in v:
			out[k] = _resolve_nodes(from, v[k])
		return out
	return v


# Calls what a component's current state asks for.
static func _update_component(c: Node) -> void:
	var state := _state_of(c)
	var active: bool = is_active_in_hierarchy(c) and not state.get("destroyed", false)
	if active and not state.get("loaded", false):
		state["loaded"] = true
		for field in c.get_meta(&"cocos_data_fields", []):
			c.set(field, _resolve_nodes(c, c.get(field)))
		var data: Dictionary = c.get_meta(&"cocos_data_values", {})
		for field in data:
			var values: Dictionary = _resolve_nodes(c, data[field])
			if c.get(field) is Object:
				for k in values:
					c.get(field).set(k, values[k])
		if c.has_method(&"__preload"):
			c.call(&"__preload")
		if c.has_method(&"onLoad"):
			c.call(&"onLoad")
		active = is_instance_valid(c) and is_active_in_hierarchy(c)
	if not is_instance_valid(c):
		return
	var on: bool = active and get_enabled(c)
	if on == state.get("on", false):
		c.set_process(on and state.get("started", false))
		return
	state["on"] = on
	for timer in c.get_children(true):
		if timer is Timer and timer.has_meta(&"cocos_callback"):
			timer.paused = not on
	if on:
		c.set_process(state.get("started", false))
		if c.has_method(&"onEnable"):
			c.call(&"onEnable")
		if not state.get("started", false):
			_start_component.call_deferred(c.get_instance_id())
	else:
		c.set_process(false)
		if c.has_method(&"onDisable"):
			c.call(&"onDisable")


static func _start_component(id: int) -> void:
	var c = instance_from_id(id)
	if c == null or not c.is_inside_tree():
		return
	var state := _state_of(c)
	if state.get("started", false) or not state.get("on", false):
		return # Turned off before its first frame: starts when it is on again.
	state["started"] = true
	c.set_process(true)
	if c.has_method(&"start"):
		c.call(&"start")


## Called from _ready(). While a scene (or a branch) is being added, Blazium
## can't add nodes to its upper part, but onLoad may: it runs when all of it is
## there, parents first as in Cocos.
static func component_ready(c: Node) -> void:
	if _held != null:
		_held.append(c)
		return
	var top: Node = null
	var p := c.get_parent()
	while p != null:
		if not p.is_node_ready():
			top = p
		p = p.get_parent()
	if top == null:
		_begin_component(c)
		return
	var id := top.get_instance_id()
	if not _waiting.has(id):
		_waiting[id] = {}
		top.ready.connect(_begin_waiting.bind(id), CONNECT_ONE_SHOT)
	_waiting[id][c.get_instance_id()] = true


static func _begin_waiting(id: int) -> void:
	var ids: Dictionary = _waiting.get(id, {})
	_waiting.erase(id)
	var top = instance_from_id(id)
	if top == null:
		return
	var before := _launching
	_launching = true
	for c in _components_under(top):
		if is_instance_valid(c) and ids.erase(c.get_instance_id()):
			_begin_component(c)
	for left in ids: # Moved away by another one's onLoad.
		var c = instance_from_id(left)
		if c != null:
			_begin_component(c)
	_launching = before


static func _begin_component(c: Node) -> void:
	_update_component(c)
	if not is_instance_valid(c) or c.get_parent() == null:
		return
	# An animation or another scene part may turn the node on, too.
	var host: Node = c.get_parent() if c.has_meta(&"cocos_component_host") else c
	if host.has_signal(&"visibility_changed"):
		var id := c.get_instance_id()
		host.connect(&"visibility_changed", func(): _refresh_component.call_deferred(id))


static func _refresh_component(id: int) -> void:
	var c = instance_from_id(id)
	if c != null and c.is_inside_tree():
		_update_component(c)


static func component_enter(c: Node) -> void:
	if _moving == 0 and c.has_meta(&"_cc_state"):
		_update_component.call_deferred(c)


static func component_exit(c: Node) -> void:
	if _moving > 0 or not c.has_meta(&"_cc_state"):
		return
	var state := _state_of(c)
	if state.get("on", false):
		state["on"] = false
		c.set_process(false)
		if c.has_method(&"onDisable"):
			c.call(&"onDisable")
	if _detaching == 0:
		_component_destroyed(c)


static func _component_destroyed(c: Node) -> void:
	var state := _state_of(c)
	if state.get("loaded", false) and not state.get("destroyed", false):
		state["destroyed"] = true
		if c.has_method(&"onDestroy"):
			c.call(&"onDestroy")


## component.destroy(): only the component goes, its node stays.
static func destroy_component(c) -> void:
	if c is CCCollider:
		c = c.node
	if not c is Node:
		if c is Object and is_instance_valid(c) and c.has_method(&"destroy"):
			c.destroy() # A class of the game with a destroy() of its own.
		return
	if not _is_component(c) or c.has_meta(&"cocos_component_host"):
		if c.has_meta(&"cocos_component_host") or c.has_meta(&"cocos_component"):
			c.queue_free()
		else:
			set_enabled(c, false) # The node itself: what it does stops.
		return
	c.set_meta(&"cocos_disabled", true)
	_update_component(c)
	unschedule_all(c)
	_component_destroyed(c)


## isValid(x) / x.isValid.
static func is_valid(x) -> bool:
	if typeof(x) != TYPE_OBJECT:
		return x != null
	return is_instance_valid(x) and not (x is Node and x.is_queued_for_deletion())


static func set_sibling_index(n, index: int) -> void:
	if n.get_parent():
		n.get_parent().move_child(n, index)


static func instantiate(prefab):
	if prefab is PackedScene:
		return prefab.instantiate()
	if prefab is Node:
		var copy: Node = prefab.duplicate()
		for n in [copy] + copy.find_children("*", "", true, false):
			n.remove_meta(&"_cc_listeners") # The original's; the copy adds its own.
			for key in n.get_meta_list():
				if key.begins_with("cc_material_instance"):
					n.remove_meta(key)
		if copy is CanvasItem:
			set_position(copy, get_position(prefab))
		return copy
	return null


## Finds what a Cocos getComponent(Type) would: the node itself or the child the
## importer created for that component, or a node carrying that script.
static func get_component(n, type):
	if n is CCCollider:
		n = n.node
	if n == null:
		return null
	if type is Script:
		for c in _hosted(n):
			if is_instance_of(c, type):
				return c
		return null
	var type_name := str(type)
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
	for c in _hosted(n):
		var s = c.get_script()
		if (c.has_method(&"_cc_classes") and t in c._cc_classes()) or (s and s.resource_path.get_file().get_basename() == t):
			return c
	return null


# The node and the children that hold its further components.
static func _hosted(n) -> Array:
	return [n] + n.get_children().filter(func(x): return x.has_meta(&"cocos_component_host")) if n is Node else []


static func get_component_in_children(n, type_name):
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
			player.play(clip, -1, _clip_rate(player, clip))


# The speed asked for, over the one that the clip's keys already have.
static func _clip_rate(player: AnimationPlayer, clip: String) -> float:
	var speeds: Dictionary = player.get_meta(&"cocos_clip_speed", {})
	return speeds[clip] / player.get_animation(clip).get_meta(&"cocos_speed", 1.0) if speeds.has(clip) else 1.0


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
			player.play(clip, -1, _clip_rate(player, clip))


static func stop_animation(n) -> void:
	var player = n if n is AnimationPlayer else null
	if player == null and n:
		for c in n.get_children():
			if c is AnimationPlayer:
				player = c
	if player:
		player.stop()


## Component.schedule / scheduleOnce, as Timers owned by the component.
static func schedule(owner: Node, callback: Callable, interval: float = 0.0, repeat = -1, delay: float = 0.0) -> void:
	unschedule(owner, callback) # Scheduling again replaces it.
	var timer := Timer.new()
	timer.one_shot = true
	timer.set_meta(&"cocos_callback", callback)
	owner.add_child(timer, false, Node.INTERNAL_MODE_BACK) # Not one of node.children.
	# Cocos passes the time since the last call, and runs `repeat` extra times,
	# the first after `delay`.
	var state := [Time.get_ticks_usec(), 0]
	var times := -1 if not (repeat is int or (repeat is float and is_finite(repeat))) else int(repeat)
	timer.timeout.connect(func():
		var now := Time.get_ticks_usec()
		var dt: float = (now - state[0]) / 1000000.0
		state[0] = now
		state[1] += 1
		if times >= 0 and state[1] > times:
			timer.queue_free()
		else:
			timer.start(maxf(interval, 0.0001))
		_call(callback, [dt]))
	# A component that is off gets no calls until it is on (again).
	timer.paused = _is_component(owner) and owner.has_meta(&"_cc_state") and not _state_of(owner).get("on", false)
	if timer.is_inside_tree():
		timer.start(maxf(delay if delay > 0.0 else interval, 0.0001))
	else:
		timer.wait_time = maxf(delay if delay > 0.0 else interval, 0.0001)
		timer.autostart = true


static func schedule_once(owner: Node, callback: Callable, delay: float = 0.0) -> void:
	schedule(owner, callback, 0.0, 0, delay)


static func unschedule(owner: Node, callback: Callable) -> void:
	for c in owner.get_children(true):
		if c is Timer and c.get_meta(&"cocos_callback", Callable()) == callback:
			c.stop()
			c.queue_free()


static func unschedule_all(owner: Node) -> void:
	for c in owner.get_children(true):
		if c is Timer and c.has_meta(&"cocos_callback"):
			c.stop()
			c.queue_free()


## setTimeout(fn, ms).
static func set_timeout(owner: Node, callback: Callable, ms = 0) -> Timer:
	return _timer(owner, callback, ms, true)


## setInterval(fn, ms).
static func set_interval(owner: Node, callback: Callable, ms = 0) -> Timer:
	return _timer(owner, callback, ms, false)


# Module functions have no component: the scene stands in.
static func _owner_or_scene(owner: Node) -> Node:
	if owner != null:
		return owner
	var tree: SceneTree = Engine.get_main_loop()
	return tree.current_scene if tree.current_scene != null else tree.root


static func _timer(owner: Node, callback: Callable, ms, one_shot: bool) -> Timer:
	owner = _owner_or_scene(owner)
	var t := Timer.new()
	t.one_shot = one_shot
	t.wait_time = maxf(float(ms) / 1000.0, 0.001)
	t.timeout.connect(func():
		if callback.is_valid():
			callback.call()
		if one_shot:
			t.queue_free()
	)
	owner.add_child(t, false, Node.INTERNAL_MODE_BACK)
	if t.is_inside_tree():
		t.start()
	else:
		t.autostart = true
	return t


## clearTimeout / clearInterval.
static func clear_timer(t) -> void:
	if is_instance_valid(t) and t is Timer:
		t.stop()
		t.queue_free()


# Calls a listener with as many arguments as it takes.
# For collisions: nodes can't be turned off, moved or added while the physics
# engine reports them, but the listeners do that.
static func _call_later(callback: Callable, args: Array) -> void:
	(func():
		for x in args:
			var side = x.selfCollider if x is CCCollisionEvent else x
			var other = x.otherCollider if x is CCCollisionEvent else null
			if (side is CCCollider and not is_instance_valid(side.node)) or (other is CCCollider and not is_instance_valid(other.node)):
				return
		_call(callback, args)
	).call_deferred()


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
	var _start := Vector2()
	var propagationStopped := false
	var target = null
	var currentTarget = null

	func getPreviousLocation() -> Vector2:
		return _location - _delta

	func getUIPreviousLocation() -> Vector2:
		return _location - _delta

	func getStartLocation() -> Vector2:
		return _start

	func getUIStartLocation() -> Vector2:
		return _start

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
	if keycode >= KEY_KP_0 and keycode <= KEY_KP_9:
		return 96 + keycode - KEY_KP_0
	if keycode >= KEY_F1 and keycode <= KEY_F12:
		return 112 + keycode - KEY_F1
	return keycode


static var _touch_start := {} # Touch index -> where it began.


# Wraps a Blazium input event; null when Cocos has no matching event. p_xform
# takes the event's coordinates to the viewport's.
static func _wrap(e: InputEvent, viewport_height: float, p_xform := Transform2D()) -> CCEvent:
	var ev := CCEvent.new()
	if e is InputEventMouse or e is InputEventScreenTouch or e is InputEventScreenDrag:
		var at: Vector2 = p_xform * e.position
		ev._location = Vector2(at.x, viewport_height - at.y)
	# A mouse event made from a touch: the touch event itself comes, too.
	var emulated := e is InputEventMouse and e.device == InputEvent.DEVICE_ID_EMULATION
	if e is InputEventMouseButton:
		if e.button_index == MOUSE_BUTTON_WHEEL_UP or e.button_index == MOUSE_BUTTON_WHEEL_DOWN:
			if not e.pressed:
				return null
			ev.types = ["MOUSE_WHEEL"]
			ev._scroll = Vector2(0, 120 if e.button_index == MOUSE_BUTTON_WHEEL_UP else -120)
		else:
			ev.types = ["MOUSE_DOWN"] if e.pressed else ["MOUSE_UP"]
			if e.button_index == MOUSE_BUTTON_LEFT and not emulated:
				ev.types.append("TOUCH_START" if e.pressed else "TOUCH_END")
			ev._button = {MOUSE_BUTTON_LEFT: 0, MOUSE_BUTTON_MIDDLE: 1, MOUSE_BUTTON_RIGHT: 2}.get(e.button_index, 0)
	elif e is InputEventMouseMotion:
		ev.types = ["MOUSE_MOVE"]
		if e.button_mask & MOUSE_BUTTON_MASK_LEFT and not emulated:
			ev.types.append("TOUCH_MOVE")
		var moved := p_xform.basis_xform(e.relative)
		ev._delta = Vector2(moved.x, -moved.y)
	elif e is InputEventScreenTouch:
		ev.types = ["TOUCH_START"] if e.pressed else (["TOUCH_CANCEL"] if e.canceled else ["TOUCH_END"])
		ev._id = e.index
	elif e is InputEventScreenDrag:
		ev.types = ["TOUCH_MOVE"]
		var dragged := p_xform.basis_xform(e.relative)
		ev._delta = Vector2(dragged.x, -dragged.y)
		ev._id = e.index
	elif e is InputEventKey:
		ev.types = ["KEY_UP"] if not e.pressed else (["KEY_PRESSING"] if e.echo else ["KEY_DOWN", "KEY_PRESSING"])
		ev.keyCode = _cocos_key(e.keycode)
	else:
		return null
	if "TOUCH_START" in ev.types:
		_touch_start[ev._id] = ev._location
	ev._start = _touch_start.get(ev._id, ev._location)
	return ev


# Button.EventType.CLICK, "click", Toggle.EventType.TOGGLE...: the control that
# raises the event and its signal, or an empty array.
static func _control_signal(n, type: String) -> Array:
	var kinds: Array = {
		"CLICK": [["BaseButton", &"pressed"]],
		"TOGGLE": [["BaseButton", &"toggled"]],
		"SLIDE": [["Range", &"value_changed"]],
		"TEXT_CHANGED": [["LineEdit", &"text_changed"]],
		"EDITING_DID_BEGAN": [["LineEdit", &"focus_entered"]],
		"EDITING_DID_ENDED": [["LineEdit", &"focus_exited"]],
		"EDITING_RETURN": [["LineEdit", &"text_submitted"]],
		"FINISHED": [["AnimationPlayer", &"animation_finished"]],
		"ENDED": [["AudioStreamPlayer", &"finished"]],
		"SCROLLING": [["ScrollContainer", &"scroll_started"]],
		"SCROLL_ENDED": [["ScrollContainer", &"scroll_ended"]],
		"SIZE_CHANGED": [["Control", &"resized"]],
	}.get(type.to_upper().replace("-", "_"), [])
	if kinds.is_empty() or not n is Node or n.has_user_signal(type):
		return []
	for k in kinds:
		for c in [n] + n.get_children():
			if c.is_class(k[0]):
				return [c, k[1]]
	return []


# "touch-start", "touchstart" (2.x) and TOUCH_START name the same event.
static func _event_name(type: String) -> String:
	var t := type.to_upper().replace("-", "_")
	for known in _NODE_INPUT_EVENTS:
		if t == known or t == known.replace("_", ""):
			return known
	return type


# Rigid bodies don't report the areas they enter: an area with their shapes does.
static func _trigger_probe(n: Node) -> Node:
	for c in n.get_children(true):
		if c.has_meta(&"_cc_probe"):
			return c
	var probe: Node = Area3D.new() if n is Node3D else Area2D.new()
	probe.set_meta(&"_cc_probe", true)
	probe.monitorable = false
	probe.collision_layer = 0
	probe.collision_mask = n.collision_mask
	for c in n.get_children():
		if c is CollisionShape3D or c is CollisionShape2D or c is CollisionPolygon2D:
			var copy: Node = c.duplicate(0)
			for grandchild in copy.get_children():
				copy.remove_child(grandchild)
				grandchild.free()
			probe.add_child(copy)
	n.add_child(probe, false, Node.INTERNAL_MODE_BACK)
	return probe


## node.on(type, callback): input events on UI nodes, events of the controls,
## otherwise a user signal that node.emit(type, ...) raises.
static func on(n, type: String, callback: Callable, once: bool = false) -> void:
	if n == null:
		return
	if n is CCPhysics2D:
		n.on(type, callback)
		return
	if n is CCCollider and not _COLLISION_EVENTS.has(type):
		n = n.node
	var event := _event_name(type)
	for l in n.get_meta(&"_cc_listeners", []) if n is Object else []:
		if l[0] == type and l[1] == callback:
			return # Listens already.
	var w: Callable
	# The connections of this listener, as [object, signal, callable].
	var links := []
	if _COLLISION_EVENTS.has(type):
		if n is CCCollider:
			n = n.node
		var sig: String = _COLLISION_EVENTS[type]
		if sig.is_empty() or not n.has_signal(sig):
			push_warning("Cocos '%s' events on '%s' are not supported." % [type, n.name])
			return
		var self_ref := CCCollider.of(n)
		if type.ends_with("Contact") or type.ends_with("-contact"):
			w = func(other):
				_call_later(callback, [self_ref, CCCollider.of(other), CCContact2D.make(n, other) if n is CollisionObject2D else null])
		else:
			w = func(other):
				if other == n:
					return
				var ev := CCCollisionEvent.new()
				ev.type = type
				ev.selfCollider = self_ref
				ev.otherCollider = CCCollider.of(other)
				_call_later(callback, [ev])
		var area_sig := sig.replace("body", "area")
		if n is RigidBody3D or n is RigidBody2D:
			if type.begins_with("onTrigger"):
				links.append([_trigger_probe(n), area_sig, w])
			else:
				n.contact_monitor = true
				n.max_contacts_reported = maxi(n.max_contacts_reported, 8)
				links.append([n, sig, w])
				if n is RigidBody2D: # 2D contact callbacks also come from sensors.
					links.append([_trigger_probe(n), area_sig, w])
		else:
			links.append([n, sig, w])
			if n.has_signal(area_sig):
				links.append([n, area_sig, w])
	elif event in _NODE_INPUT_EVENTS:
		if not n is Control:
			push_warning("Cocos '%s' events on non-UI node '%s' are not supported." % [type, n.name])
			return
		if n.mouse_filter == Control.MOUSE_FILTER_IGNORE:
			n.mouse_filter = Control.MOUSE_FILTER_PASS # Now it listens; parents still hear it, as in Cocos.
		if event == "MOUSE_ENTER" or event == "MOUSE_LEAVE":
			w = func(): _call(callback, [CCEvent.new()])
			links.append([n, "mouse_entered" if event == "MOUSE_ENTER" else "mouse_exited", w])
		else:
			w = func(e: InputEvent):
				var ev := _wrap(e, n.get_viewport_rect().size.y, n.get_global_transform_with_canvas())
				if ev != null and "TOUCH_END" in ev.types and not Rect2(Vector2(), n.size).has_point(e.position):
					ev.types.erase("TOUCH_END") # Let go outside of the node.
					ev.types.append("TOUCH_CANCEL")
				if ev != null and event in ev.types:
					ev.type = type
					ev.target = n
					ev.currentTarget = n
					if once:
						off(n, type, callback)
					_call(callback, [ev])
					if ev.propagationStopped:
						n.accept_event()
			links.append([n, "gui_input", w])
	else:
		var control := _control_signal(n, type)
		if not control.is_empty():
			# The listener gets the component, as in Cocos.
			var source: Node = control[0]
			if source is AnimationPlayer:
				w = func(_clip): _call(callback, [type, source])
			elif control[1] in [&"toggled", &"value_changed", &"text_changed", &"text_submitted"]:
				w = func(_value): _call(callback, [source])
			else:
				w = func(): _call(callback, [source])
			links.append([source, control[1], w])
		else:
			if not n.has_user_signal(type) and not n.has_signal(type):
				n.add_user_signal(type)
			w = func(a = null, b = null, c = null):
				_call(callback, [a, b, c])
			links.append([n, type, w])
	if once and not event in _NODE_INPUT_EVENTS:
		var fire := w
		var taken := links
		links = []
		for l in taken:
			var again: Callable
			if l[0] == n and l[1] == type:
				again = func(a = null, b = null, c = null):
					off(n, type, callback)
					fire.call(a, b, c)
			elif fire.get_argument_count() == 0:
				again = func():
					off(n, type, callback)
					fire.call()
			else:
				again = func(a):
					off(n, type, callback)
					fire.call(a)
			links.append([l[0], l[1], again])
	for l in links:
		l[0].connect(l[1], l[2])
	var listeners: Array = n.get_meta(&"_cc_listeners", [])
	listeners.append([type, callback, links])
	n.set_meta(&"_cc_listeners", listeners)


)GD"
				  R"GD(static func off(n, type: String, callback: Callable = Callable()) -> void:
	if n is CCPhysics2D:
		n.off(type, callback)
		return
	if n is CCCollider:
		n = n.node
	if not is_instance_valid(n) or not n.has_meta(&"_cc_listeners"):
		return
	var listeners: Array = n.get_meta(&"_cc_listeners")
	for l in listeners.duplicate():
		if l[0] == type and (callback.is_null() or l[1] == callback):
			for link in l[2]:
				if is_instance_valid(link[0]) and link[0].is_connected(link[1], link[2]):
					link[0].disconnect(link[1], link[2])
			listeners.erase(l)


)GD"
				  R"GD(## input.on(type, callback): window-wide input, like Cocos' global input.
static func input_on(owner: Node, type: String, callback: Callable, once: bool = false) -> void:
	owner = _owner_or_scene(owner)
	var root: Window = owner.get_tree().root
	var event := _event_name(type)
	var owner_id := owner.get_instance_id()
	var listeners: Array = root.get_meta(&"_cc_input", [])
	for l in listeners:
		if l[0] == type and l[1] == callback:
			return # Listens already.
	var entry := [type, callback, Callable()]
	var w := func(e: InputEvent):
		if instance_from_id(owner_id) == null:
			_input_drop(root, entry) # Its scene is gone. Others keep listening.
			return
		# Window coordinates -> the design resolution the scene is laid out in.
		var ev := _wrap(e, root.get_visible_rect().size.y, root.get_final_transform().affine_inverse())
		if ev != null and event in ev.types:
			ev.type = type
			if once:
				_input_drop(root, entry)
			_call(callback, [ev])
	root.window_input.connect(w)
	entry[2] = w
	listeners.append(entry)
	root.set_meta(&"_cc_input", listeners)


static func input_off(owner: Node, type: String, callback: Callable = Callable()) -> void:
	if owner != null and owner.is_inside_tree():
		_input_off(owner.get_tree().root, type, callback)
	else:
		_input_off(Engine.get_main_loop().root, type, callback)


static func _input_off(root: Window, type: String, callback: Callable) -> void:
	var listeners: Array = root.get_meta(&"_cc_input", [])
	for l in listeners.duplicate():
		if l[0] == type and (callback.is_null() or l[1] == callback):
			_input_drop(root, l)


static func _input_drop(root: Window, entry: Array) -> void:
	if entry[2].is_valid() and root.window_input.is_connected(entry[2]):
		root.window_input.disconnect(entry[2])
	var listeners: Array = root.get_meta(&"_cc_input", [])
	for i in range(listeners.size() - 1, -1, -1):
		if is_same(listeners[i], entry):
			listeners.remove_at(i)
	entry[2] = Callable()


# ---------------------------------------------------------------------------
# Scenes, lookups and timing
# ---------------------------------------------------------------------------

## The scene a node belongs to (the root of the imported Cocos scene).
static func get_scene(owner: Node) -> Node:
	owner = _owner_or_scene(owner)
	if owner == null or not owner.is_inside_tree():
		return null
	var n := owner
	while n.get_parent() != null and not (n.get_parent() is Window):
		n = n.get_parent()
	# A node that is kept across scenes is next to the current one.
	var current := n.get_tree().current_scene
	return current if current != null else n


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
			if path.get_extension() == "tscn" or path.get_extension() == "scn":
				_scene_paths[path.get_file().get_basename()] = path
				_scene_paths[path.trim_prefix("res://").get_basename()] = path
		)
	var key := scene_name.trim_prefix("db://assets/").trim_prefix("/").trim_suffix(".scene").trim_suffix(".fire")
	return _scene_paths.get(key, _scene_paths.get(key.get_file(), ""))


# Every resource below a folder, by its own name: exported games store some
# under others (x.tscn.remap, x.png.import), which this lists as x.tscn, x.png.
static func _index_files(dir: String, visit: Callable) -> void:
	for f in ResourceLoader.list_directory(dir):
		if f.ends_with("/"):
			if not f.begins_with("."):
				_index_files(dir.path_join(f.trim_suffix("/")), visit)
		else:
			visit.call(dir.path_join(f))


## director.loadScene(name[, onLaunched]).
static func load_scene(scene_name: String, callback = null, unloaded = null) -> bool:
	var path := _scene_path(scene_name)
	if path.is_empty():
		push_error("Cocos scene '%s' not found." % scene_name)
		return false
	var tree: SceneTree = Engine.get_main_loop()
	if callback is Callable or unloaded is Callable:
		# Once the new scene is there, so that find() sees it.
		tree.scene_changed.connect(func():
			for cb in [unloaded, callback]:
				if cb is Callable:
					_call(cb, [null, tree.current_scene])
		, CONNECT_ONE_SHOT)
	set_paused(false)
	tree.change_scene_to_file.call_deferred(path)
	return true


## director.preloadScene(name[, onProgress][, onLoaded]).
static func preload_scene(scene_name: String, a = null, b = null) -> void:
	var path := _scene_path(scene_name)
	if not path.is_empty():
		ResourceLoader.load_threaded_request(path)
	var callback = b if b is Callable else a
	if callback is Callable:
		_call.call_deferred(callback, [null if not path.is_empty() else "not found", null])


## director.pause() / resume(): no updates, physics, tweens or timers. The tree
## itself keeps running, so a Resume button still works.
static func set_paused(value: bool) -> void:
	if paused != value:
		paused = value
		if value:
			_time_scale = Engine.time_scale
		Engine.time_scale = 0.0 if value else _time_scale


static var _time_scale := 1.0


## director.addPersistRootNode(node): kept across scene changes.
static func persist(n: Node) -> void:
	if not n.is_inside_tree():
		n.tree_entered.connect(persist.bind(n), CONNECT_ONE_SHOT)
		return
	_persist_now.call_deferred(n.get_instance_id())


static func _persist_now(id: int) -> void:
	var n = instance_from_id(id)
	if n == null or not n.is_inside_tree() or n.get_parent() == n.get_tree().root:
		return
	_moving += 1 # Not a removal: no onDisable, no onDestroy.
	n.reparent(n.get_tree().root)
	_moving -= 1


static func visible_size(owner: Node) -> Vector2:
	return _owner_or_scene(owner).get_viewport().get_visible_rect().size


)GD") +
			String(R"GD(static func design_size() -> Vector2:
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
				if not _resources.has(key) or p.get_extension() == "tscn":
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
		f.set_value("storage", str(key), load("res://cocos_runtime/cc.gd").text(value))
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
	return Basis.from_euler(Vector3(deg_to_rad(x), deg_to_rad(y), deg_to_rad(z)), EULER_ORDER_YZX).get_rotation_quaternion() # The order Cocos turns in.


static func quat_to_euler(q: Quaternion) -> Vector3:
	var e := Basis(q).get_euler(EULER_ORDER_YZX)
	return Vector3(rad_to_deg(e.x), rad_to_deg(e.y), rad_to_deg(e.z))


static func quat_look(view: Vector3, up: Vector3 = Vector3.UP) -> Quaternion:
	return Basis.looking_at(view, up, true).get_rotation_quaternion() # +Z along the view.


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
	elif n is CanvasItem:
		n.rotation = -q.get_euler().z - _parent_transform(n).get_rotation()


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
	elif n is CanvasItem:
		var outer := _parent_transform(n).get_scale()
		n.scale = Vector2(v.x / outer.x if outer.x != 0.0 else 0.0, v.y / outer.y if outer.y != 0.0 else 0.0)


static func look_at(n, target, up = Vector3.UP) -> void:
	if n is Node3D and target is Vector3 and not n.global_position.is_equal_approx(target):
		n.look_at(target, up)


static func insert_child(n: Node, node: Node, index: int) -> void:
	set_parent(node, n)
	n.move_child(node, clampi(index, 0, n.get_child_count() - 1))


## node.forward / right / up in world space.
static func node_axis(n, axis: String) -> Vector3:
	var basis: Basis = world_matrix(n).basis.orthonormalized()
	return {"forward": -basis.z, "right": basis.x, "up": basis.y}[axis]


## uiTransform.convertToNodeSpaceAR(p) / convertToWorldSpaceAR(p).
static func to_node_space(n, p):
	var v: Vector3 = world_matrix_ar(n).affine_inverse() * Vector3(p.x, p.y, p.z if p is Vector3 else 0.0)
	return v if p is Vector3 else Vector2(v.x, v.y)


static func to_world_space(n, p):
	var v: Vector3 = world_matrix_ar(n) * Vector3(p.x, p.y, p.z if p is Vector3 else 0.0)
	return v if p is Vector3 else Vector2(v.x, v.y)


static func world_matrix_ar(n) -> Transform3D:
	var t := world_matrix(n)
	if n is Control:
		t.origin = get_world_position(n) # From the anchor point.
	return t


static func get_components(n, type_name) -> Array:
	var out := []
	if n == null:
		return out
	for c in [n] + n.get_children():
		if get_component(c, type_name) == c:
			out.append(c)
	return out


static func get_components_in_children(n, type_name) -> Array:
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
	if type is String and not _script_class(type).is_empty():
		return add_component(n, load(_script_class(type)))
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


)GD"
				   R"GD(static func set_font_size(n, size) -> void:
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
# Physics (2D converts Cocos' Y-up to Blazium's Y-down, and Box2D's meters,
# which Cocos uses for velocities and forces, to its 32 pixels each)
# ---------------------------------------------------------------------------

const PTM = 32.0


static func _v2(v) -> Vector2:
	return Vector2(v.x, -v.y)


static func _speed2(v) -> Vector2:
	return _v2(v) * PTM


# A point in Cocos' world space, relative to the body.
static func _lever(n: Node2D, p) -> Vector2:
	if p == null or p is bool:
		return Vector2.ZERO
	return Vector2(p.x, n.get_viewport_rect().size.y - p.y) - n.global_position


static func apply_force(n, f, p = null, _wake = null) -> void:
	if n is RigidBody3D:
		n.apply_force(f, p if p is Vector3 else Vector3.ZERO)
	elif n is RigidBody2D:
		n.apply_force(_speed2(f), _lever(n, p))


## applyLocalForce / Impulse / Torque: in the body's own axes.
static func apply_local_force(n, f, p = null) -> void:
	if n is RigidBody3D:
		n.apply_force(n.global_basis.orthonormalized() * f, n.global_basis.orthonormalized() * p if p is Vector3 else Vector3.ZERO)


static func apply_local_impulse(n, i, p = null) -> void:
	if n is RigidBody3D:
		n.apply_impulse(n.global_basis.orthonormalized() * i, n.global_basis.orthonormalized() * p if p is Vector3 else Vector3.ZERO)


static func apply_local_torque(n, t) -> void:
	if n is RigidBody3D:
		n.apply_torque(n.global_basis.orthonormalized() * t)


static func apply_central_force(n, f, _wake = null) -> void:
	if n is RigidBody3D:
		n.apply_central_force(f)
	elif n is RigidBody2D:
		n.apply_central_force(_speed2(f))


static func apply_impulse(n, i, p = null, _wake = null) -> void:
	if n is RigidBody3D:
		n.apply_impulse(i, p if p is Vector3 else Vector3.ZERO)
	elif n is RigidBody2D:
		n.apply_impulse(_speed2(i), _lever(n, p))


static func apply_central_impulse(n, i, _wake = null) -> void:
	if n is RigidBody3D:
		n.apply_central_impulse(i)
	elif n is RigidBody2D:
		n.apply_central_impulse(_speed2(i))


static func apply_torque(n, t, _wake = null) -> void:
	if n is RigidBody3D:
		n.apply_torque(t)
	elif n is RigidBody2D:
		n.apply_torque(-float(t) * PTM * PTM)


static func apply_torque_impulse(n, t, _wake = null) -> void:
	if n is RigidBody3D:
		n.apply_torque_impulse(t)
	elif n is RigidBody2D:
		n.apply_torque_impulse(-float(t) * PTM * PTM)


static func set_linear_velocity(n, v) -> void:
	if n is RigidBody3D:
		n.linear_velocity = v
	elif n is CharacterBody3D:
		n.velocity = v
	elif n is RigidBody2D:
		n.linear_velocity = _speed2(v)
	elif n is CharacterBody2D:
		n.velocity = _speed2(v)


static func get_linear_velocity(n):
	if n is RigidBody3D:
		return n.linear_velocity
	if n is CharacterBody3D:
		return n.velocity
	if n is RigidBody2D:
		return _v2(n.linear_velocity) / PTM
	if n is CharacterBody2D:
		return _v2(n.velocity) / PTM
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
		if n is Node and n.has_meta(&"_cc_probe"):
			n = n.get_parent()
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
	t.owner = _owner_or_scene(owner)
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
		inner._steps = _steps
		_steps = [{"kind": "sub", "t": inner, "n": 1}]
		return self

	func _repeat(times: int, other) -> void:
		if other != null:
			_steps.append({"kind": "sub", "t": other, "n": times})
		elif not _steps.is_empty():
			var inner = get_script().new()
			inner._steps = [_steps.pop_back()]
			_steps.append({"kind": "sub", "t": inner, "n": times})

	func start():
		stop()
		if owner == null or not is_instance_valid(owner):
			return self
		_tween = owner.create_tween()
		_build(_tween, owner, [target])
		var helper = load("res://cocos_runtime/cc.gd")
		for old in helper._active_tweens.duplicate(): # Killed with their owner.
			if old._tween == null or not old._tween.is_valid():
				helper._active_tweens.erase(old)
			elif _gone(old.target):
				old.stop()
		helper._active_tweens.append(self)
		_tween.finished.connect(func(): helper._active_tweens.erase(self))
		return self

	func stop():
		if _tween and _tween.is_valid():
			_tween.kill()
		load("res://cocos_runtime/cc.gd")._active_tweens.erase(self)
		return self

	# Freed objects can't even be asked for their type.
	static func _gone(x) -> bool:
		return typeof(x) == TYPE_OBJECT and not is_instance_valid(x)

	func _build(tw: Tween, tween_owner: Node, who: Array) -> void:
		# "who" is a list with the target: a tween can be part of several others,
		# and a function that keeps a freed node reports an error on each call.
		for s in _steps:
			match s.kind:
				"to", "by":
					# Each round of a repeat starts from where the last one ended.
					var states := []
					var on_start = s.o.get("onStart") if s.o is Dictionary else null
					tw.tween_callback(func():
						for st in states:
							st.from = null
						if on_start is Callable:
							load("res://cocos_runtime/cc.gd")._call(on_start, [who[0]])
					)
					var first_prop := true
					var first := true
					for key in s.p:
						if not first:
							tw.parallel()
						first = false
						var state := {"from": null}
						var to_value = s.p[key]
						var relative: bool = s.kind == "by"
						states.append(state)
						var custom = s.o.get("easing") if s.o is Dictionary else null
						var on_update = s.o.get("onUpdate") if s.o is Dictionary and first_prop else null
						first_prop = false
						var tweener := tw.tween_method(func(t: float):
							if _gone(who[0]):
								return
							if state.from == null:
								state.from = _prop_get(who[0], key)
							if custom is Callable:
								t = custom.call(t)
							var end_value = _sum(state.from, to_value) if relative else to_value
							_prop_set(who[0], key, _mix(state.from, end_value, t))
							if on_update is Callable:
								load("res://cocos_runtime/cc.gd")._call(on_update, [who[0], t])
						, 0.0, 1.0, maxf(s.d, 0.0001))
						if not custom is Callable:
							_ease(tweener, s.o)
					if s.o is Dictionary and s.o.get("onComplete") is Callable:
						tw.tween_callback(func(): load("res://cocos_runtime/cc.gd")._call(s.o.onComplete, [who[0]]))
				"set":
					tw.tween_callback(func():
						if _gone(who[0]):
							return
						for key in s.p:
							_prop_set(who[0], key, s.p[key])
					)
				"delay":
					tw.tween_interval(maxf(s.d, 0.0))
				"call":
					tw.tween_callback(func():
						if not _gone(who[0]):
							load("res://cocos_runtime/cc.gd")._call(s.f, [who[0]]))
				"visible":
					tw.tween_callback(func():
						if not _gone(who[0]) and (who[0] is CanvasItem or who[0] is Node3D):
							who[0].visible = s.v
					)
				"free":
					tw.tween_callback(func():
						if not _gone(who[0]) and who[0] is Node:
							who[0].queue_free()
					)
				"sub":
					var sub_tween := tween_owner.create_tween()
					s.t._build(sub_tween, tween_owner, who if s.t.target == null else [s.t.target])
					sub_tween.set_loops(s.n)
					tw.tween_subtween(sub_tween)
				"par":
					var first_par := true
					for other in s.ts:
						var sub_tween := tween_owner.create_tween()
						other._build(sub_tween, tween_owner, who if other.target == null else [other.target])
						if not first_par:
							tw.parallel()
						first_par = false
						tw.tween_subtween(sub_tween)

	func _prop_get(target, key):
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
			"color":
				return helper.get_color(target)
			"progress":
				return helper.progress_of(target)
			"rotation":
				return helper.get_rotation(target)
			"worldRotation":
				return helper.get_world_rotation(target)
			"worldScale":
				return helper.get_world_scale(target)
			"fontSize":
				return helper.get_font_size(target)
			"volume":
				if target is AudioStreamPlayer:
					return target.volume_linear
			"orthoHeight":
				return helper.get_ortho_height(target)
			"width", "height":
				return helper.get_width(target) if key == "width" else helper.get_height(target)
		if target is Dictionary:
			return target.get(key)
		return target.get(key) if target is Object else null

	func _prop_set(target, key, value) -> void:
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
				helper.set_content_size(target, value)
			"color":
				helper.set_color(target, value)
			"progress":
				helper.set_progress(target, value)
			"rotation":
				helper.set_rotation(target, value)
			"worldRotation":
				helper.set_world_rotation(target, value)
			"worldScale":
				helper.set_world_scale(target, value)
			"fontSize":
				helper.set_font_size(target, value)
			"orthoHeight":
				helper.set_ortho_height(target, value)
			"width":
				helper.set_width(target, value)
			"height":
				helper.set_height(target, value)
			_:
				if key == "volume" and target is AudioStreamPlayer:
					target.volume_linear = value
					return
				if target is Dictionary:
					target[key] = value
				elif target is Object:
					target.set(key, value)

	static func _sum(a, b):
		if a is Quaternion:
			return b * a
		if a is Vector3 and b is Vector2:
			b = Vector3(b.x, b.y, 0)
		elif a is Vector2 and b is Vector3:
			b = Vector2(b.x, b.y)
		return a + b

	static func _mix(a, b, t: float):
		if a is Vector3 and b is Vector2:
			b = Vector3(b.x, b.y, a.z)
		elif a is Vector2 and b is Vector3:
			b = Vector2(b.x, b.y)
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


)GD"
				   R"GD(static func _callr(callback: Callable, args: Array):
	if not callback.is_valid():
		return null
	return callback.callv(args.slice(0, callback.get_argument_count()))


## Calls a function value with the arguments it takes (JavaScript drops extras).
static func call_fn(f, args: Array = []):
	return _callr(f, args) if f is Callable else null


## JavaScript's idea of true: empty arrays, objects and zero vectors are true.
static func truthy(v) -> bool:
	match typeof(v):
		TYPE_NIL:
			return false
		TYPE_BOOL, TYPE_INT, TYPE_STRING, TYPE_STRING_NAME:
			return true if v else false
		TYPE_FLOAT:
			return v != 0.0 and not is_nan(v)
		TYPE_OBJECT:
			return is_instance_valid(v)
	return true


## a?.b: neither null nor freed.
static func exists(v) -> bool:
	return is_instance_valid(v) if typeof(v) == TYPE_OBJECT else v != null


## a || b and a && b as values; b is a function, called only when needed.
static func js_or(a, b: Callable):
	return a if truthy(a) else b.call()


static func js_and(a, b: Callable):
	return b.call() if truthy(a) else a


## The text JavaScript shows for a value: 3 rather than 3.0.
static func text(v) -> String:
	match typeof(v):
		TYPE_NIL:
			return "null"
		TYPE_FLOAT:
			if is_nan(v):
				return "NaN"
			if is_inf(v):
				return "Infinity" if v > 0 else "-Infinity"
			return str(int(v)) if v == floorf(v) and absf(v) < 1e15 else str(v)
		TYPE_ARRAY:
			return ",".join(PackedStringArray(v.map(func(x): return "" if x == null else text(x))))
	return str(v)


## a + b when either may be text.
static func add(a, b):
	if a is String or b is String:
		return (a if a is String else text(a)) + (b if b is String else text(b))
	return a + b


## a === b, where one is text and the other may not be.
static func eq(a, b) -> bool:
	var text_a := a is String or a is StringName
	var text_b := b is String or b is StringName
	return a == b if text_a == text_b else false


## +x and Number(x).
static func num(v):
	if v is String:
		var s: String = v.strip_edges()
		if s.is_empty():
			return 0
		if s.begins_with("0x"):
			return s.hex_to_int()
		return (s.to_int() if s.is_valid_int() else s.to_float()) if s.is_valid_float() else NAN
	if v is bool:
		return 1 if v else 0
	return v if v != null else 0


## x.name() and x.name of a value of unknown type. Translated scripts have
## members that Blazium's nodes have, too (show, hide...) under a name of their own.
static func call_member(o, name: String, args: Array):
	if o is Dictionary:
		return o[name].callv(args)
	if o is Object and o.has_method("cc_" + name):
		return o.callv("cc_" + name, args)
	return o.callv(name, args)


static func member(o, name: String):
	if o is Object and ("cc_" + name) in o:
		return o.get("cc_" + name)
	return _plain_get(o, name, null)


## State[1] -> "RUN", State["RUN"] -> 1.
static func enum_at(e: Dictionary, key):
	return e.get(key) if key is String else e.find_key(int(key) if key != null else null)


static func i32(v: int) -> int:
	v &= 0xFFFFFFFF
	return v - 0x100000000 if v >= 0x80000000 else v


# Keys that JavaScript treats as the same: 1, 1.0 and "1".
static func _key(d: Dictionary, k):
	if d.has(k):
		return k
	if k is float and k == floorf(k):
		k = int(k)
		if d.has(k):
			return k
	if k is int and d.has(str(k)):
		return str(k)
	if k is String and k.is_valid_int() and d.has(k.to_int()):
		return k.to_int()
	return k


## a[i]: null where JavaScript gives undefined.
static func at(a, i):
	if a is Dictionary:
		return a.get(_key(a, i))
	if a is String:
		return a[int(i)] if (i is int or i is float) and i >= 0 and i < a.length() else null
	if typeof(a) >= TYPE_ARRAY:
		return a[int(i)] if (i is int or i is float) and i >= 0 and i < a.size() else null
	if a is Object and i is String:
		return a.get(i)
	return a[i]


## a[i] = v: arrays grow as needed.
static func put(a, i, v) -> void:
	if a is Array:
		if not (i is int or i is float) or i < 0:
			return
		if int(i) >= a.size():
			a.resize(int(i) + 1)
		a[int(i)] = v
	elif a is Dictionary:
		a[_key(a, i)] = v
	elif a is Object and i is String:
		a.set(i, v)
	else:
		a[i] = v


## x.set(...), x.add(...)... on a value of unknown type; returns the new value.
static func change(x, method: String, args: Array):
	if x is Vector2 or x is Vector3 or x is Vector4:
		var v = args[0] if args.size() > 0 else null
		match method:
			"set":
				if args.size() == 1:
					return v
				var out = x
				for i in (2 if x is Vector2 else (3 if x is Vector3 else 4)):
					out[i] = float(args[i]) if i < args.size() else 0.0
				return out
			"normalize":
				return x.normalized()
			"add":
				return x + v
			"subtract":
				return x - v
			"multiplyScalar":
				return x * v
	if x is Color and method == "set":
		return args[0] if args.size() == 1 else Color8(args[0], args[1], args[2], args[3] if args.size() > 3 else 255)
	if x is Dictionary and method == "set":
		x[_key(x, args[0])] = args[1]
	elif x is Object:
		for m in [method, "cc_" + method]:
			var f := Callable(x, m)
			if x.get_script() != null and x.has_method(m) and not ClassDB.class_has_method(x.get_class(), m):
				_callr(f, args)
				break
	return x


static func push(a: Array, items: Array) -> int:
	a.append_array(items)
	return a.size()


static func slice(a, from = 0, to = null):
	var size: int = a.length() if a is String else a.size()
	var x := clampi(int(from) + (size if from < 0 else 0), 0, size)
	var y := size if to == null else clampi(int(to) + (size if to < 0 else 0), 0, size)
	if a is String:
		return a.substr(x, maxi(y - x, 0))
	return a.slice(x, maxi(x, y))


static func char_at(s: String, i) -> String:
	return s[int(i)] if i >= 0 and i < s.length() else ""


static func array_map(a, callback: Callable) -> Array:
	var out := []
	for i in a.size():
		out.append(_callr(callback, [a[i], i, a]))
	return out


static func array_filter(a, callback: Callable) -> Array:
	var out := []
	for i in a.size():
		if truthy(_callr(callback, [a[i], i, a])):
			out.append(a[i])
	return out


static func array_some(a, callback: Callable) -> bool:
	for i in a.size():
		if truthy(_callr(callback, [a[i], i, a])):
			return true
	return false


static func array_every(a, callback: Callable) -> bool:
	for i in a.size():
		if not truthy(_callr(callback, [a[i], i, a])):
			return false
	return true


static func array_reduce(a, callback: Callable, initial = _NONE):
	var no_initial: bool = initial is StringName and initial == _NONE
	var acc = (a[0] if a.size() > 0 else null) if no_initial else initial
	for i in range(1 if no_initial else 0, a.size()):
		acc = _callr(callback, [acc, a[i], i, a])
	return acc


## A JavaScript regular expression.
class CCRegex extends RefCounted:
	var _re: RegEx
	var _global := false
	var lastIndex := 0

	func test(s) -> bool:
		return _re.search(str(s)) != null

	func exec(s):
		var m := _re.search(str(s), lastIndex if _global else 0)
		lastIndex = m.get_end() if m != null and _global else 0
		return Array(m.strings) if m != null else null

	func match_(s: String):
		if not _global:
			return exec(s)
		var all := _re.search_all(s).map(func(m): return m.get_string())
		return all if all.size() > 0 else null


static func regex(pattern: String, flags := "") -> CCRegex:
	var r := CCRegex.new()
	r._re = RegEx.create_from_string(("(?i)" if flags.contains("i") else "") + ("(?m)" if flags.contains("m") else "") + ("(?s)" if flags.contains("s") else "") + pattern)
	r._global = flags.contains("g")
	return r


## s.replace(x, y): the first match, or all for a /g expression.
static func str_replace(s: String, what, by) -> String:
	if what is CCRegex:
		if not by is Callable:
			return what._re.sub(s, str(by), what._global)
		var out := ""
		var from := 0
		for m in what._re.search_all(s):
			out += s.substr(from, m.get_start() - from) + text(_callr(by, Array(m.strings)))
			from = m.get_end()
			if not what._global:
				break
		return out + s.substr(from)
	var i := s.find(str(what))
	if i < 0:
		return s
	return s.substr(0, i) + (text(_callr(by, [str(what)])) if by is Callable else str(by)) + s.substr(i + str(what).length())


static func split(s: String, sep) -> Array:
	if sep is CCRegex:
		var out := []
		var from := 0
		for m in sep._re.search_all(s):
			out.append(s.substr(from, m.get_start() - from))
			from = m.get_end()
		out.append(s.substr(from))
		return out
	return Array(s.split(str(sep)))


)GD"
				   R"GD(static func coalesce(a, b):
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
	if a == null:
		return
	if a is Dictionary:
		for k in a.keys():
			_call(callback, [a[k], k, a])
		return
	for i in a.size():
		_call(callback, [a[i], i, a])


static func array_find(a: Array, callback: Callable):
	for i in a.size():
		if truthy(_callr(callback, [a[i], i, a])):
			return a[i]
	return null


static func array_find_index(a: Array, callback: Callable) -> int:
	for i in a.size():
		if truthy(_callr(callback, [a[i], i, a])):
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
	return str(sep).join(PackedStringArray(a.map(func(x): return "" if x == null else text(x))))


static func sort(a: Array, compare := Callable()) -> Array:
	if compare.is_valid():
		a.sort_custom(func(x, y): return float(compare.call(x, y)) < 0.0)
	else:
		a.sort_custom(func(x, y): return text(x) < text(y)) # JavaScript sorts as text.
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
	return out)GD") +
			String(R"GD(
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
		if not callback.is_null():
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
		if n is Area2D:
			n.connect("area_entered", func(other):
				if n.get_instance_id() < other.get_instance_id():
					_fire("begin-contact", n, other))
			n.connect("area_exited", func(other):
				if n.get_instance_id() < other.get_instance_id():
					_fire("end-contact", n, other))

	func _fire(type: String, a: Node, b: Node) -> void:
		# Two bodies that both report a contact: once per pair, as in Cocos.
		if b is RigidBody2D and b.has_meta(&"_cc_global_contacts") and a is RigidBody2D and a.get_instance_id() > b.get_instance_id():
			return
		var helper = load("res://cocos_runtime/cc.gd")
		for cb in _contacts.get(type, []).duplicate():
			helper._call_later(cb, [CCCollider.of(a), CCCollider.of(b), CCContact2D.make(a, b)])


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


## collider.isTrigger / attachedRigidBody, on a body or an event's collider.
static func is_trigger(n) -> bool:
	if n is CCCollider:
		return n.isTrigger
	return n is Area3D or n is Area2D


static func rigid_body_of(n):
	if n is CCCollider:
		return n.attachedRigidBody
	return n if n is RigidBody3D or n is RigidBody2D else null


## jsonAsset.json, and a plain "json" member.
static func json_of(x):
	return x.data if x is JSON else at(x, "json")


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
		if absf(sweep) >= TAU:
			sweep = TAU if counterclockwise else -TAU
		elif counterclockwise:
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
		if not n.is_inside_tree():
			for c in _components_under(n):
				_component_destroyed(c)
		elif n.get_parent() != null:
			# Gone from its parent right away, freed at the end of the frame.
			_cancel_start(n)
		n.queue_free()


static func _cancel_start(n: Node) -> void:
	for c in _components_under(n):
		var state := _state_of(c)
		state["started"] = true # A pending start() is off.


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
)GD") +
			String(R"GD(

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


const _DIRECTOR_FRAME_EVENTS = ["begin_frame", "before_update", "after_update", "before_physics", "after_physics",
		"before_draw", "after_draw", "before_render", "after_render", "before_commit", "end_frame"]


## director.on(Director.EVENT_X, fn): per-frame events run on the tree's
## process frame; scene events when the current scene changes. Any other name
## is the game's own event, for director.emit().
static func director_on(owner: Node, type: String, callback: Callable, once := false) -> void:
	var tree: SceneTree = owner.get_tree() if owner != null and owner.is_inside_tree() else Engine.get_main_loop()
	var list: Array = tree.get_meta(&"_cc_director_listeners", [])
	for l in list:
		if l[0] == type and l[1] == callback:
			return # Listens already.
	var name := type.trim_prefix("event_").trim_prefix("director_")
	var sig := StringName("cc:" + type)
	var w := func(a = null, b = null, c = null): _call(callback, [a, b, c])
	if name in _DIRECTOR_FRAME_EVENTS:
		sig = &"process_frame"
		w = func(): _call(callback, [])
	elif name != type and name.contains("scene"):
		sig = &"tree_changed"
		var seen := [tree.current_scene.get_instance_id() if tree.current_scene != null and not _launching else 0]
		w = func():
			var scene := tree.current_scene
			if scene == null or scene.get_instance_id() == seen[0]:
				return
			seen[0] = scene.get_instance_id()
			if once:
				director_off(null, type, callback)
			_call(callback, [scene])
		if _launching:
			w.call_deferred() # The scene that is starting right now.
	elif not tree.has_user_signal(sig):
		tree.add_user_signal(sig)
	tree.connect(sig, w, CONNECT_ONE_SHOT if once and sig != &"tree_changed" else 0)
	list.append([type, callback, w, sig])
	tree.set_meta(&"_cc_director_listeners", list)


## director.emit(name, ...).
static func director_emit(type: String, a = null, b = null, c = null) -> void:
	var tree: SceneTree = Engine.get_main_loop()
	if tree.has_user_signal("cc:" + type):
		tree.emit_signal("cc:" + type, a, b, c)


static func director_off(owner: Node, type: String, callback := Callable()) -> void:
	var tree: SceneTree = owner.get_tree() if owner != null and owner.is_inside_tree() else Engine.get_main_loop()
	var list: Array = tree.get_meta(&"_cc_director_listeners", [])
	for l in list.duplicate():
		if l[0] == type and (callback.is_null() or l[1] == callback):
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
	if found[0] == "" or ResourceLoader.list_directory(found[0]).is_empty():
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
		# Grows around the anchor point, which stays in place.
		var anchor := get_anchor(n)
		var point: Vector2 = n.position + n.pivot_offset
		n.size = s
		n.pivot_offset = Vector2(anchor.x * n.size.x, (1.0 - anchor.y) * n.size.y)
		n.position = point - n.pivot_offset
	elif n is Object and "size" in n:
		n.size = s


static func set_width(n, v) -> void:
	set_content_size(n, float(v), get_height(n))


static func set_height(n, v) -> void:
	set_content_size(n, get_width(n), float(v))


## camera.orthoHeight: half of what the camera sees; Blazium stores the whole.
static func get_ortho_height(cam) -> float:
	if cam is Camera3D:
		return cam.size / 2.0
	return cam.get_viewport_rect().size.y / 2.0 / cam.zoom.y if cam is Camera2D else 0.0


static func set_ortho_height(cam, v) -> void:
	if cam is Camera3D:
		cam.size = float(v) * 2.0
	elif cam is Camera2D and float(v) > 0.0:
		cam.zoom = Vector2.ONE * (cam.get_viewport_rect().size.y / 2.0 / float(v))


static func is_body_type(n, kind: int) -> bool:
	if n is RigidBody3D or n is RigidBody2D:
		if not n.freeze:
			return kind == 1
		return kind == (4 if int(n.freeze_mode) == int(RigidBody3D.FREEZE_MODE_KINEMATIC) else 2)
	return kind == (4 if n is AnimatableBody3D or n is AnimatableBody2D else 2)


## audioSource.loop: a setting of the stream.
static func get_loop(n) -> bool:
	return n.get_meta(&"cocos_loop", false) if n is Node else false


static func set_loop(n, v) -> void:
	if not n is Node:
		return
	n.set_meta(&"cocos_loop", bool(v))
	apply_loop(n)


static func apply_loop(n) -> void:
	var s = n.stream if "stream" in n else null
	if s == null:
		return
	var on := bool(n.get_meta(&"cocos_loop", false))
	if s is AudioStreamWAV:
		s = s.duplicate()
		s.loop_mode = AudioStreamWAV.LOOP_FORWARD if on else AudioStreamWAV.LOOP_DISABLED
		s.loop_end = int(s.get_length() * s.mix_rate)
		n.stream = s
	elif "loop" in s:
		s = s.duplicate()
		s.loop = on
		n.stream = s


## audioSource.playOneShot(clip, volume).
static func play_one_shot(n, clip, volume = 1.0) -> void:
	if not n is Node or not clip is AudioStream:
		return
	var p := AudioStreamPlayer.new()
	p.stream = clip
	p.volume_linear = float(volume) * (n.volume_linear if "volume_linear" in n else 1.0)
	n.add_child(p, false, Node.INTERNAL_MODE_BACK)
	p.finished.connect(p.queue_free)
	p.play()


# The generated script that declares a component class.
static var _script_classes := {}


static func _script_class(cls: String) -> String:
	if _script_classes.is_empty():
		_script_classes[""] = ""
		_index_files("res://", func(path: String):
			if path.get_extension() == "gd" and not path.begins_with("res://cocos_runtime/"):
				_script_classes[path.get_file().get_basename()] = path)
	return _script_classes.get(cls, "")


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
	var cam_id: int = cam.get_instance_id()
	var copy_id := c.get_instance_id()
	var key := _rt_key(t)
	var follow := func():
		var from = instance_from_id(cam_id)
		var to = instance_from_id(copy_id)
		if to == null:
			return
		if from == null: # Its scene is gone.
			var view: Node = to.get_parent()
			to.queue_free()
			if view is SubViewport and view.get_child_count() == 1:
				_rt_viewports.erase(key)
				view.queue_free()
		elif from.is_inside_tree() and to.is_inside_tree():
			to.global_transform = from.global_transform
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
)GD");
}
