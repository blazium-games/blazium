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

#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "core/io/json.h"
#include "core/io/resource_loader.h"
#include "core/object/script_backtrace.h"
#include "core/string/string_name.h"
#include "core/string/ustring.h"
#include "scene/2d/node_2d.h"
#include "scene/main/scene_tree.h"
#include "scene/main/window.h"
#include "tests/test_macros.h"
#include "tests/test_utils.h"

#include "modules/luau_module/analysis/luau_typecheck.h"
#include "modules/luau_module/lua_state.h"
#include "modules/luau_module/luau.h"
#include "modules/luau_module/luau_bytecode_format.h"
#include "modules/luau_module/luau_class_info.h"
#include "modules/luau_module/luau_codegen.h"
#include "modules/luau_module/luau_compile_result.h"
#include "modules/luau_module/luau_script.h"
#include "modules/luau_module/luau_script_language.h"
#include "modules/luau_module/resource_loader_luau.h"
#include "modules/modules_enabled.gen.h"

#include <lua.h>
#ifdef MODULE_ANALYTICS_ENABLED
#include "modules/analytics/script_errors.h"
#endif
#ifdef MODULE_GDSCRIPT_ENABLED
#include "modules/gdscript/gdscript.h"
#endif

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

TEST_CASE("[Modules][LuauModule] scripts of an exported project load from their compiled file") {
	String source = "--- @class TestExportedLuau\n---   @property speed number default=5 export\nlocal values = {}\n";
	for (int i = 0; i < 300; i++) {
		source += "values[#values + 1] = 1\n";
	}
	source += "return { extends = 'Object', count = function(self) return #values end }\n";
	const PackedByteArray raw = luau_module::Luau::compile(source);
	REQUIRE(raw.size() > 0);

	const String script_path = TestUtils::get_temp_path("exported.luau");
	const String compiled_path = TestUtils::get_temp_path("exported.luauc");
	DirAccess::make_dir_recursive_absolute(compiled_path.get_base_dir());

	for (int i = 0; i < 4; i++) {
		luau_module::LuauBytecodeWriteOptions opts;
		opts.compress = (i & 1) != 0;
		opts.encrypt = (i & 2) != 0;
		CAPTURE(opts.compress);
		CAPTURE(opts.encrypt);
		const Vector<uint8_t> data = luau_module::LuauBytecodeFormat::wrap_for_write(luau_module::LuauBytecodeFormat::add_settings(raw, source), opts);

		Ref<FileAccess> file = FileAccess::open(compiled_path, FileAccess::WRITE);
		REQUIRE(file.is_valid());
		file->store_buffer(data);
		file.unref();

		// ResourceLoader follows the redirect of the export and passes both paths.
		Ref<ResourceFormatLoaderLuau> loader;
		loader.instantiate();
		Error err = FAILED;
		Ref<LuauScript> script = loader->load(compiled_path, script_path, &err);
		CHECK(err == OK);
		REQUIRE(script.is_valid());
		CHECK(script->get_path() == script_path);
		CHECK_FALSE(script->has_source_code());
		CHECK(script->get_global_name() == StringName("TestExportedLuau"));
		Variant speed;
		CHECK(script->get_property_default_value("speed", speed));
		CHECK(int(speed) == 5);
		ScriptServer::remove_global_class("TestExportedLuau");

		Object *object = memnew(Object);
		REQUIRE(script->instance_create(object) != nullptr);
		CHECK(int(object->call("count")) == 300);
		memdelete(object);
	}

	// A damaged file is refused.
	Ref<FileAccess> file = FileAccess::open(compiled_path, FileAccess::WRITE);
	REQUIRE(file.is_valid());
	file->store_buffer(luau_module::LuauBytecodeFormat::wrap_raw({ 255, 1, 2, 3 }));
	file.unref();
	Ref<ResourceFormatLoaderLuau> loader;
	loader.instantiate();
	Error err = OK;
	ERR_PRINT_OFF;
	Ref<LuauScript> script = loader->load(compiled_path, script_path, &err);
	ERR_PRINT_ON;
	CHECK(err != OK);
	script.unref();

	DirAccess::remove_absolute(compiled_path);
}

