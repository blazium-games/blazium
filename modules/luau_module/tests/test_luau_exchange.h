/**************************************************************************/
/*  test_luau_exchange.h                                                  */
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

#include "../bindings/callable.h"
#include "../bindings/variant.h"
#include "../lua_state.h"
#include "../luau.h"
#include "../luau_compile_result.h"
#include "../luau_script.h"
#include "../luau_script_language.h"

#include "core/error/error_macros.h"
#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "core/os/os.h"
#include "scene/main/node.h"
#include "tests/test_macros.h"
#include "tests/test_utils.h"

#include "modules/modules_enabled.gen.h"

#ifdef MODULE_GDSCRIPT_ENABLED
#include "modules/gdscript/gdscript.h"
#endif

// Values, errors and functions on their way between Luau and the engine.
namespace TestLuauExchange {

inline Ref<LuauScript> make_script(const String &p_source, const String &p_path = String()) {
	LuauScriptLanguage::get_singleton()->init();
	Ref<LuauScript> script;
	script.instantiate();
	if (!p_path.is_empty()) {
		script->set_path(p_path, true);
	}
	script->set_source_code(p_source);
	return script;
}

struct LastError {
	int count = 0;
	String text;
	String file;
	int line = 0;
	ErrorHandlerType type = ERR_HANDLER_ERROR;
	ErrorHandlerList handler;

	static void on_error(void *p_self, const char *p_function, const char *p_file, int p_line, const char *p_error, const char *p_message, bool p_editor_notify, ErrorHandlerType p_type) {
		LastError *self = static_cast<LastError *>(p_self);
		self->count++;
		self->text = String::utf8(p_message && p_message[0] ? p_message : p_error);
		self->file = String::utf8(p_file);
		self->line = p_line;
		self->type = p_type;
	}

