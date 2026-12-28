/**************************************************************************/
/*  luau_task_scheduler.cpp                                               */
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

#include "scheduler/luau_task_scheduler.h"

#include "bindings/variant.h"
#include "luau_errors.h"
#include "luau_script_language.h"
#include "scheduler/luau_wait_signal_task.h"

#include "core/error/error_macros.h"
#include "core/object/object.h"
#include "core/os/thread.h"
#include "core/os/time.h"

#include <lualib.h>

#include <cstring>

using namespace luau_module;

namespace {

static LuauTaskScheduler *g_scheduler = nullptr;
thread_local LuauOwnerScope *owner_scope = nullptr;

} //namespace

LuauScheduledTask::LuauScheduledTask(lua_State *p_L) :
		L(p_L) {
	lua_pushthread(p_L);
	thread_ref = lua_ref(p_L, -1);
	lua_pop(p_L, 1);
}

LuauScheduledTask::~LuauScheduledTask() {
	if (L && thread_ref != -1) {
		lua_unref(L, thread_ref);
	}
}

LuauWaitTask::LuauWaitTask(lua_State *p_L, double p_duration_secs) :
		LuauScheduledTask(p_L) {
	remaining_usec = p_duration_secs > 0.0 ? (uint64_t)(MIN(p_duration_secs, 1e9) * 1e6) : 0;
	start_time_usec = Time::get_singleton()->get_ticks_usec();
}

bool LuauWaitTask::is_complete() {
	return remaining_usec == 0;
}

int LuauWaitTask::push_results(lua_State *p_L) {
	const double actual = (Time::get_singleton()->get_ticks_usec() - start_time_usec) / 1e6;
	lua_pushnumber(p_L, actual);
	return 1;
}

void LuauWaitTask::update(double p_delta) {
	const uint64_t delta_usec = (uint64_t)(p_delta * 1e6);
	if (delta_usec >= remaining_usec) {
		remaining_usec = 0;
	} else {
		remaining_usec -= delta_usec;
	}
}

LuauOwnerScope::LuauOwnerScope(const void *p_owner, lua_State *p_thread) :
		owner(p_owner), outer(owner_scope), thread(p_thread) {
	owner_scope = this;
}

LuauOwnerScope::~LuauOwnerScope() {
	owner_scope = outer;
}

void LuauOwnerScope::expose_thread(lua_State *p_L) {
	for (LuauOwnerScope *scope = owner_scope; scope; scope = scope->outer) {
		if (scope->thread == p_L) {
			scope->exposed = true;
		}
	}
}

template <typename F>
void LuauTaskScheduler::cancel_if(F p_matches) {
	MutexLock lock(mutex);
	for (List<Entry> *list : { &tasks, &ready }) {
		List<Entry>::Element *elem = list->front();
		while (elem) {
			List<Entry>::Element *next = elem->next();
			if (p_matches(elem->get())) {
				LuauScheduledTask *task = elem->get().task;
				waiting.erase(elem->get().L);
				list->erase(elem);
				memdelete(task);
			}
			elem = next;
		}
	}
}

void LuauTaskScheduler::cancel_owner(const void *p_owner) {
	for (LuauOwnerScope *scope = owner_scope; scope; scope = scope->outer) {
		if (scope->owner == p_owner) {
			scope->gone = true;
		}
	}
	if (g_scheduler && p_owner) {
		g_scheduler->cancel_if([p_owner](const Entry &p_entry) { return p_entry.owner == p_owner; });
	}
}

void LuauTaskScheduler::cancel_thread(lua_State *p_L) {
	if (g_scheduler) {
		g_scheduler->cancel_if([p_L](const Entry &p_entry) { return p_entry.L == p_L; });
	}
}

void LuauTaskScheduler::cancel_vm(lua_State *p_main_L) {
	if (g_scheduler) {
		g_scheduler->cancel_if([p_main_L](const Entry &p_entry) { return lua_mainthread(p_entry.L) == p_main_L; });
	}
}

LuauTaskScheduler::~LuauTaskScheduler() {
	cancel_if([](const Entry &) { return true; });
	if (g_scheduler == this) {
		g_scheduler = nullptr;
	}
}