TEST_CASE("[Modules][LuauModule] super works when nothing else keeps the parent script loaded") {
	const String parent_path = TestUtils::get_temp_path("super_parent.luau");
	const String child_path = TestUtils::get_temp_path("super_child.luau");
	DirAccess::make_dir_recursive_absolute(parent_path.get_base_dir());
	{
		Ref<FileAccess> file = FileAccess::open(parent_path, FileAccess::WRITE);
		REQUIRE(file.is_valid());
		file->store_string("local Parent = { extends = 'Object', class_name = 'TestLuauSuperParent', label = export(''), mark = function(self) self.label = 'parent' end }\nreturn gdclass(Parent)\n");
		file = FileAccess::open(child_path, FileAccess::WRITE);
		REQUIRE(file.is_valid());
		file->store_string("local Child = { extends = 'TestLuauSuperParent', class_name = 'TestLuauSuperChild', mark = function(self) self.super.mark() self.label = self.label .. '_child' end }\nreturn gdclass(Child)\n");
	}

	// Loading the parent registers its class. The script itself is freed again.
	REQUIRE(ResourceLoader::load(parent_path).is_valid());
	REQUIRE(ScriptServer::is_global_class("TestLuauSuperParent"));

	{
		Ref<LuauScript> child = ResourceLoader::load(child_path);
		REQUIRE(child.is_valid());
		Object *object = memnew(Object);
		REQUIRE(child->instance_create(object) != nullptr);
		object->call("mark");
		CHECK(String(object->get("label")) == "parent_child");
		memdelete(object);
	}

	ScriptServer::remove_global_class("TestLuauSuperChild");
	ScriptServer::remove_global_class("TestLuauSuperParent");
	DirAccess::remove_absolute(parent_path);
	DirAccess::remove_absolute(child_path);
}

TEST_CASE("[Modules][LuauModule] damaged settings in front of bytecode are refused") {
	const PackedByteArray raw = luau_module::Luau::compile("return 1");
	const PackedByteArray good = luau_module::LuauBytecodeFormat::add_settings(raw, "--- @tool\nreturn 1");
	PackedByteArray data = good;
	CHECK(luau_module::LuauBytecodeFormat::take_settings(data).contains("@tool"));
	CHECK(data == raw);

	// Cut off, in the length and in the text.
	for (int size : { 4, 7, 8, 12 }) {
		data = good.slice(0, size);
		CHECK(luau_module::LuauBytecodeFormat::take_settings(data).is_empty());
		CHECK(data.is_empty());
	}

	// A length far beyond the file.
	data = good;
	for (int i = 4; i < 8; i++) {
		data.write[i] = 0xff;
	}
	CHECK(luau_module::LuauBytecodeFormat::take_settings(data).is_empty());
	CHECK(data.is_empty());

	// The text is there, but it is longer than allowed.
	data = good;
	data.resize(8 + 1024 * 1024);
	data.write[4] = 0;
	data.write[5] = 0;
	data.write[6] = 0x10;
	data.write[7] = 0;
	CHECK(luau_module::LuauBytecodeFormat::take_settings(data).is_empty());
	CHECK(data.is_empty());

	ERR_PRINT_OFF;
	CHECK(luau_module::LuauBytecodeFormat::add_settings(raw, String("--- @tool\n").repeat(5000)).is_empty());
	ERR_PRINT_ON;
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

TEST_CASE("[SceneTree][Modules][LuauModule] life-cycle methods run once") {
	LuauScriptLanguage *lang = LuauScriptLanguage::get_singleton();
	REQUIRE(lang != nullptr);
	lang->init();

	Ref<LuauScript> script;
	script.instantiate();
	script->set_source_code(R"(
local Probe = {
	extends = "Node2D",

	_enter_tree = function(self)
		self.enter_calls = (self.enter_calls or 0) + 1
	end,

	_ready = function(self)
		self.ready_calls = (self.ready_calls or 0) + 1
	end,

	_process = function(self, _delta)
		self.process_calls = (self.process_calls or 0) + 1
	end,

	_physics_process = function(self, _delta)
		self.physics_calls = (self.physics_calls or 0) + 1
	end,

	_draw = function(self)
		self.draw_calls = (self.draw_calls or 0) + 1
	end,

	_exit_tree = function(self)
		self.exit_calls = (self.exit_calls or 0) + 1
	end,

	calls = function(self, name)
		return self[name .. "_calls"] or 0
	end,
}

return gdclass(Probe)
)");
	REQUIRE(script->reload() == OK);

	Node2D *node = memnew(Node2D);
	node->set_script(script);
	Window *root = SceneTree::get_singleton()->get_root();

	root->add_child(node);
	CHECK(int(node->call("calls", "enter")) == 1);
	CHECK(int(node->call("calls", "ready")) == 1);
	CHECK(node->is_processing());
	CHECK(node->is_physics_processing());

	SceneTree::get_singleton()->process(0.1);
	CHECK(int(node->call("calls", "process")) == 1);
	CHECK(int(node->call("calls", "draw")) == 1);
	SceneTree::get_singleton()->process(0.1);
	CHECK(int(node->call("calls", "process")) == 2);
	SceneTree::get_singleton()->physics_process(0.1);
	CHECK(int(node->call("calls", "physics")) == 1);

	root->remove_child(node);
	CHECK(int(node->call("calls", "exit")) == 1);

	node->request_ready();
	root->add_child(node);
	CHECK(int(node->call("calls", "enter")) == 2);
	CHECK(int(node->call("calls", "ready")) == 2);

	root->remove_child(node);
	memdelete(node);
}

// Collects what a logger gets for each error.
struct ErrorCollector {
	struct Entry {
		String place;
		ErrorHandlerType type = ERR_HANDLER_ERROR;
		PackedStringArray stack;
	};
	Vector<Entry> entries;
#ifdef MODULE_ANALYTICS_ENABLED
	ScriptErrorLog log;
#endif
	ErrorHandlerList handler;

	static void on_error(void *p_self, const char *p_function, const char *p_file, int p_line, const char *p_error, const char *p_message, bool p_editor_notify, ErrorHandlerType p_type) {
		ErrorCollector *self = static_cast<ErrorCollector *>(p_self);
		Entry entry;
		entry.place = vformat("%s:%d %s", String::utf8(p_file), p_line, String::utf8(p_function));
		entry.type = p_type;
		for (const ScriptLanguage::StackInfo &frame : LuauScriptLanguage::get_singleton()->debug_get_current_stack_info()) {
			entry.stack.push_back(vformat("%s:%d %s", frame.file, frame.line, frame.func));
		}
		self->entries.push_back(entry);
#ifdef MODULE_ANALYTICS_ENABLED
		// The tests start no script server, so nothing collects the stacks of all languages.
		Vector<Ref<ScriptBacktrace>> backtraces;
#ifdef MODULE_GDSCRIPT_ENABLED
		backtraces.push_back(Ref<ScriptBacktrace>(memnew(ScriptBacktrace(GDScriptLanguage::get_singleton()))));
#endif
		backtraces.push_back(Ref<ScriptBacktrace>(memnew(ScriptBacktrace(LuauScriptLanguage::get_singleton()))));
		self->log.log_error(p_function, p_file, p_line, p_error, p_message, p_editor_notify, (Logger::ErrorType)p_type, backtraces);
#endif
	}

	ErrorCollector() {
#ifdef MODULE_ANALYTICS_ENABLED
		log.set_enabled(true);
#endif
		handler.errfunc = on_error;
		handler.userdata = this;
		add_error_handler(&handler);
		ERR_PRINT_OFF;
	}
	~ErrorCollector() {
		ERR_PRINT_ON;
		remove_error_handler(&handler);
	}
};

static const char *FAILING_SCRIPT = R"(local Bad = { extends = "Node" }
function Bad:fail()
	local x = nil
	return x.marigold
end
function Bad:outer()
	self:fail()
end
function Bad:get_callback()
	return function()
		error("marigold@example.com")
	end
end
function Bad:engine_error()
	self.self:get_child(99)
end
function Bad:forever()
	return 1 + self:forever()
end
function Bad:fine()
	return 5
end
return gdclass(Bad)
)";

