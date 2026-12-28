/**************************************************************************/
/*  luau_task_scheduler.h                                                 */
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

#include "core/os/mutex.h"
#include "core/templates/hash_set.h"
#include "core/templates/list.h"

#include "modules/luau_module/lua_state.h"
#include "modules/luau_module/luau_errors.h"

struct lua_State;

namespace luau_module {

class LuauScheduledTask {
	int thread_ref = -1;

protected:
	lua_State *L = nullptr;

public:
	virtual ~LuauScheduledTask();

	explicit LuauScheduledTask(lua_State *p_L);
	int get_thread_ref() const { return thread_ref; }

	virtual bool is_complete() = 0;
	virtual int push_results(lua_State *p_L) = 0;
	virtual void update(double p_delta) = 0;
};

class LuauWaitTask : public LuauScheduledTask {
	uint64_t remaining_usec = 0;
	uint64_t start_time_usec = 0;

public:
	LuauWaitTask(lua_State *p_L, double p_duration_secs);

	bool is_complete() override;
	int push_results(lua_State *p_L) override;
	void update(double p_delta) override;
};

// While a script function runs. Its object can be freed in the meantime.
class LuauOwnerScope {
	friend class LuauTaskScheduler;
	const void *owner = nullptr;
	LuauOwnerScope *outer = nullptr;
	lua_State *thread = nullptr;
	bool gone = false;
	bool exposed = false;

public:
	explicit LuauOwnerScope(const void *p_owner, lua_State *p_thread = nullptr);
	~LuauOwnerScope();
	bool is_owner_gone() const { return gone; }
	bool is_thread_exposed() const { return exposed; }

	// The script holds this coroutine now, so it can't run another function later.
	static void expose_thread(lua_State *p_L);
};

class LuauTaskScheduler {
	struct Entry {
		lua_State *L = nullptr;
		LuauScheduledTask *task = nullptr;
		const void *owner = nullptr;
	};
	List<Entry> tasks;
	List<Entry> ready;
	HashSet<lua_State *> waiting; // Each has one entry.
	Mutex mutex; // Scripts, and with them their VMs, can be loaded and freed on other threads.

	template <typename F>
	void cancel_if(F p_matches);
	void resume(const Entry &p_entry);

public:
	void frame(double p_delta);
	void register_task(lua_State *p_L, LuauScheduledTask *p_task);

	// A waiting function does not go on when its object, its script or its VM is gone.
	static void cancel_owner(const void *p_owner);
	static void cancel_thread(lua_State *p_L);
	static void cancel_vm(lua_State *p_main_L);

	~LuauTaskScheduler();
};

// Calls the function on top of the main thread with its arguments in a coroutine, so that it can wait.
// If it waits, the status is LUA_YIELD, there is no result yet, and the scheduler goes on with it later.
int call_in_coroutine(const Ref<LuaState> &p_state, int p_nargs, const void *p_owner, Variant &r_ret, String &r_error, LuauStack &r_error_stack);

void install_scheduler_libs(lua_State *p_L, LuauTaskScheduler *p_scheduler);

} //namespace luau_module
