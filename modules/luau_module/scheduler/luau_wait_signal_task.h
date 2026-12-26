/**************************************************************************/
/*  luau_wait_signal_task.h                                               */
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

#include "scheduler/luau_task_scheduler.h"

#include "core/object/ref_counted.h"
#include "core/variant/callable.h"

namespace luau_module {

class LuauWaitSignalTask;

class LuauSignalWaiter : public RefCounted {
	GDCLASS(LuauSignalWaiter, RefCounted);

	LuauWaitSignalTask *task = nullptr;
	Signal signal;
	Callable callable;

protected:
	static void _bind_methods();

public:
	void setup(LuauWaitSignalTask *p_task, Signal p_signal);
	void disconnect_signal();
	Variant on_signal(const Variant **p_args, int p_argcount, Callable::CallError &r_error);
	bool is_source_gone() const { return !signal.get_object(); }
};

class LuauWaitSignalTask : public LuauScheduledTask {
	bool has_timeout = false;
	uint64_t until_timeout_usec = 0;
	Array signal_args;
	bool got_signal = false;
	bool timed_out = false;
	Ref<LuauSignalWaiter> waiter;

public:
	LuauWaitSignalTask(lua_State *p_L, Signal p_signal, double p_timeout_secs);
	~LuauWaitSignalTask() override;

	bool is_complete() override;
	int push_results(lua_State *p_L) override;
	void update(double p_delta) override;

	void mark_signal_received(const Array &p_args);
};

} //namespace luau_module