TEST_CASE("[Modules][LuauModule] errors name the place in the script that failed") {
	LuauScriptLanguage *lang = LuauScriptLanguage::get_singleton();
	REQUIRE(lang != nullptr);
	lang->init();

	Ref<LuauScript> script;
	script.instantiate();
	script->set_path("res://luau_errors_test.luau", true);
	script->set_source_code(FAILING_SCRIPT);
	REQUIRE(script->reload() == OK);
	Node *node = memnew(Node);
	node->set_script(script);

	SUBCASE("In a method") {
		ErrorCollector errors;
		Callable::CallError status;
		node->callp("outer", nullptr, 0, status);
		CHECK(status.error == Callable::CallError::CALL_OK);
		REQUIRE(errors.entries.size() == 1);
		CHECK(errors.entries[0].type == ERR_HANDLER_SCRIPT);
		CHECK(errors.entries[0].place == "res://luau_errors_test.luau:4 fail");
		REQUIRE(errors.entries[0].stack.size() == 2);
		CHECK(errors.entries[0].stack[0] == "res://luau_errors_test.luau:4 fail");
		CHECK(errors.entries[0].stack[1] == "res://luau_errors_test.luau:7 outer");
#ifdef MODULE_ANALYTICS_ENABLED
		const Array sent = errors.log.take(10);
		REQUIRE(sent.size() == 1);
		const Dictionary entry = sent[0];
		CHECK(entry["type"] == "SCRIPT_ERROR");
		CHECK(entry["file"] == "res://luau_errors_test.luau");
		CHECK(int(entry["line"]) == 4);
		CHECK(entry["function"] == "fail");
		CHECK(Array(entry["stack"]).size() == 2);
		CHECK(!JSON::stringify(sent).contains("marigold"));
#endif
		// Nothing is left behind for the next error or the next call.
		CHECK(lang->debug_get_current_stack_info().is_empty());
		CHECK(int(node->call("fine")) == 5);
	}

	SUBCASE("In a function that the engine calls") {
		const Callable callback = node->call("get_callback");
		ErrorCollector errors;
		callback.call();
		REQUIRE(errors.entries.size() == 1);
		CHECK(errors.entries[0].type == ERR_HANDLER_SCRIPT);
		CHECK(errors.entries[0].place.begins_with("res://luau_errors_test.luau:11 "));
#ifdef MODULE_ANALYTICS_ENABLED
		const Array sent = errors.log.take(10);
		CHECK(sent.size() == 1);
		CHECK(!JSON::stringify(sent).contains("marigold"));
#endif
	}

	SUBCASE("In an engine function that the script calls") {
		ErrorCollector errors;
		node->call("engine_error");
		REQUIRE(errors.entries.size() >= 1);
		CHECK(errors.entries[0].type == ERR_HANDLER_ERROR);
		REQUIRE(errors.entries[0].stack.size() == 1);
		CHECK(errors.entries[0].stack[0] == "res://luau_errors_test.luau:15 engine_error");
	}

	SUBCASE("After an endless recursion") {
		ErrorCollector errors;
		node->call("forever");
		REQUIRE(errors.entries.size() == 1);
		CHECK(errors.entries[0].place == "res://luau_errors_test.luau:18 forever");
		CHECK(errors.entries[0].stack.size() == 64);
		CHECK(int(node->call("fine")) == 5);
	}

#ifdef MODULE_GDSCRIPT_ENABLED
	SUBCASE("When GDScript calls it") {
		if (!GDScriptLanguage::get_singleton()->get_global_map().has("Node")) {
			GDScriptLanguage::get_singleton()->init(); // No GDScript test ran before.
		}
		Ref<GDScript> caller_script;
		caller_script.instantiate();
		caller_script->set_path("res://luau_errors_caller.gd", true);
		caller_script->set_source_code("extends RefCounted\n\nfunc go(node):\n\tnode.outer()\n\treturn 3\n");
		REQUIRE(caller_script->reload() == OK);
		Ref<RefCounted> caller;
		caller.instantiate();
		caller->set_script(caller_script);
		ErrorCollector errors;
		CHECK(int(caller->call("go", node)) == 3);
		REQUIRE(errors.entries.size() == 1);
		CHECK(errors.entries[0].place == "res://luau_errors_test.luau:4 fail");
#ifdef MODULE_ANALYTICS_ENABLED
		const Array sent = errors.log.take(10);
		REQUIRE(sent.size() == 1);
		const Array stack = Dictionary(sent[0])["stack"];
		REQUIRE(stack.size() == 2);
		CHECK(Dictionary(stack[0])["file"] == "res://luau_errors_test.luau");
#endif
	}
#endif

	memdelete(node);
}

