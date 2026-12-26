/**************************************************************************/
/*  luau_wait_signal_task.cpp                                             */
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

#include "scheduler/luau_wait_signal_task.h"

#include "bindings/variant.h"

#include "core/object/class_db.h"

#include <lualib.h>

using namespace luau_module;

void LuauSignalWaiter::_bind_methods() {
	ClassDB::bind_vararg_method(METHOD_FLAGS_DEFAULT, "on_signal", &LuauSignalWaiter::on_signal, MethodInfo("on_signal"));
}

void LuauSignalWaiter::setup(LuauWaitSignalTask *p_task, Signal p_signal) {
	task = p_task;
	signal = p_signal;
	callable = Callable(this, "on_signal");
	p_signal.connect(callable);
}

void LuauSignalWaiter::disconnect_signal() {
	task = nullptr;
	if (signal.get_object() && signal.is_connected(callable)) {
		signal.disconnect(callable);
	}
	signal = Signal();
}

Variant LuauSignalWaiter::on_signal(const Variant **p_args, int p_argcount, Callable::CallError &r_error) {
	r_error.error = Callable::CallError::CALL_OK;
	if (task) {
		Array args;
		for (int i = 0; i < p_argcount; i++) {
			args.push_back(*p_args[i]);
		}
		task->mark_signal_received(args);
	}
	return Variant();
}

LuauWaitSignalTask::LuauWaitSignalTask(lua_State *p_L, Signal p_signal, double p_timeout_secs) :
		LuauScheduledTask(p_L) {
	has_timeout = p_timeout_secs >= 0.0;
	until_timeout_usec = has_timeout ? (uint64_t)(MIN(p_timeout_secs, 1e9) * 1e6) : 0;
	waiter.instantiate();
	waiter->setup(this, p_signal);
}

LuauWaitSignalTask::~LuauWaitSignalTask() {
	if (waiter.is_valid()) {
		waiter->disconnect_signal();
	}
}

bool LuauWaitSignalTask::is_complete() {
	return got_signal || timed_out;
}

int LuauWaitSignalTask::push_results(lua_State *p_L) {
	lua_pushboolean(p_L, got_signal);
	if (!lua_checkstack(p_L, signal_args.size() + 2)) {
		return 1;
	}
	for (const Variant &arg : signal_args) {
		push_variant(p_L, arg);
	}
	return 1 + signal_args.size();
}

void LuauWaitSignalTask::update(double p_delta) {
	if (got_signal) {
		return;
	}
	if (waiter->is_source_gone()) {
		timed_out = true;
		return;
	}
	if (!has_timeout) {
		return;
	}
	const uint64_t delta_usec = (uint64_t)(p_delta * 1e6);
	if (delta_usec >= until_timeout_usec) {
		timed_out = true;
		until_timeout_usec = 0;
		if (waiter.is_valid()) {
			waiter->disconnect_signal();
		}
	} else {
		until_timeout_usec -= delta_usec;
	}
}

void LuauWaitSignalTask::mark_signal_received(const Array &p_args) {
	signal_args = p_args;
	got_signal = true;
	if (waiter.is_valid()) {
		waiter->disconnect_signal();
	}
}