	LastError() {
		handler.errfunc = on_error;
		handler.userdata = this;
		add_error_handler(&handler);
		ERR_PRINT_OFF;
	}
	~LastError() {
		ERR_PRINT_ON;
		remove_error_handler(&handler);
	}
};

TEST_CASE("[Modules][LuauModule] a syntax error is reported with its line") {
	const luau_module::LuauCompileResult result = luau_module::Luau::compile_with_diagnostics("local a = 1\nlocal b = 2\nlocal c = = 3\n");
	CHECK(result.is_error());
	CHECK(result.error_line == 3);
	CHECK(result.error_message.begins_with("Expected identifier"));

	const Ref<LuauScript> script = make_script("local S = { extends = \"Node\" }\nprint({ 1, 2 }[1])\nreturn S\n", "res://luau_syntax_error_test.luau");
	LastError error;
	CHECK(script->reload() != OK);
	CHECK(error.count == 1);
	CHECK(error.text.begins_with("Parse Error: Expected ')'"));
	CHECK(error.file == "res://luau_syntax_error_test.luau");
	CHECK(error.line == 2);
	CHECK(error.type == ERR_HANDLER_SCRIPT);
	CHECK(script->reload() != OK);
	CHECK(error.count == 2); // Again, as it was asked for.

	Ref<luau_module::LuaState> state;
	state.instantiate();
	CHECK_FALSE(state->load_string("local a = 1\nlocal b = = 2", "chunk"));
	CHECK(state->to_string_inplace(-1).begins_with("chunk:2: Expected identifier"));
}

TEST_CASE("[Modules][LuauModule] a broken parent class is reported once") {
	const String parent_path = TestUtils::get_temp_path("luau_broken_parent.luau");
	DirAccess::make_dir_recursive_absolute(parent_path.get_base_dir());
	Ref<FileAccess> file = FileAccess::open(parent_path, FileAccess::WRITE);
	REQUIRE(file.is_valid());
	file->store_string("local S = { extends = \"Node\", class_name = \"LuauBrokenParent\" }\nlocal b = = 2\nreturn S\n");
	file.unref();
	LuauScriptLanguage::get_singleton()->init();
	ScriptServer::add_global_class("LuauBrokenParent", "Node", LuauScriptLanguage::get_singleton()->get_name(), parent_path, false, false);
	{
		LastError error;
		const Ref<LuauScript> child = make_script("return { extends = \"LuauBrokenParent\" }\n");
		child->reload();
		for (int i = 0; i < 5; i++) {
			child->get_base_script();
		}
		CHECK(error.count == 1);
		CHECK(error.line == 2);

		file = FileAccess::open(parent_path, FileAccess::WRITE);
		REQUIRE(file.is_valid());
		file->store_string("return { extends = \"Node\", class_name = \"LuauBrokenParent\" }\n");
		file.unref();
		CHECK(child->get_base_script()->is_script_valid()); // It isn't remembered as broken.
		CHECK(error.count == 1);
	}
	ScriptServer::remove_global_class("LuauBrokenParent");
	DirAccess::remove_absolute(parent_path);
}

TEST_CASE("[Modules][LuauModule] values keep their kind") {
	const Ref<LuauScript> script = make_script(R"(local S = { extends = "Node", stats = { type = 27 } }
S.give = function(self, what)
	if what == "infinity" then return math.huge end
	if what == "negative" then return -math.huge end
	if what == "nan" then return 0 / 0 end
	if what == "large" then return 1e300 end
	if what == "whole" then return 3 end
	if what == "list" then return { 1, 2 } end
	if what == "marked" then return setmetatable({}, { __dictionary = true }) end
	return coroutine.wrap(function() return "coroutine" end)()
end
S.same = function(self, value) return value end
S.assign = function(self) self.self.stats = { [1] = "a" } end
S.named = function(self)
	local function helper() end
	return helper
end
S.unnamed = function(self) return function() end end
return S
)");
	REQUIRE(script->reload() == OK);
	Node *node = memnew(Node);
	node->set_script(script);

	CHECK(Math::is_inf(double(node->call("give", "infinity"))));
	CHECK(double(node->call("give", "negative")) == -Math::INF);
	CHECK(Math::is_nan(double(node->call("give", "nan"))));
	CHECK(node->call("give", "large") == Variant(1e300));
	CHECK(node->call("give", "whole").get_type() == Variant::INT);
	CHECK(node->call("same", INT64_MIN) == Variant(INT64_MIN));
	CHECK(node->call("same", INT64_MIN).get_type() == Variant::INT);
	CHECK(node->call("same", Dictionary{ { "1", "a" } }).get_type() == Variant::DICTIONARY);
	CHECK(node->call("give", "coroutine") == Variant("coroutine"));

	CHECK(node->call("give", "list").get_type() == Variant::ARRAY);
	CHECK(node->call("give", "marked").get_type() == Variant::DICTIONARY);
	CHECK(node->call("same", Dictionary()).get_type() == Variant::DICTIONARY);
	CHECK(node->call("same", Dictionary{ { 1, "a" } }) == Variant(Dictionary{ { 1, "a" } }));
	CHECK(node->call("same", Array()).get_type() == Variant::ARRAY);
	node->call("assign");
	CHECK(node->get("stats") == Variant(Dictionary{ { 1, "a" } }));

	{
		LastError error;
		CHECK(Callable(node->call("named")).get_method() == StringName("helper"));
		CHECK(Callable(node->call("unnamed")).get_method() == StringName("<anonymous lambda>"));
		CHECK(node->call("same", Dictionary{ { StringName(), StringName() } }).get_type() == Variant::DICTIONARY);
		CHECK(error.count == 0);
	}
	memdelete(node);
}

#ifdef MODULE_GDSCRIPT_ENABLED
TEST_CASE("[Modules][LuauModule] what belongs to a GDScript file can be used") {
	GDScriptLanguage::get_singleton()->init();
	Ref<GDScript> helper;
	helper.instantiate();
	helper->set_source_code("const LIMIT = 7\nenum Kind { A, B = 5 }\nstatic var count := 1\nstatic func twice(x):\n\treturn x * 2\n");
	REQUIRE(helper->reload() == OK);
	const Ref<LuauScript> script = make_script(R"(local S = { extends = "Node" }
S.run = function(self, helper)
	helper.count = 3
	return { helper.twice(4), helper.LIMIT, helper.Kind.B, helper.count, helper.missing == nil }
end
return S
)");
	REQUIRE(script->reload() == OK);
	Node *node = memnew(Node);
	node->set_script(script);
	CHECK(node->call("run", helper) == Variant(Array{ 8, 7, 5, 3, true }));
	memdelete(node);
}

TEST_CASE("[Modules][LuauModule] a table becomes what a property holds") {
	GDScriptLanguage::get_singleton()->init();
	Ref<GDScript> holder;
	holder.instantiate();
	holder->set_source_code("extends RefCounted\nvar list: Array\nvar packed: PackedInt32Array\nvar map: Dictionary\nvar numbers: Array[int]\nvar scores: Dictionary[String, int]\nvar maps: Array[Dictionary]\nstatic var shared: Dictionary\nfunc empty() -> Dictionary:\n\treturn {}\n");
	REQUIRE(holder->reload() == OK);
	Ref<RefCounted> object;
	object.instantiate();
	object->set_script(holder);
	const Ref<LuauScript> script = make_script(R"(local S = { extends = "Node", own = { type = 27, default = {} } }
S.run = function(self, object, class)
	local filled = object.empty()
	table.insert(filled, 5)
	object.list = filled
	object.packed = filled
	object.map = {}
	object.numbers = { 1, 2 }
	object.scores = { a = 1 }
	object.maps = { {}, { a = 1 } }
	class.shared = { "x" }
	return pcall(function() object.numbers = { "no number" } end)
end
S.empty_own = function(self) self.own = {} end
S.change = function(self, object) getmetatable(object.empty()).__index = function() return "changed" end end
return S
)");
	REQUIRE(script->reload() == OK);
	Node *node = memnew(Node);
	node->set_script(script);
	CHECK(node->get("own").get_type() == Variant::DICTIONARY);
	{
		LastError error; // For the text in the list of numbers.
		CHECK(node->call("run", object, holder) == Variant(false));
	}
	CHECK(object->get("list") == Variant(Array{ 5 }));
	CHECK(object->get("packed") == Variant(PackedInt32Array{ 5 }));
	CHECK(object->get("map").get_type() == Variant::DICTIONARY);
	CHECK(Array(object->get("numbers")) == Array{ 1, 2 });
	CHECK(Dictionary(object->get("scores")) == Dictionary{ { "a", 1 } });
	CHECK(Array(object->get("maps")) == Array{ Dictionary(), Dictionary{ { "a", 1 } } });
	CHECK(holder->get("shared") == Variant(Dictionary{ { 1, "x" } }));
	node->call("empty_own");
	CHECK(node->get("own").get_type() == Variant::DICTIONARY);
	{
		LastError error;
		node->call("change", object);
		CHECK(error.text.contains("readonly"));
	}
	memdelete(node);
}
#endif

TEST_CASE("[Modules][LuauModule] coroutines can go to the engine and wait") {
	const Ref<LuauScript> script = make_script(R"(local S = { extends = "Node" }
local log = {}
S.same = function(self, value) return value end
S.pass = function(self)
	local co = coroutine.create(function() end)
	return self.self.same({ co, co })[2] == co and self.self.same({ a = co }).a == co and self.self.same(co) == co
end
S.stop = function(self)
	local co = coroutine.create(function() wait(0.01) end)
	coroutine.resume(co)
	coroutine.close(co)
	local other = coroutine.create(function() wait(0.01) log[1] = coroutine.yield() end)
	coroutine.resume(other)
	coroutine.resume(other)
end
S.stopped = function(self) return log[1] == nil end
S.wait_again = function(self)
	local co = coroutine.create(function() wait(0.01) wait(1000) log[2] = "too early" end)
	coroutine.resume(co)
	coroutine.resume(co)
end
S.keep = function(self) log.kept = coroutine.running() end
S.wait_long = function(self) wait(1000) log[2] = "woken by another" end
S.wake_kept = function(self) return coroutine.resume(log.kept) end
S.woken = function(self) return log[2] end
S.start = function(self)
	log.done = coroutine.create(function() wait(0.01) return "result" end)
	coroutine.resume(log.done)
	return coroutine.create(function() return "still here" end)
end
S.status = function(self) return coroutine.status(log.done) end
S.finish = function(self, co) return select(2, coroutine.resume(co)) end
S.close_signal = function(self)
	local co = coroutine.create(function() wait_signal(self.self, "renamed") end)
	coroutine.resume(co)
	coroutine.close(co)
end
return S
)");
	REQUIRE(script->reload() == OK);
	Node *node = memnew(Node);
	node->set_script(script);
	LastError error;
	CHECK(node->call("pass") == Variant(true));
	Ref<luau_module::LuaState> other_vm;
	other_vm.instantiate();
	for (const Variant &key : Array{ Variant(), Math::NaN, Vector3(Math::NaN, 0, 0), other_vm, Variant((Object *)nullptr) }) {
		error.count = 0;
		CHECK(node->call("same", Dictionary{ { key, 1 }, { "a", 2 } }) == Variant(Dictionary{ { "a", 2 } }));
		CHECK(error.count >= 1); // It says that Lua can't have this key.
	}
	error.count = 0;
	node->call("stop");
	node->call("wait_again");
	node->call("keep");
	node->call("wait_long");
	node->call("close_signal");
	const Variant only_in_engine = node->call("start");
	lua_gc(script->get_class_vm()->get_lua_state(), LUA_GCCOLLECT, 0);
	CHECK(node->call("finish", only_in_engine) == Variant("still here"));
	CHECK(node->call("wake_kept") == Variant(false));
	LuauScriptLanguage::get_singleton()->frame();
	OS::get_singleton()->delay_usec(20000);
	for (int i = 0; i < 3; i++) {
		LuauScriptLanguage::get_singleton()->frame();
	}
	CHECK(node->call("stopped") == Variant(true));
	CHECK(node->call("woken").get_type() == Variant::NIL);
	CHECK(node->call("status") == Variant("dead"));
	CHECK_FALSE(node->has_connections("renamed"));
	CHECK(error.count == 0);
	memdelete(node);
}

} // namespace TestLuauExchange