TEST_CASE("[Modules][LuauModule] an error in a coroutine after a wait names its line") {
	LuauScriptLanguage *lang = LuauScriptLanguage::get_singleton();
	REQUIRE(lang != nullptr);
	lang->init();
	Ref<luau_module::LuaState> vm;
	vm.instantiate();
	lua_State *L = vm->get_lua_state();
	luau_module::install_scheduler_libs(L, &lang->get_task_scheduler());
	lua_State *thread = lua_newthread(L);
	REQUIRE(vm->load_string("wait(0.01)\nlocal x = nil\nprint(x.y)\n", "@res://luau_late_test.luau"));
	lua_xmove(L, thread, 1);
	REQUIRE(lua_resume(thread, nullptr, 0) == LUA_YIELD);
	ErrorCollector errors;
	lang->get_task_scheduler().frame(1.0);
	REQUIRE(errors.entries.size() == 1);
	CHECK(errors.entries[0].type == ERR_HANDLER_SCRIPT);
	CHECK(errors.entries[0].place.begins_with("res://luau_late_test.luau:3 "));
}

TEST_CASE("[Modules][LuauModule] an error while a script loads names its line") {
	LuauScriptLanguage *lang = LuauScriptLanguage::get_singleton();
	REQUIRE(lang != nullptr);
	lang->init();
	Ref<LuauScript> script;
	script.instantiate();
	script->set_path("res://luau_load_error_test.luau", true);
	script->set_source_code("local x = nil\nprint(x.y)\nreturn {}\n");
	ErrorCollector errors;
	CHECK(script->reload() != OK);
	REQUIRE(errors.entries.size() >= 1);
	CHECK(errors.entries[0].type == ERR_HANDLER_SCRIPT);
	CHECK(errors.entries[0].place.begins_with("res://luau_load_error_test.luau:2 "));
}

} //namespace TestLuauModule
