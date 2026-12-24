/**************************************************************************/
/*  test_yaml.h                                                           */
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

#pragma once

#include "core/crypto/crypto_core.h"
#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "core/io/json.h"
#include "core/io/resource_loader.h"
#include "core/io/resource_saver.h"
#include "core/math/color.h"
#include "core/math/rect2.h"
#include "core/math/vector2.h"
#include "core/math/vector2i.h"
#include "core/math/vector3.h"
#include "core/string/node_path.h"
#include "core/string/string_name.h"
#include "core/string/ustring.h"
#include "tests/test_macros.h"
#include "tests/test_utils.h"

#include "modules/yaml/yaml.h"
#include "modules/yaml/yaml_resource.h"

namespace TestYAML {

static String yaml_test_data_path(const String &p_file) {
	return TestUtils::get_executable_dir().path_join("../modules/yaml/tests/data").path_join(p_file);
}

// Turns the markers used in tests/data/expected/*.json into Godot values
// (same rules as the handoff's run_examples.gd).
static Variant yaml_test_decode(const Variant &p_value) {
	if (p_value.get_type() == Variant::DICTIONARY) {
		Dictionary d = p_value;
		if (d.size() == 1 && d.has("__float")) {
			String f = d["__float"];
			if (f == "inf") {
				return Math::INF;
			}
			if (f == "-inf") {
				return -Math::INF;
			}
			if (f == "nan") {
				return Math::NaN;
			}
			return f.to_float();
		}
		if (d.size() == 1 && d.has("__bytes_base64")) {
			CharString b64 = String(d["__bytes_base64"]).ascii();
			PackedByteArray out;
			out.resize(b64.length());
			size_t len = 0;
			CryptoCore::b64_decode(out.ptrw(), out.size(), &len, (const uint8_t *)b64.get_data(), b64.length());
			out.resize(len);
			return out;
		}
		Dictionary out;
		for (const KeyValue<Variant, Variant> &kv : d) {
			out[kv.key] = yaml_test_decode(kv.value);
		}
		return out;
	}
	if (p_value.get_type() == Variant::ARRAY) {
		Array a = p_value;
		Array out;
		for (int i = 0; i < a.size(); i++) {
			out.push_back(yaml_test_decode(a[i]));
		}
		return out;
	}
	if (p_value.get_type() == Variant::FLOAT) {
		double f = p_value;
		if (f == Math::floor(f) && Math::abs(f) < 9.0e15) {
			return (int64_t)f; // JSON numbers without the marker are ints.
		}
	}
	return p_value;
}

// Exact comparison: types (int vs float), key order and values.
static String yaml_test_diff(const Variant &p_got, const Variant &p_want, const String &p_path) {
	if (p_want.get_type() == Variant::FLOAT) {
		if (p_got.get_type() != Variant::FLOAT) {
			return vformat("%s: expected float, got %s", p_path, Variant::get_type_name(p_got.get_type()));
		}
		double g = p_got;
		double w = p_want;
		if (Math::is_nan(w) && Math::is_nan(g)) {
			return String();
		}
		return (g == w || Math::is_equal_approx(g, w)) ? String() : vformat("%s: %s != %s", p_path, p_got, p_want);
	}
	if (p_got.get_type() != p_want.get_type()) {
		return vformat("%s: expected %s, got %s (%s)", p_path, Variant::get_type_name(p_want.get_type()), Variant::get_type_name(p_got.get_type()), p_got.stringify());
	}
	if (p_want.get_type() == Variant::DICTIONARY) {
		Dictionary g = p_got;
		Dictionary w = p_want;
		Array gk = g.keys();
		Array wk = w.keys();
		if (gk.size() != wk.size()) {
			return vformat("%s: keys %s != %s", p_path, Variant(gk).stringify(), Variant(wk).stringify());
		}
		for (int i = 0; i < wk.size(); i++) {
			if (gk[i] != wk[i]) {
				return vformat("%s: keys %s != %s (order matters)", p_path, Variant(gk).stringify(), Variant(wk).stringify());
			}
			String d = yaml_test_diff(g[wk[i]], w[wk[i]], p_path + "." + wk[i].stringify());
			if (!d.is_empty()) {
				return d;
			}
		}
		return String();
	}
	if (p_want.get_type() == Variant::ARRAY) {
		Array g = p_got;
		Array w = p_want;
		if (g.size() != w.size()) {
			return vformat("%s: %d items, expected %d", p_path, g.size(), w.size());
		}
		for (int i = 0; i < w.size(); i++) {
			String d = yaml_test_diff(g[i], w[i], vformat("%s[%d]", p_path, i));
			if (!d.is_empty()) {
				return d;
			}
		}
		return String();
	}
	return p_got == p_want ? String() : vformat("%s: %s != %s", p_path, p_got.stringify(), p_want.stringify());
}

static bool yaml_test_bytes_contain(const PackedByteArray &p_bytes, const String &p_text) {
	CharString needle = p_text.utf8();
	const int n = needle.length();
	for (int i = 0; i + n <= p_bytes.size(); i++) {
		if (memcmp(p_bytes.ptr() + i, needle.get_data(), n) == 0) {
			return true;
		}
	}
	return false;
}

static Variant yaml_test_expected(const String &p_name) {
	String text = FileAccess::get_file_as_string(yaml_test_data_path("expected/" + p_name + ".json"));
	return yaml_test_decode(JSON::parse_string(text));
}

// Standard YAML is the default; the game's files use the game profile.
static Dictionary yaml_test_game_profile() {
	Dictionary d;
	d["merge_keys"] = true;
	d["godot_tags"] = true;
	d["allow_duplicate_keys"] = false;
	return d;
}

TEST_CASE("[YAML] Every example parses to its expected value") {
	const char *folders[] = { "arcade_monsters", "arcade_monsters_current", "game_profile", "conformance" };
	int checked = 0;
	for (const char *folder_name : folders) {
		const String folder = folder_name;
		const String dir = yaml_test_data_path("examples/" + folder);
		PackedStringArray files = DirAccess::get_files_at(dir);
		for (const String &file : files) {
			if (!file.ends_with(".yaml") || file == "errors_should_fail.yaml" || file == "duplicate_key.yaml") {
				continue;
			}
			const String name = file.get_basename();
			const String text = FileAccess::get_file_as_string(dir.path_join(file));
			Dictionary options = folder == "conformance" ? Dictionary() : yaml_test_game_profile();
			options["source_path"] = file;
			Variant want = yaml_test_expected(folder + "__" + name);
			Variant got = name == "multi_doc" ? Variant(YAML::parse_all(text, options)) : YAML::parse(text, options);
			const String diff = yaml_test_diff(got, want, folder + "/" + name);
			CHECK_MESSAGE(diff.is_empty(), diff);
			checked++;
		}
	}
	CHECK(checked == 23);
}

TEST_CASE("[YAML] Duplicate keys: error with the game profile, last value wins by default") {
	const String text = FileAccess::get_file_as_string(yaml_test_data_path("examples/game_profile/duplicate_key.yaml"));
	Ref<YAMLParseResult> strict = YAML::parse_detailed(text, yaml_test_game_profile());
	CHECK_FALSE(strict->is_ok());
	CHECK(strict->get_error_line() == 5);
	CHECK(strict->get_error_message() == "duplicate key 'battle' (first defined on line 4)");
	Dictionary standard = YAML::parse(text);
	CHECK(standard.size() == 2);
	CHECK(standard["battle"] == Variant("second"));
}

TEST_CASE("[YAML] Bad indentation is reported on line 6 without crashing") {
	const String text = FileAccess::get_file_as_string(yaml_test_data_path("examples/conformance/errors_should_fail.yaml"));
	Dictionary options;
	options["source_path"] = "errors_should_fail.yaml";
	Ref<YAMLParseResult> r = YAML::parse_detailed(text, options);
	CHECK_FALSE(r->is_ok());
	CHECK(r->get_error_line() == 6);
	CHECK(r->get_error_column() == 2);
	CHECK(r->get_error_message().contains("bad indentation"));
	CHECK(r->get_error_string().begins_with("errors_should_fail.yaml:6:2: "));
}

TEST_CASE("[YAML] Error messages") {
	Ref<YAMLParseResult> r = YAML::parse_detailed("a: 1\nbattle: x\nb: 2\nbattle: y\n", yaml_test_game_profile());
	CHECK_FALSE(r->is_ok());
	CHECK(r->get_error_line() == 4);
	CHECK(r->get_error_message() == "duplicate key 'battle' (first defined on line 2)");

	r = YAML::parse_detailed("defaults: &rival_defaults {a: 1}\nx:\n  <<: *rivl\n");
	CHECK_FALSE(r->is_ok());
	CHECK(r->get_error_line() == 3);
	CHECK(r->get_error_message() == "unknown alias '*rivl' (did you mean '*rival_defaults'?)");

	r = YAML::parse_detailed("lines:\n  - mordant: \"x\"\n   - mordant: \"y\"\n");
	CHECK_FALSE(r->is_ok());
	CHECK(r->get_error_line() == 3);
	CHECK(r->get_error_message() == "bad indentation: this '-' is at column 4 but the list above starts at column 3");

	r = YAML::parse_detailed("text: \"never closed\nnext: 1\n");
	CHECK_FALSE(r->is_ok());
	CHECK(r->get_error_line() == 2);
	CHECK(r->get_error_message().contains("closing quote is missing"));

	r = YAML::parse_detailed("pos: !Vector2 [1]\n", yaml_test_game_profile());
	CHECK_FALSE(r->is_ok());
	CHECK(r->get_error_line() == 1);
	CHECK(r->get_error_column() == 6);

	r = YAML::parse_detailed("a: [1, 2\n");
	CHECK_FALSE(r->is_ok());

	r = YAML::parse_detailed("\tkey: value\n");
	CHECK_FALSE(r->is_ok());
	CHECK(r->get_error_message().contains("tab"));

	// Duplicate keys are allowed by default (standard YAML); the last one wins.
	Dictionary d = YAML::parse("a: 1\na: 2\n");
	CHECK(int(d["a"]) == 2);
}

TEST_CASE("[YAML] Raw control characters are rejected with their position") {
	const char32_t controls[] = { 0x01, 0x07, 0x08, 0x1B, 0x7F, 0x80, 0x9F, 0xFFFE, 0xFFFF };
	for (char32_t c : controls) {
		String text = "a: 1\nb: x";
		text += c;
		text += "y\n";
		Ref<YAMLParseResult> r = YAML::parse_detailed(text);
		CHECK_FALSE_MESSAGE(r->is_ok(), vformat("U+%04X was accepted", (int)c));
		CHECK(r->get_error_line() == 2);
		CHECK(r->get_error_column() == 5);
		CHECK(r->get_error_message().contains("control character"));
	}

	// Allowed: tab, CR LF, NEL, non-ASCII text, emoji, and escapes in double quotes.
	Dictionary d = YAML::parse(String::utf8("a:\tx\r\nb: \"\\x07\\x01\\x9F\"\nc: na\u00efve \U0001F600\n"));
	CHECK(String(d["a"]) == "x");
	CHECK(String(d["b"]).length() == 3);
	CHECK(String(d["b"])[0] == 7);

	// stringify escapes them, so the output is valid YAML that reads back the same.
	Dictionary values;
	String raw = "bell";
	raw += char32_t(0x07);
	raw += char32_t(0x85);
	raw += char32_t(0x9F);
	raw += char32_t(0xFFFE);
	raw += "\nline";
	values["s"] = raw;
	String text = YAML::stringify(values);
	for (int i = 0; i < text.length(); i++) {
		const char32_t c = text[i];
		CHECK_MESSAGE((c == '\n' || c == '\t' || (c >= 0x20 && c != 0x7F && !(c >= 0x80 && c <= 0x9F) && c != 0xFFFE)), "stringify wrote a raw control character");
	}
	CHECK(YAML::parse(text) == Variant(values));
}

TEST_CASE("[YAML] !Res only loads project resources") {
	Dictionary profile = yaml_test_game_profile();
	const char *bad[] = { "/etc/passwd", "user://save.tres", "C:/Windows/win.ini", "res://../outside.tres", "file:///etc/passwd" };
	for (const char *path : bad) {
		Ref<YAMLParseResult> r = YAML::parse_detailed(vformat("icon: !Res \"%s\"\n", path), profile);
		CHECK_FALSE_MESSAGE(r->is_ok(), path);
		CHECK(r->get_error_line() == 1);
		CHECK(r->get_error_column() == 7);
		CHECK(r->get_error_message().contains("can only load project resources"));
	}
	// A res:// path is allowed (here it doesn't exist, so loading fails with its own message).
	Ref<YAMLParseResult> missing = YAML::parse_detailed("icon: !Res \"res://does_not_exist.png\"\n", profile);
	CHECK_FALSE(missing->is_ok());
	CHECK(missing->get_error_message().contains("could not load"));
}

TEST_CASE("[YAML] Alias bombs and deep nesting are rejected") {
	String bomb = "a: &a [\"lol\",\"lol\",\"lol\",\"lol\",\"lol\",\"lol\",\"lol\",\"lol\",\"lol\"]\n";
	const char *names = "abcdefghi";
	for (int i = 1; i < 9; i++) {
		String prev = String::chr(names[i - 1]);
		String cur = String::chr(names[i]);
		bomb += vformat("%s: &%s [*%s,*%s,*%s,*%s,*%s,*%s,*%s,*%s,*%s]\n", cur, cur, prev, prev, prev, prev, prev, prev, prev, prev, prev);
	}
	Ref<YAMLParseResult> r = YAML::parse_detailed(bomb);
	CHECK_FALSE(r->is_ok());
	CHECK(r->get_error_message().contains("max_alias_expansion"));

	String deep = String("[").repeat(5000) + String("]").repeat(5000);
	r = YAML::parse_detailed(deep);
	CHECK_FALSE(r->is_ok());
	CHECK(r->get_error_message().contains("max_depth"));

	Ref<YAMLParseResult> self_ref = YAML::parse_detailed("a: &x [*x]\n");
	CHECK_FALSE(self_ref->is_ok());
}

TEST_CASE("[YAML] Schemas, tags and options") {
	Dictionary failsafe;
	failsafe["schema"] = "failsafe";
	Dictionary d = YAML::parse("a: 1\nb: true\nc: ~\n", failsafe);
	CHECK(d["a"].get_type() == Variant::STRING);
	CHECK(d["b"] == Variant("true"));

	Dictionary json;
	json["schema"] = "json";
	// The JSON schema only allows null, booleans and numbers unquoted (keys too).
	d = YAML::parse("\"a\": 1\n\"b\": 2.5\n\"c\": null\n\"d\": \"x\"\n", json);
	CHECK(d["a"].get_type() == Variant::INT);
	CHECK(d["b"].get_type() == Variant::FLOAT);
	CHECK(YAML::parse_detailed("a: hello\n", json)->is_ok() == false);

	d = YAML::parse("a: yes\nb: off\nc: 2026-12-19\nd: 0x10\ne: 1_000\n");
	CHECK(d["a"] == Variant("yes"));
	CHECK(d["b"] == Variant("off"));
	CHECK(d["c"] == Variant("2026-12-19"));
	CHECK(int(d["d"]) == 16);
	CHECK(d["e"] == Variant("1_000"));

	CHECK_FALSE(YAML::parse_detailed("a: 99999999999999999999\n")->is_ok());

	d = YAML::parse("1: one\n2: two\n");
	CHECK(d.has(1));
	CHECK(d[1] == Variant("one"));

	d = YAML::parse("pos: !Vector2 [17, 8]\ntile: !Vector2i [15, 2]\narea: !Rect2 [0, 0, 32, 32]\ntint: !Color \"#e8643c\"\ntint2: !Color [1.0, 0.4, 0.2]\npath: !NodePath \"UI/Panel\"\nname: !StringName rival\nv3: !Vector3 [1, 2, 3]\n", yaml_test_game_profile());
	CHECK(d["pos"] == Variant(Vector2(17, 8)));
	CHECK(d["tile"] == Variant(Vector2i(15, 2)));
	CHECK(d["area"] == Variant(Rect2(0, 0, 32, 32)));
	CHECK(d["tint"] == Variant(Color::html("#e8643c")));
	CHECK(d["tint2"] == Variant(Color(1.0, 0.4, 0.2)));
	CHECK(d["path"].get_type() == Variant::NODE_PATH);
	CHECK(d["name"].get_type() == Variant::STRING_NAME);
	CHECK(d["v3"] == Variant(Vector3(1, 2, 3)));

	// Without godot_tags (the default) they are unknown tags, ignored by default.
	d = YAML::parse("pos: !Vector2 [1, 2]\n");
	CHECK(d["pos"].get_type() == Variant::ARRAY);
	Dictionary wrap;
	wrap["unknown_tags"] = "wrap";
	d = YAML::parse("pos: !Vector2 [1, 2]\n", wrap);
	CHECK(d["pos"].get_type() == Variant::DICTIONARY);
	CHECK(Dictionary(d["pos"])["__tag"] == Variant("!Vector2"));

	Dictionary unknown_error;
	unknown_error["unknown_tags"] = "error";
	CHECK_FALSE(YAML::parse_detailed("a: !thing 1\n", unknown_error)->is_ok());
	Dictionary unknown_ignore;
	unknown_ignore["unknown_tags"] = "ignore";
	d = YAML::parse("a: !thing [1, 2]\n", unknown_ignore);
	CHECK(d["a"].get_type() == Variant::ARRAY);

	// Merge keys only with merge_keys: merged keys first (earlier map wins), then own keys.
	const String merge_text = "base: &b {x: 1, y: 2}\nc: &c {z: 3, x: 9}\nm:\n  own: 0\n  <<: [*b, *c]\n  y: 5\n";
	d = YAML::parse(merge_text, yaml_test_game_profile());
	Dictionary m = d["m"];
	CHECK(Variant(m.keys()) == Variant(Array{ String("x"), String("y"), String("z"), String("own") }));
	CHECK(int(m["x"]) == 1);
	CHECK(int(m["y"]) == 5);
	CHECK(int(m["z"]) == 3);
	d = YAML::parse(merge_text);
	m = d["m"];
	CHECK(m.has("<<"));
	CHECK_FALSE(m.has("x"));

	// !!set is a mapping of keys to null; !!omap and !!pairs are lists of one-entry mappings.
	d = YAML::parse("s: !!set {a, b}\no: !!omap [{x: 1}, {y: 2}]\np: !!pairs [{a: 1}, {a: 2}]\n");
	CHECK(d["s"].get_type() == Variant::DICTIONARY);
	CHECK(Dictionary(d["s"]).has("b"));
	CHECK(Array(d["o"]).size() == 2);
	CHECK(Array(d["p"]).size() == 2);

	d = YAML::parse("s: \"\\u00e9\\U0001F600\\x41\\ttab\"\n");
	CHECK(d["s"] == Variant(String::utf8("é😀A\ttab")));
}

TEST_CASE("[YAML] Stringify round trip") {
	for (const String &file : DirAccess::get_files_at(yaml_test_data_path("expected"))) {
		Variant value = yaml_test_expected(file.get_basename());
		String text = YAML::stringify(value);
		REQUIRE_MESSAGE(!text.is_empty(), "stringify failed for ", file);
		Variant back = YAML::parse(text);
		const String diff = yaml_test_diff(back, value, file);
		CHECK_MESSAGE(diff.is_empty(), diff, "\n", text);
	}

	Dictionary godot;
	godot["pos"] = Vector2(17.5, 8);
	godot["tile"] = Vector2i(15, 2);
	godot["area"] = Rect2(0, 0, 32, 32);
	godot["tint"] = Color(1.0, 0.4, 0.2, 1.0);
	godot["path"] = NodePath("UI/Panel");
	godot["name"] = StringName("rival");
	godot["v3"] = Vector3(1, 2, 3);
	godot["bytes"] = String("hello").to_utf8_buffer();
	godot["tricky"] = String("key: value # not a comment");
	godot["multi"] = String("line one\n  indented\nline three\n");
	godot["leading"] = String("  leading spaces\nsecond\n");
	godot["number_text"] = String("42");
	godot["empty"] = String();
	godot["nested"] = Array();
	Dictionary inner;
	inner["list"] = Array{ 1, 2.5, String("three"), Variant() };
	godot["inner"] = inner;
	String text = YAML::stringify(godot);
	Variant back = YAML::parse(text, yaml_test_game_profile());
	CHECK_MESSAGE(back == Variant(godot), text);
	CHECK_MESSAGE(yaml_test_diff(back, godot, "godot").is_empty(), text);

	Dictionary flow;
	flow["flow_level"] = 1;
	text = YAML::stringify(godot, flow);
	CHECK(YAML::parse(text, yaml_test_game_profile()) == Variant(godot));

	Array docs = Array{ 1, String("two") };
	CHECK(YAML::parse_all(YAML::stringify_all(docs)) == docs);
}

TEST_CASE("[YAML] YAMLResource text and binary storage load the same data") {
	const String text = FileAccess::get_file_as_string(yaml_test_data_path("examples/arcade_monsters/04_mordant.yaml"));
	Variant want = YAML::parse(text);

	Dictionary options;
	options["source_path"] = "04_mordant.yaml";

	Ref<YAMLResource> text_res;
	text_res.instantiate();
	text_res->set_imported(want, Array(), text, options);
	Ref<YAMLResource> baked_res;
	baked_res.instantiate();
	baked_res->set_imported(want, Array(), String(), Dictionary());

	const String text_path = TestUtils::get_temp_path("yaml_text_storage.res");
	const String baked_path = TestUtils::get_temp_path("yaml_binary_storage.res");
	REQUIRE(ResourceSaver::save(text_res, text_path) == OK);
	REQUIRE(ResourceSaver::save(baked_res, baked_path) == OK);

	Ref<YAMLResource> loaded_text = ResourceLoader::load(text_path, "", ResourceFormatLoader::CACHE_MODE_IGNORE);
	Ref<YAMLResource> loaded_baked = ResourceLoader::load(baked_path, "", ResourceFormatLoader::CACHE_MODE_IGNORE);
	REQUIRE(loaded_text.is_valid());
	REQUIRE(loaded_baked.is_valid());
	CHECK(loaded_text->is_text_storage());
	CHECK_FALSE(loaded_baked->is_text_storage());
	CHECK(yaml_test_diff(loaded_text->get_data(), want, "text").is_empty());
	CHECK(yaml_test_diff(loaded_baked->get_data(), want, "baked").is_empty());

	// The comment ships only in text storage.
	const String comment = "# Story scene: the Gloom Gang boss";
	const PackedByteArray text_bytes = FileAccess::get_file_as_bytes(text_path);
	const PackedByteArray baked_bytes = FileAccess::get_file_as_bytes(baked_path);
	CHECK(yaml_test_bytes_contain(text_bytes, comment));
	CHECK_FALSE(yaml_test_bytes_contain(baked_bytes, comment));
	CHECK(yaml_test_bytes_contain(baked_bytes, "Every legend in this region will answer to me."));

	DirAccess::remove_absolute(text_path);
	DirAccess::remove_absolute(baked_path);
}

TEST_CASE("[YAML] Loader and saver for non-imported files") {
	const String path = TestUtils::get_temp_path("yaml_saver_test.yaml");
	Ref<YAMLResource> res;
	res.instantiate();
	Dictionary d;
	d["scene"] = "test";
	d["lines"] = Array{ String("a"), String("b") };
	res->set_data(d);
	REQUIRE(ResourceSaver::save(res, path) == OK);
	CHECK(YAML::load_file(path) == Variant(d));
	Ref<YAMLResource> loaded = ResourceLoader::load(path, "", ResourceFormatLoader::CACHE_MODE_IGNORE);
	REQUIRE(loaded.is_valid());
	CHECK(loaded->get_data() == Variant(d));
	DirAccess::remove_absolute(path);
}

} // namespace TestYAML