// The scheduler goes on with everything on the main thread.
static void check_main_thread(lua_State *p_L) {
	if (!Thread::is_main_thread()) {
		luaL_error(p_L, "wait(), await() and wait_signal() can only be used on the main thread.");
	}
}

// A script can also go on with its own coroutines, or close them, while they wait.
static bool is_still_waiting(lua_State *p_L) {
	lua_Debug ar;
	if (lua_status(p_L) != LUA_YIELD || !lua_getinfo(p_L, 0, "sn", &ar) || !ar.name || strcmp(ar.what, "C") != 0) {
		return false;
	}
	return strcmp(ar.name, "wait") == 0 || strcmp(ar.name, "wait_signal") == 0 || strcmp(ar.name, "await") == 0;
}

void LuauTaskScheduler::resume(const Entry &p_entry) {
	if (!is_still_waiting(p_entry.L)) {
		memdelete(p_entry.task);
		return;
	}
	Ref<LuaState> state(LuaState::find_main_lua_state(p_entry.L)); // The function can free the last script that uses this VM.
	if (LuauScriptLanguage *lang = LuauScriptLanguage::get_singleton()) {
		lua_singlestep(p_entry.L, lang->get_debugger().wants_trace());
	}

	LuauOwnerScope scope(p_entry.owner);
	const int results = p_entry.task->push_results(p_entry.L);
	LuauStack error_stack;
	const int status = resume_protected(p_entry.L, results, error_stack);
	if (status == LUA_YIELD) {
		if (scope.is_owner_gone()) {
			cancel_thread(p_entry.L);
		}
	} else if (status == LUA_OK) {
		lua_settop(p_entry.L, 0); // Nobody takes the results. With them, the coroutine would count as suspended.
	} else {
		const char *text = lua_gettop(p_entry.L) > 0 ? lua_tostring(p_entry.L, -1) : nullptr;
		report_script_error(text ? String::utf8(text) : String("The function failed with a value that is not a text."), error_stack);
	}
	memdelete(p_entry.task);
}

void LuauTaskScheduler::frame(double p_delta) {
	{
		MutexLock lock(mutex);
		List<Entry>::Element *elem = tasks.front();
		while (elem) {
			List<Entry>::Element *next = elem->next();
			elem->get().task->update(p_delta);
			if (!is_still_waiting(elem->get().L)) {
				LuauScheduledTask *task = elem->get().task;
				waiting.erase(elem->get().L);
				tasks.erase(elem);
				memdelete(task);
			} else if (elem->get().task->is_complete()) {
				ready.push_back(elem->get());
				tasks.erase(elem);
			}
			elem = next;
		}
	}
	// The functions can start new tasks and cancel others.
	while (true) {
		Entry entry;
		{
			MutexLock lock(mutex);
			if (!ready.front()) {
				break;
			}
			entry = ready.front()->get();
			ready.pop_front();
			waiting.erase(entry.L);
		}
		resume(entry);
	}
}

void LuauTaskScheduler::register_task(lua_State *p_L, LuauScheduledTask *p_task) {
	MutexLock lock(mutex);
	if (waiting.has(p_L)) {
		cancel_thread(p_L); // A wait that the script itself ended.
	}
	waiting.insert(p_L);
	tasks.push_back({ p_L, p_task, owner_scope ? owner_scope->owner : nullptr });
}

