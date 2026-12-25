/**************************************************************************/
/*  test_luau_module.h                                                    */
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

#include "tests/test_macros.h"

#include "modules/luau_module/analysis/luau_typecheck.h"
#include "modules/luau_module/lua_state.h"
#include "modules/luau_module/luau.h"
#include "modules/luau_module/luau_bytecode_format.h"
#include "modules/luau_module/luau_class_info.h"
#include "modules/luau_module/luau_codegen.h"
#include "modules/luau_module/luau_compile_result.h"
#include "modules/luau_module/luau_script.h"
#include "modules/luau_module/luau_script_language.h"

namespace TestLuauModule {

TEST_CASE("[Modules][LuauModule] compile simple expression") {
	PackedByteArray bytecode = luau_module::Luau::compile("return 1 + 1");
	CHECK(bytecode.size() > 0);
}

TEST_CASE("[Modules][LuauModule] compile error diagnostics") {
	luau_module::LuauCompileResult result = luau_module::Luau::compile_with_diagnostics("local x =\nreturn 1");
	CHECK(result.is_error());
	CHECK(result.error_line >= 1);
	CHECK(!result.error_message.is_empty());
}

TEST_CASE("[Modules][LuauModule] bytecode format round-trip") {
	PackedByteArray raw = luau_module::Luau::compile("return 1");
	CHECK(raw.size() > 0);
	Vector<uint8_t> wrapped = luau_module::LuauBytecodeFormat::wrap_raw(raw);
	CHECK(wrapped.size() > raw.size());
	PackedByteArray unwrapped = luau_module::LuauBytecodeFormat::unwrap(wrapped);
	CHECK(unwrapped.size() == raw.size());
}

TEST_CASE("[Modules][LuauModule] native directive detection") {
	CHECK(luau_module::LuauCodegen::source_requests_native("--!native\nreturn 1"));
	(void)luau_module::LuauCodegen::is_enabled();
}

TEST_CASE("[Modules][LuauModule] wrap_for_write compressed round-trip") {
	PackedByteArray raw = luau_module::Luau::compile("return 1 + 1");
	CHECK(raw.size() > 0);

	luau_module::LuauBytecodeWriteOptions opts;
	opts.compress = true;
	Vector<uint8_t> wrapped = luau_module::LuauBytecodeFormat::wrap_for_write(raw, opts);
	CHECK(wrapped.size() > 4);

	Vector<uint8_t> decrypted = luau_module::LuauBytecodeFormat::decrypt_export_data(wrapped);
	PackedByteArray unwrapped = luau_module::LuauBytecodeFormat::unwrap(decrypted);
	CHECK(unwrapped.size() == raw.size());
	CHECK(unwrapped == raw);

	PackedByteArray large;
	large.resize(4000);
	for (int i = 0; i < large.size(); i++) {
		large.ptrw()[i] = uint8_t('a' + (i % 26));
	}
	CHECK(large.size() > 1000);
	Vector<uint8_t> packed = luau_module::LuauBytecodeFormat::wrap_compressed(large);
	CHECK(packed.size() > 8);
	CHECK(packed.size() < large.size());
	PackedByteArray restored = luau_module::LuauBytecodeFormat::unwrap(packed);
	CHECK(restored == large);
}

TEST_CASE("[Modules][LuauModule] encrypted bytecode uses a per-build key") {
	PackedByteArray raw = luau_module::Luau::compile("return 1 + 1");
	CHECK(raw.size() > 0);

	luau_module::LuauBytecodeWriteOptions opts;
	opts.encrypt = true;
	Vector<uint8_t> first = luau_module::LuauBytecodeFormat::wrap_for_write(raw, opts);
	Vector<uint8_t> second = luau_module::LuauBytecodeFormat::wrap_for_write(raw, opts);
	REQUIRE(first.size() > 5 + 16);
	REQUIRE(second.size() == first.size());
	CHECK(first != second);

	const int key_len = first[4];
	REQUIRE(key_len >= 8);
	REQUIRE(first.size() >= 5 + key_len);
	bool keys_differ = false;
	for (int i = 0; i < key_len; i++) {
		if (first[5 + i] != second[5 + i]) {
			keys_differ = true;
			break;
		}
	}
	CHECK(keys_differ);

	PackedByteArray round_first = luau_module::LuauBytecodeFormat::unwrap(luau_module::LuauBytecodeFormat::decrypt_export_data(first));
	PackedByteArray round_second = luau_module::LuauBytecodeFormat::unwrap(luau_module::LuauBytecodeFormat::decrypt_export_data(second));
	CHECK(round_first == raw);
	CHECK(round_second == raw);
}

TEST_CASE("[Modules][LuauModule] parse global class metadata from source") {
	const String source = R"(
--- @class LuauFixtureTableDsl
--- @extends Node
local TableDslNode = {
	extends = "Node",
	class_name = "LuauFixtureTableDsl",
	tool = true,
}
return TableDslNode
)";

