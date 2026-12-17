/**************************************************************************/
/*  autowork_stubber.cpp                                                  */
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

#include "autowork_stubber.h"

#include "core/object/class_db.h"
#include "core/string/string_name.h"

void AutoworkStubber::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_return", "object", "method_name", "return_value", "args"), &AutoworkStubber::set_return, DEFVAL(Variant()));
	ClassDB::bind_method(D_METHOD("get_return", "object", "method_name", "args"), &AutoworkStubber::get_return, DEFVAL(Array()));
	ClassDB::bind_method(D_METHOD("has_return", "object", "method_name", "args"), &AutoworkStubber::has_return, DEFVAL(Array()));
	ClassDB::bind_method(D_METHOD("should_call_super", "object", "method_name", "args"), &AutoworkStubber::should_call_super, DEFVAL(Array()));
	ClassDB::bind_method(D_METHOD("clear"), &AutoworkStubber::clear);
}

AutoworkStubber::AutoworkStubber() {
}

AutoworkStubber::~AutoworkStubber() {
}

void AutoworkStubber::set_return(const Variant &p_object, const StringName &p_method_name, const Variant &p_return_value, const Variant &p_args) {
	if (!returns.has(p_object)) {
		returns[p_object] = Dictionary();
	}
	Dictionary obj_returns = returns[p_object];
	if (!obj_returns.has(p_method_name)) {
		obj_returns[p_method_name] = Dictionary();
	}
	Dictionary method_returns = obj_returns[p_method_name];
	method_returns[p_args] = p_return_value;
}

Variant AutoworkStubber::get_return(const Variant &p_object, const StringName &p_method_name, const Array &p_args) {
	if (!returns.has(p_object)) {
		return Variant();
	}
	Dictionary obj_returns = returns[p_object];
	if (!obj_returns.has(p_method_name)) {
		return Variant();
	}
	Dictionary method_returns = obj_returns[p_method_name];

	// Exact match first
	if (method_returns.has(p_args)) {
		return method_returns[p_args];
	}
	// Any-args match fallback
	if (method_returns.has(Variant())) {
		return method_returns[Variant()];
	}
	return Variant();
}

static Dictionary _method_table(Dictionary &p_root, const Variant &p_object, const StringName &p_method_name) {
	if (!p_root.has(p_object)) {
		p_root[p_object] = Dictionary();
	}
	Dictionary obj_table = p_root[p_object];
	if (!obj_table.has(p_method_name)) {
		obj_table[p_method_name] = Dictionary();
	}
	return obj_table[p_method_name];
}

static bool _table_has(const Dictionary &p_root, const Variant &p_object, const StringName &p_method_name, const Variant &p_args) {
	if (!p_root.has(p_object)) {
		return false;
	}
	Dictionary obj_table = p_root[p_object];
	if (!obj_table.has(p_method_name)) {
		return false;
	}
	Dictionary method_table = obj_table[p_method_name];
	return method_table.has(p_args) || method_table.has(Variant());
}

void AutoworkStubber::mark_call_super(const Variant &p_object, const StringName &p_method_name, const Variant &p_args) {
	Dictionary method_table = _method_table(call_supers, p_object, p_method_name);
	method_table[p_args] = true;
	if (returns.has(p_object)) {
		Dictionary obj_returns = returns[p_object];
		if (obj_returns.has(p_method_name)) {
			Dictionary method_returns = obj_returns[p_method_name];
			method_returns.erase(p_args);
		}
	}
}

void AutoworkStubber::move_stub(const Variant &p_object, const StringName &p_method_name, const Variant &p_from_args, const Variant &p_to_args) {
	if (p_from_args == p_to_args) {
		return;
	}
	if (returns.has(p_object)) {
		Dictionary obj_returns = returns[p_object];
		if (obj_returns.has(p_method_name)) {
			Dictionary method_returns = obj_returns[p_method_name];
			if (method_returns.has(p_from_args)) {
				method_returns[p_to_args] = method_returns[p_from_args];
				method_returns.erase(p_from_args);
			}
		}
	}
	if (call_supers.has(p_object)) {
		Dictionary obj_supers = call_supers[p_object];
		if (obj_supers.has(p_method_name)) {
			Dictionary method_supers = obj_supers[p_method_name];
			if (method_supers.has(p_from_args)) {
				method_supers[p_to_args] = true;
				method_supers.erase(p_from_args);
			}
		}
	}
}

bool AutoworkStubber::has_return(const Variant &p_object, const StringName &p_method_name, const Array &p_args) {
	return _table_has(returns, p_object, p_method_name, p_args);
}

bool AutoworkStubber::should_call_super(const Variant &p_object, const StringName &p_method_name, const Array &p_args) {
	return _table_has(call_supers, p_object, p_method_name, p_args);
}

void AutoworkStubber::clear() {
	returns.clear();
	call_supers.clear();
}