int luau_module::call_in_coroutine(const Ref<LuaState> &p_state, int p_nargs, const void *p_owner, Variant &r_ret, String &r_error, LuauStack &r_error_stack) {
	const Ref<LuaState> state = p_state; // The function can free its own object and script.
	lua_State *L = state->get_lua_state();
	int ref = LUA_NOREF;
	lua_State *thread = state->take_coroutine(ref);
	if (!thread || !lua_checkstack(thread, p_nargs + 1)) {
		lua_pop(L, p_nargs + 1);
		if (thread) {
			state->give_back_coroutine(thread, ref);
		}
		r_error = "Stack overflow. Too many arguments.";
		return LUA_ERRMEM;
	}
	lua_xmove(L, thread, p_nargs + 1);
	if (LuauScriptLanguage *lang = LuauScriptLanguage::get_singleton()) {
		lua_singlestep(thread, lang->get_debugger().wants_trace());
	}

	LuauOwnerScope scope(p_owner, thread);
	const int status = resume_protected(thread, p_nargs, r_error_stack);
	if (!state->is_valid()) {
		return status;
	}
	if (status == LUA_YIELD) {
		if (scope.is_owner_gone()) {
			LuauTaskScheduler::cancel_thread(thread);
		}
		lua_unref(L, ref); // The task keeps the coroutine.
		return status;
	}
	if (status == LUA_OK) {
		if (lua_gettop(thread) > 0) {
			r_ret = to_variant(thread, 1);
		}
		lua_settop(thread, 0);
	} else {
		const char *text = lua_gettop(thread) > 0 ? lua_tostring(thread, -1) : nullptr;
		r_error = text ? String::utf8(text) : String("The function failed with a value that is not a text.");
		if (!scope.is_thread_exposed()) {
			lua_resetthread(thread);
		}
	}
	if (scope.is_thread_exposed()) {
		lua_unref(L, ref);
	} else {
		state->give_back_coroutine(thread, ref);
	}
	return status;
}

static void check_can_wait(lua_State *p_L, const char *p_function) {
	if (!g_scheduler || !lua_isyieldable(p_L)) {
		luaL_error(p_L, "%s() cannot be used here. It works in script methods and in functions that a signal calls, but not in property getters and setters, in metamethods, in methods called with self.super, or while a script loads.", p_function);
	}
}

static int luau_wait(lua_State *p_L) {
	const double duration = luaL_checknumber(p_L, 1);
	check_can_wait(p_L, "wait");
	check_main_thread(p_L);
	g_scheduler->register_task(p_L, memnew(LuauWaitTask(p_L, duration)));
	return lua_yield(p_L, 0);
}

static int luau_wait_signal(lua_State *p_L) {
	// Nothing with a destructor is alive when an error leaves this function.
	check_can_wait(p_L, "await");
	check_main_thread(p_L);

	// Either a signal, or an object and the name of its signal, because `button.pressed` is only the name.
	bool by_name = false;
	{
		const Variant source = to_variant(p_L, 1);
		by_name = source.get_type() == Variant::OBJECT && source.get_validated_object();
	}
	const char *name = by_name ? luaL_checkstring(p_L, 2) : nullptr;
	const double timeout = luaL_optnumber(p_L, by_name ? 3 : 2, -1.0);

	bool found = false;
	{
		const Variant source = to_variant(p_L, 1);
		const Signal signal = by_name ? Signal(source.get_validated_object(), StringName(name)) : Signal(source);
		found = signal.get_object() && signal.get_object()->has_signal(signal.get_name());
		if (found) {
			g_scheduler->register_task(p_L, memnew(LuauWaitSignalTask(p_L, signal, timeout)));
		}
	}
	if (!found) {
		luaL_argerror(p_L, 1, "a signal is needed, or an existing object and the name of one of its signals");
	}
	return lua_yield(p_L, 0);
}

static int luau_running(lua_State *p_L) {
	if (lua_pushthread(p_L)) {
		lua_pushnil(p_L); // The main thread, as in the original function.
	} else {
		LuauOwnerScope::expose_thread(p_L);
	}
	return 1;
}

void luau_module::install_scheduler_libs(lua_State *p_L, LuauTaskScheduler *p_scheduler) {
	ERR_FAIL_NULL(p_L);
	g_scheduler = p_scheduler;
	lua_pushcfunction(p_L, luau_wait, "wait");
	lua_setglobal(p_L, "wait");
	lua_pushcfunction(p_L, luau_wait_signal, "wait_signal");
	lua_setglobal(p_L, "wait_signal");
	lua_pushcfunction(p_L, luau_wait_signal, "await");
	lua_setglobal(p_L, "await");
	if (lua_getglobal(p_L, LUA_COLIBNAME) == LUA_TTABLE) {
		lua_pushcfunction(p_L, luau_running, "running");
		lua_setfield(p_L, -2, "running");
	}
	lua_pop(p_L, 1);
}