	LuauClassInfo info;
	LuauClassInfo::parse_global_class_metadata_from_source(source, &info);
	CHECK(info.class_name == StringName("LuauFixtureTableDsl"));
	CHECK(info.extends == "Node");
	CHECK(info.tool);
}

TEST_CASE("[Modules][LuauModule] typecheck recognizes gdclass global") {
	List<ScriptLanguage::ScriptError> errors;
	const bool ok = luau_module::LuauTypecheck::analyze("return gdclass({})", "res://gdclass_fixture.luau", &errors, nullptr);
	for (const ScriptLanguage::ScriptError &err : errors) {
		CHECK(err.message.find("Unknown global 'gdclass'") < 0);
	}
#ifdef LUAU_MODULE_ANALYSIS_ENABLED
	CHECK(ok);
#else
	(void)ok;
#endif
}

TEST_CASE("[Modules][LuauModule] validate function entries include line numbers") {
	LuauScriptLanguage *lang = LuauScriptLanguage::get_singleton();
	REQUIRE(lang != nullptr);

	const String source = R"(
local NodeScript = {
	extends = "Node",
}
function NodeScript:_ready()
end
return NodeScript
)";

	List<String> functions;
	List<ScriptLanguage::ScriptError> errors;
	const bool ok = lang->validate(source, "res://validate_line_fixture.luau", &functions, &errors, nullptr, nullptr);
	CHECK(ok);

	bool found_ready = false;
	for (const String &entry : functions) {
		if (entry.get_slicec(':', 0) == "_ready") {
			found_ready = true;
			CHECK(entry.get_slicec(':', 1).to_int() > 0);
			break;
		}
	}
	CHECK(found_ready);
}

TEST_CASE("[Modules][LuauModule] script run stays in process") {
	Ref<luau_module::LuaState> state;
	state.instantiate();
	state->open_libs(luau_module::LuaState::LIB_ALL);
	const luau_module::LuaState::Status status = state->do_string("return 2 + 2", "@LuauScript");
	CHECK(status == luau_module::LuaState::STATUS_OK);
	CHECK(state->get_top() >= 1);
	state->close();
}

TEST_CASE("[Modules][LuauModule] a method can call other methods through self") {
	LuauScriptLanguage *lang = LuauScriptLanguage::get_singleton();
	REQUIRE(lang != nullptr);
	lang->init();

	Ref<LuauScript> script;
	script.instantiate();
	script->set_source_code(R"(
local Counter = {
	extends = "Object",

	add = function(_self, a, b)
		return a + b
	end,

	add_two = function(self, value)
		return self:add(value, 2)
	end,

	replace_and_add = function(self, value)
		self.add = function(_self, a, b)
			return a * b
		end
		return self:add(value, 2)
	end,

	knows = function(self, key)
		return self[key] ~= nil
	end,
}

return gdclass(Counter)
)");
	REQUIRE(script->reload() == OK);

	Object *first = memnew(Object);
	Object *second = memnew(Object);
	REQUIRE(script->instance_create(first) != nullptr);
	REQUIRE(script->instance_create(second) != nullptr);

	CHECK(int(first->call("add_two", 3)) == 5);
	CHECK(bool(first->call("knows", "add")));
	CHECK_FALSE(bool(first->call("knows", "extends")));
	CHECK_FALSE(bool(first->call("knows", "missing")));

	// A function set on one instance wins there and leaves the others alone.
	CHECK(int(first->call("replace_and_add", 5)) == 10);
	CHECK(int(second->call("add_two", 5)) == 7);

	memdelete(first);
	memdelete(second);
}

} //namespace TestLuauModule
