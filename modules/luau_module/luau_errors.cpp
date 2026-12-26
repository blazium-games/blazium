/**************************************************************************/
/*  luau_errors.cpp                                                         */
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

#include "luau_errors.h"

#include "debugger/luau_script_debugger.h"

#include "core/error/error_macros.h"

#include <lua.h>

#include <cstring>

using namespace luau_module;

namespace {

constexpr int MAX_FRAMES = 64; // An endless recursion has thousands.
constexpr const char *HANDLER_KEY = "blazium_error_handler";

thread_local LuauStack *caught = nullptr;
thread_local const LuauStack *reported = nullptr;

class RunningScope;
thread_local RunningScope *running = nullptr;

class RunningScope {
	LuauStack *outer_caught = caught;

public:
	lua_State *const L;
	RunningScope *const outer = running;

	RunningScope(lua_State *p_L, LuauStack &r_error_stack) :
			L(p_L) {
		running = this;
		caught = &r_error_stack;
	}
	~RunningScope() {
		running = outer;
		caught = outer_caught;
	}
};

void append_thread_frames(lua_State *p_L, LuauStack &r_stack) {
	lua_Debug ar;
	for (int level = 0; r_stack.size() < MAX_FRAMES && lua_getinfo(p_L, level, "sln", &ar); level++) {
		if (!ar.source || (ar.what && strcmp(ar.what, "C") == 0) || strcmp(ar.source, "=super") == 0) {
			continue;
		}
		ScriptLanguage::StackInfo frame;
		frame.file = LuauScriptDebugger::normalize_source_path(String::utf8(ar.source));
		frame.func = ar.name ? String::utf8(ar.name) : String("<anonymous>");
		frame.line = ar.currentline;
		r_stack.push_back(frame);
	}
}

// Each script method runs in its own coroutine, so the callers in the same VM are in other ones.
void append_frames(lua_State *p_L, LuauStack &r_stack) {
	append_thread_frames(p_L, r_stack);
	const lua_State *last = p_L;
	for (const RunningScope *scope = running; scope && lua_mainthread(scope->L) == lua_mainthread(p_L); scope = scope->outer) {
		if (scope->L != last) {
			append_thread_frames(scope->L, r_stack);
			last = scope->L;
		}
	}
}

// Luau calls it before it leaves the function that failed.
int error_handler(lua_State *p_L) {
	if (caught) {
		caught->clear();
		append_frames(p_L, *caught);
	}
	return 1; // The error itself stays the same.
}

} //namespace

int luau_module::call_protected(lua_State *p_L, int p_nargs, int p_nresults, LuauStack &r_error_stack) {
	RunningScope scope(p_L, r_error_stack);
	if (!lua_checkstack(p_L, 2 + MAX(p_nresults, 0))) {
		return lua_pcall(p_L, p_nargs, p_nresults, 0);
	}
	if (lua_rawgetfield(p_L, LUA_REGISTRYINDEX, HANDLER_KEY) != LUA_TFUNCTION) {
		lua_pop(p_L, 1);
		lua_pushcfunction(p_L, error_handler, HANDLER_KEY);
		lua_pushvalue(p_L, -1);
		lua_rawsetfield(p_L, LUA_REGISTRYINDEX, HANDLER_KEY);
	}
	const int handler = lua_gettop(p_L) - 1 - p_nargs;
	lua_insert(p_L, handler);
	const int status = lua_pcall(p_L, p_nargs, p_nresults, handler);
	lua_remove(p_L, handler);
	return status;
}

int luau_module::resume_protected(lua_State *p_L, int p_nargs, LuauStack &r_error_stack) {
	lua_State *from = running ? running->L : nullptr; // Luau counts the nested calls with it.
	RunningScope scope(p_L, r_error_stack);
	const int status = lua_resume(p_L, from, p_nargs);
	if (status != LUA_OK && status != LUA_YIELD && status != LUA_BREAK) {
		append_frames(p_L, r_error_stack); // A failed coroutine keeps its stack.
	}
	return status;
}

void luau_module::report_script_error(const String &p_text, const LuauStack &p_error_stack) {
	if (p_error_stack.is_empty()) {
		ERR_PRINT(p_text);
		return;
	}
	const LuauStack *outer = reported;
	reported = &p_error_stack;
	const ScriptLanguage::StackInfo &place = p_error_stack[0];
	_err_print_error(place.func.utf8().get_data(), place.file.utf8().get_data(), place.line, p_text, false, ERR_HANDLER_SCRIPT);
	reported = outer;
}

LuauStack luau_module::get_current_stack() {
	if (reported) {
		return *reported;
	}
	LuauStack stack;
	if (running) {
		append_frames(running->L, stack);
	}
	return stack;
}
