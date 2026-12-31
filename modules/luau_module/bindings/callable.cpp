/**************************************************************************/
/*  callable.cpp                                                          */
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

#include "bindings/callable.h"

#include "bindings/variant.h"
#include "debugger/luau_script_debugger.h"
#include "helpers.h"
#include "lua_state.h"
#include "luau_errors.h"
#include "luau_script_language.h"
#include "scheduler/luau_task_scheduler.h"

#include "core/error/error_macros.h"
#include "core/object/class_db.h"
#include "core/object/script_instance.h"
#include "core/os/memory.h"
#include "core/os/mutex.h"
#include "core/os/time.h"
#include "core/string/string_name.h"
#include "core/templates/hash_map.h"
#include "core/templates/hash_set.h"
#include "core/templates/hashfuncs.h"
#include "core/templates/local_vector.h"
#include "core/variant/variant.h"

#include <lualib.h>

#include <cstring>

using namespace luau_module;

static const char *const CALLABLE_METATABLE_NAME = "GDCallable";

static void callable_dtor(void *ud) {
	Callable *callable = static_cast<Callable *>(ud);
	callable->~Callable();
}

static int callable_tostring(lua_State *L) {
	Callable *callable = static_cast<Callable *>(lua_touserdata(L, 1));
	String str = Variant(*callable).stringify();
	lua_pop(L, 1);

	CharString utf8 = str.utf8();
	lua_pushlstring(L, utf8.get_data(), utf8.length());
	return 1;
}

static int callable_eq(lua_State *L) {
	Callable a = *static_cast<Callable *>(lua_touserdata(L, 1));
	Callable b = *static_cast<Callable *>(lua_touserdata(L, 2));
	lua_pop(L, 2);

	lua_pushboolean(L, a == b);
	return 1;
}

static bool stop_on_invalid_calls = false;

void luau_module::set_stop_on_invalid_calls(bool p_stop) {
	stop_on_invalid_calls = p_stop;
}

#ifdef DEBUG_ENABLED
// The invalid calls that were already reported, by script file.
static constexpr int MAX_REPORTED_CALLS = 256;
static Mutex reported_calls_mutex;
static HashMap<String, HashSet<String>> reported_calls;
static int reported_calls_count = 0;

// False when this line already gave the warning, or when there are too many to keep.
static bool is_new_invalid_call(const String &p_file, int p_line, const String &p_message) {
	MutexLock lock(reported_calls_mutex);
	const String call = itos(p_line) + ":" + p_message;
	const HashSet<String> *known = reported_calls.getptr(p_file);
	if ((known && known->has(call)) || reported_calls_count >= MAX_REPORTED_CALLS) {
		return false;
	}
	reported_calls[p_file].insert(call);
	reported_calls_count++;
	return true;
}
#endif

void luau_module::forget_invalid_calls(const String &p_path) {
#ifdef DEBUG_ENABLED
	const String file = LuauScriptDebugger::normalize_source_path(p_path);
	MutexLock lock(reported_calls_mutex);
	if (const HashSet<String> *known = reported_calls.getptr(file)) {
		reported_calls_count -= known->size();
		reported_calls.erase(file);
	}
#endif
}

#ifdef DEBUG_ENABLED
// Names the line of the script that made the call.
static void warn_invalid_call(lua_State *L, const String &p_message) {
	String file;
	String function;
	int line = 0;
	lua_Debug ar;
	for (int level = 0; lua_getinfo(L, level, "sln", &ar); level++) {
		if (ar.source && !(ar.what && strcmp(ar.what, "C") == 0)) {
			file = LuauScriptDebugger::normalize_source_path(String::utf8(ar.source));
			function = ar.name ? String::utf8(ar.name) : String("<anonymous>");
			line = ar.currentline;
			break;
		}
	}
	if (!is_new_invalid_call(file, line, p_message)) {
		return;
	}
	const String text = p_message + " The script goes on. It stops here with the project setting \"luau_module/runtime/stop_on_invalid_calls\".";
	_err_print_error(function.utf8().get_data(), file.utf8().get_data(), line, text, false, ERR_HANDLER_WARNING);
}
#endif

// Release templates can omit native argument checks. Validate before dispatch
// so a bad call cannot change the object before Luau reports the error.
static void validate_method_call(const MethodBind &p_method, const Variant **p_args, int p_count, Callable::CallError &r_error, String &r_message) {
	const int maximum = p_method.get_argument_count();
	const int minimum = maximum - p_method.get_default_argument_count();
	if (p_count < minimum) {
		r_error.error = Callable::CallError::CALL_ERROR_TOO_FEW_ARGUMENTS;
		r_error.expected = minimum;
	} else if (p_count > maximum && !p_method.is_vararg()) {
		r_error.error = Callable::CallError::CALL_ERROR_TOO_MANY_ARGUMENTS;
		r_error.expected = maximum;
	} else {
		for (int i = 0; i < MIN(p_count, maximum); i++) {
			const Variant::Type expected = p_method.get_argument_type(i);
			bool valid = Variant::can_convert_strict(p_args[i]->get_type(), expected);
			// Object variants also need a native class check. A failed cast
			// can otherwise reach a setter as null and clear its old value.
			if (expected == Variant::OBJECT && p_args[i]->get_type() == Variant::OBJECT) {
				const Object *object = p_args[i]->get_validated_object();
				const StringName required = p_method.get_argument_info(i).class_name;
				if (object && required != StringName() && !object->is_class(required)) {
					valid = false;
					r_message = vformat("Cannot call %s: argument %d expects %s, got %s.", p_method.get_name(), i + 1, required, object->get_class());
				}
			}
			if (!valid) {
				r_error.error = Callable::CallError::CALL_ERROR_INVALID_ARGUMENT;
				r_error.argument = i;
				r_error.expected = expected;
				return;
			}
		}
	}
}

static int try_callable_call(lua_State *L) {
	Callable callable = *static_cast<Callable *>(lua_touserdata(L, 1));
	if (!callable.is_valid()) {
		lua_pushliteral(L, "Callable is not valid");
		return -1;
	}

	const int arg_count = lua_gettop(L) - 1;
	const bool inject_state = callable.is_custom() && dynamic_cast<LuaStateBoundCallable *>(callable.get_custom());
	const int count = arg_count + int(inject_state);
	LocalVector<Variant> args;
	LocalVector<const Variant *> pointers;
	args.resize(count);
	pointers.resize(count);
	for (int i = 0; i < count; i++) {
		if (inject_state && i == 0) {
			args[i] = LuaState::find_or_create_lua_state(L);
		} else {
			args[i] = to_variant(L, i + 2 - int(inject_state));
		}
		pointers[i] = &args[i];
	}

	const MethodBind *method = nullptr;
	if (!callable.is_custom()) {
		Object *target = callable.get_object();
		if (target && (!target->get_script_instance() || !target->get_script_instance()->has_method(callable.get_method()))) {
			method = ClassDB::get_method(target->get_class_name(), callable.get_method());
		}
	}

	Callable::CallError error;
	String message;
	if (method) {
		validate_method_call(*method, pointers.ptr(), count, error, message);
	} else {
		const int expected = callable.get_argument_count();
		if (count < expected) {
			lua_pushfstring(L, "Too few arguments for Callable (expected at least %d, got %d)", expected - int(inject_state), arg_count);
			return -1;
		}
	}

	lua_pop(L, arg_count + 1);

#ifdef DEBUG_ENABLED
	const uint64_t profile_start = Time::get_singleton()->get_ticks_usec();
#endif

	// Too few arguments for an engine method were an error before the setting existed.
	const bool stop = stop_on_invalid_calls || error.error == Callable::CallError::CALL_ERROR_TOO_FEW_ARGUMENTS;
	Variant result;
	if (error.error == Callable::CallError::CALL_OK) {
		callable.callp(pointers.ptr(), count, result, error);
	} else if (!stop) {
		Callable::CallError ignored;
		callable.callp(pointers.ptr(), count, result, ignored);
	}
#ifdef DEBUG_ENABLED
	const bool tell = error.error != Callable::CallError::CALL_OK;
#else
	const bool tell = stop && error.error != Callable::CallError::CALL_OK;
#endif
	if (tell) {
		if (message.is_empty()) {
			message = Variant::get_callable_error_text(callable, pointers.ptr(), count, error);
		}
		if (method && count > 0 && args[0].get_type() == Variant::OBJECT && args[0].get_validated_object() == callable.get_object() &&
				(error.error == Callable::CallError::CALL_ERROR_TOO_MANY_ARGUMENTS || (error.error == Callable::CallError::CALL_ERROR_INVALID_ARGUMENT && error.argument == 0))) {
			message = message.trim_suffix(".") + ". Use a dot instead of a colon to call an engine method.";
		} else if (!message.ends_with(".")) {
			message += ".";
		}
		if (stop) {
			lua_pushstring(L, message.utf8().get_data());
			return -1;
		}
#ifdef DEBUG_ENABLED
		warn_invalid_call(L, message);
#endif
	}

#ifdef DEBUG_ENABLED
	if (LuauScriptLanguage *lang = LuauScriptLanguage::get_singleton()) {
		if (lang->is_profiling_active() && lang->is_profile_native_calls_enabled()) {
			bool record_native = true;
			if (callable.is_custom()) {
				record_native = dynamic_cast<LuaCallable *>(callable.get_custom()) == nullptr;
			}
			if (record_native) {
				String native_sig = callable.get_method().is_empty() ? Variant(callable).stringify() : String(callable.get_method());
				lang->profile_record_native_call(StringName(native_sig), Time::get_singleton()->get_ticks_usec() - profile_start);
			}
		}
	}
#endif

	int additional_returns = lua_gettop(L);

	push_variant(L, result);
	return 1 + additional_returns;
}

static int callable_call(lua_State *L) {
	// Raise only after the argument and callable destructors have run. Luau
	// errors can skip C++ cleanup in builds compiled without exceptions.
	const int results = try_callable_call(L);
	if (results < 0) {
		luaL_error(L, "%s", lua_tostring(L, -1));
	}
	return results;
}

static void push_callable_metatable(lua_State *L) {
	if (!luaL_newmetatable(L, CALLABLE_METATABLE_NAME)) {
		return;
	}

	lua_pushcfunction(L, callable_tostring, "Callable.__tostring");
	lua_setfield(L, -2, "__tostring");

	lua_pushcfunction(L, generic_lua_concat, "Callable.__concat");
	lua_setfield(L, -2, "__concat");

	lua_pushcfunction(L, callable_eq, "Callable.__eq");
	lua_setfield(L, -2, "__eq");

	lua_pushcfunction(L, callable_call, "Callable.__call");
	lua_setfield(L, -2, "__call");

	lua_setreadonly(L, -1, 1);
}

bool luau_module::is_blazium_callable(lua_State *L, int p_index) {
	ERR_FAIL_COND_V_MSG(!is_valid_index(L, p_index), false, vformat("is_blazium_callable(%d): Invalid stack index. Stack has %d elements.", p_index, lua_gettop(L)));
	ERR_FAIL_COND_V_MSG(!lua_checkstack(L, 2), false, vformat("is_blazium_callable(%d): Stack overflow. Cannot grow stack.", p_index));

	if (!lua_getmetatable(L, p_index)) {
		return false;
	}

	luaL_getmetatable(L, CALLABLE_METATABLE_NAME);
	bool mt_equal = lua_rawequal(L, -1, -2);
	lua_pop(L, 2);

	return mt_equal;
}

Callable luau_module::to_callable(lua_State *L, int p_index) {
	ERR_FAIL_COND_V_MSG(!is_valid_index(L, p_index), Callable(), vformat("to_callable(%d): Invalid stack index. Stack has %d elements.", p_index, lua_gettop(L)));

	int type = lua_type(L, p_index);
	if (type != LUA_TFUNCTION && type != LUA_TUSERDATA && type != LUA_TTABLE) {
		return Callable();
	}

	if (is_blazium_callable(L, p_index)) {
		Callable *callable = static_cast<Callable *>(lua_touserdata(L, p_index));
		return *callable;
	}

	int value_ref = lua_ref(L, p_index);

	LuaState *state = LuaState::find_main_lua_state(L); // A coroutine can end before the Callable is used.
	ERR_FAIL_COND_V_MSG(!state, Callable(), "to_callable(): Could not find existing LuaState for the given lua_State.");

	LuaCallable *lc = memnew(LuaCallable(state, value_ref));
	return Callable(lc);
}

void luau_module::push_callable(lua_State *L, const Callable &p_callable) {
	ERR_FAIL_COND_MSG(!lua_checkstack(L, 2), "push_callable(): Stack overflow. Cannot grow stack.");

	if (p_callable.is_custom()) {
		LuaCallable *lc = dynamic_cast<LuaCallable *>(p_callable.get_custom());
		if (lc) {
			LuaState *callable_state = lc->is_valid() ? lc->get_lua_state() : nullptr;
			if (!callable_state || callable_state->get_main_thread()->get_lua_state() != lua_mainthread(L)) {
				lua_pushnil(L);
				ERR_FAIL_COND_MSG(!callable_state, "push_callable(): LuaCallable is invalid.");
				ERR_FAIL_MSG("push_callable(): Cannot push a Lua value from a different Luau VM.");
			}

			lua_getref(L, lc->get_lua_ref());
			return;
		}
	}

	void *ptr = lua_newuserdatadtor(L, sizeof(Callable), callable_dtor);
	memnew_placement(ptr, Callable(p_callable));

	push_callable_metatable(L);
	lua_setmetatable(L, -2);
}

LuaCallable::LuaCallable(LuaState *p_state, int p_lua_ref) :
		lua_state_id(p_state->get_instance_id()), lua_ref(p_lua_ref) {
}

LuaCallable::~LuaCallable() {
	LuaState *state = get_lua_state();

	if (state && lua_ref != LUA_NOREF && state->is_valid()) {
		state->unref(lua_ref);
	}
}

bool LuaCallable::get_func_info(const char *p_what, lua_Debug &r_ar) const {
	LuaState *state = get_lua_state();
	if (!state || !state->is_valid()) {
		return false;
	}

	lua_State *L = state->get_lua_state();
	ERR_FAIL_COND_V_MSG(!lua_checkstack(L, 1), false, "LuaCallable.get_func_info(): Stack overflow. Cannot grow stack.");

	if (lua_getref(L, lua_ref) != LUA_TFUNCTION) {
		lua_pop(L, 1);
		return false;
	}

	bool result = (lua_getinfo(L, -1, p_what, &r_ar) != 0);
	lua_pop(L, 1);

	return result;
}

bool LuaCallable::get_func_from_callable_table_or_userdata(lua_State *L) const {
	ERR_FAIL_COND_V_MSG(!lua_checkstack(L, 2), false, "LuaCallable.get_func_from_callable_table_or_userdata(): Stack overflow. Cannot grow stack.");
	ERR_FAIL_COND_V_MSG(lua_getmetatable(L, -1) == 0, false, vformat("LuaCallable.get_func_from_callable_table_or_userdata(): Expected userdata or table %s to have a __call metamethod, but no metatable found.", get_as_text()));

	int type = lua_getfield(L, -1, "__call");
	if (type == LUA_TFUNCTION) {
		lua_remove(L, -2);
		return true;
	} else if (type == LUA_TTABLE || type == LUA_TUSERDATA) {
		lua_remove(L, -2);
		int value_index = lua_gettop(L);
		bool result = get_func_from_callable_table_or_userdata(L);
		lua_remove(L, value_index);

		return result;
	} else {
		lua_pop(L, 2);
		return false;
	}
}

uint32_t LuaCallable::hash() const {
	uint32_t h = HASH_MURMUR3_SEED;
	h = hash_murmur3_one_64(static_cast<uint64_t>(lua_state_id), h);
	h = hash_murmur3_one_64(static_cast<uint64_t>(lua_ref), h);
	return hash_fmix32(h);
}

String LuaCallable::get_as_text() const {
	lua_Debug ar;
	if (get_func_info("n", ar)) {
		return "lua:" + String(ar.name);
	}

	LuaState *state = get_lua_state();
	if (!state || !state->is_valid()) {
		return "lua:<unknown>";
	}

	lua_State *L = state->get_lua_state();
	ERR_FAIL_COND_V_MSG(!lua_checkstack(L, 2), "<unknown>", "LuaCallable.get_as_text(): Stack overflow. Cannot grow stack.");

	lua_getref(L, lua_ref);

	size_t len;
	const char *str = luaL_tolstring(L, -1, &len);
	if (!str) {
		lua_pop(L, 2);
		return "lua:<unknown>";
	}

	String result = "lua:" + String::utf8(str, len);
	lua_pop(L, 2);

	return result;
}

CallableCustom::CompareEqualFunc LuaCallable::get_compare_equal_func() const {
	return &LuaCallable::compare_equal;
}

CallableCustom::CompareLessFunc LuaCallable::get_compare_less_func() const {
	return &LuaCallable::compare_less;
}

ObjectID LuaCallable::get_object() const {
	return lua_state_id;
}

StringName LuaCallable::get_method() const {
	lua_Debug ar;
	if (get_func_info("n", ar) && ar.name && ar.name[0] != '\0') {
		return StringName(String::utf8(ar.name));
	}
	return "<anonymous lambda>"; // The same as in GDScript.
}

bool LuaCallable::is_valid() const {
	LuaState *state = get_lua_state();
	return state != nullptr && state->is_valid();
}

int LuaCallable::get_argument_count(bool &r_is_valid) const {
	lua_Debug ar;
	if (get_func_info("a", ar)) {
		r_is_valid = true;
		return ar.nparams;
	} else {
		r_is_valid = false;
		return 0;
	}
}

void LuaCallable::call(const Variant **p_arguments, int p_argcount, Variant &r_return_value, Callable::CallError &r_call_error) const {
	r_call_error.error = Callable::CallError::CALL_OK;
	r_return_value = Variant();

	LuaState *state = get_lua_state();
	if (!state) {
		ERR_PRINT("LuaCallable.call(): LuaState is null");
		r_call_error.error = Callable::CallError::CALL_ERROR_INSTANCE_IS_NULL;
		return;
	} else if (!state->is_valid()) {
		ERR_PRINT("LuaCallable.call(): LuaState is not valid");
		r_call_error.error = Callable::CallError::CALL_ERROR_INSTANCE_IS_NULL;
		return;
	}

	lua_State *L = state->get_main_thread()->get_lua_state();
	if (!L) {
		ERR_PRINT("LuaCallable.call(): lua_State is null");
		r_call_error.error = Callable::CallError::CALL_ERROR_INSTANCE_IS_NULL;
		return;
	}

	if (!lua_checkstack(L, 1 + p_argcount)) {
		ERR_PRINT(vformat("LuaCallable.call(): Stack overflow. Cannot grow stack for %d arguments.", p_argcount));
		r_call_error.error = Callable::CallError::CALL_ERROR_TOO_MANY_ARGUMENTS;
		return;
	}

	int type = lua_getref(L, lua_ref);
	int self_arg = 0;
	switch (type) {
		case LUA_TFUNCTION:

			break;

		case LUA_TUSERDATA:
			[[fallthrough]];
		case LUA_TTABLE:
			if (!get_func_from_callable_table_or_userdata(L)) {
				ERR_PRINT(vformat("LuaCallable.call(): Expected userdata or table %s to have a __call metamethod", get_as_text()));
				lua_pop(L, 1);
				r_call_error.error = Callable::CallError::CALL_ERROR_INVALID_METHOD;
				return;
			}

			lua_insert(L, -2);
			self_arg = 1;
			break;

		default:
			ERR_PRINT(vformat("LuaCallable.call(): Expected function, userdata, or table, got %s.", lua_typename(L, type)));
			lua_pop(L, 1);
			r_call_error.error = Callable::CallError::CALL_ERROR_INVALID_METHOD;
			return;
	}

	for (int i = 0; i < p_argcount; i++) {
		push_variant(L, *(p_arguments[i]));
	}

	LuauStack error_stack;
	String error;
	const int status = call_in_coroutine(state->get_main_thread(), self_arg + p_argcount, nullptr, r_return_value, error, error_stack);
	if (status != LUA_OK && status != LUA_YIELD) {
		report_script_error(error, error_stack);
	}
}

bool LuaCallable::compare_equal(const CallableCustom *p_a, const CallableCustom *p_b) {
	const LuaCallable *a = static_cast<const LuaCallable *>(p_a);
	const LuaCallable *b = static_cast<const LuaCallable *>(p_b);
	return a->lua_state_id == b->lua_state_id && a->lua_ref == b->lua_ref;
}

bool LuaCallable::compare_less(const CallableCustom *p_a, const CallableCustom *p_b) {
	const LuaCallable *a = static_cast<const LuaCallable *>(p_a);
	const LuaCallable *b = static_cast<const LuaCallable *>(p_b);

	if (a->lua_state_id != b->lua_state_id) {
		return a->lua_state_id < b->lua_state_id;
	}

	return a->lua_ref < b->lua_ref;
}

LuaState *LuaCallable::get_lua_state() const {
	Object *obj = ObjectDB::get_instance(lua_state_id);
	return Object::cast_to<LuaState>(obj);
}

int LuaCallable::get_lua_ref() const {
	return lua_ref;
}

uint32_t LuaStateBoundCallable::hash() const {
	uint32_t h = HASH_MURMUR3_SEED;
	h = hash_murmur3_one_32(callable.hash(), h);
	h = hash_murmur3_one_32(0xB17D, h);
	return hash_fmix32(h);
}

String LuaStateBoundCallable::get_as_text() const {
	return vformat("LuaStateBoundCallable(%s)", callable);
}

CallableCustom::CompareEqualFunc LuaStateBoundCallable::get_compare_equal_func() const {
	return &LuaStateBoundCallable::compare_equal;
}

CallableCustom::CompareLessFunc LuaStateBoundCallable::get_compare_less_func() const {
	return &LuaStateBoundCallable::compare_less;
}

bool LuaStateBoundCallable::is_valid() const {
	return callable.is_valid();
}

ObjectID LuaStateBoundCallable::get_object() const {
	return ObjectID(callable.get_object_id());
}

int LuaStateBoundCallable::get_argument_count(bool &r_is_valid) const {
	if (callable.is_custom()) {
		CallableCustom *custom = callable.get_custom();
		return custom->get_argument_count(r_is_valid);
	} else {
		r_is_valid = true;
		return callable.get_argument_count();
	}
}

void LuaStateBoundCallable::call(const Variant **p_arguments, int p_argcount, Variant &r_return_value, Callable::CallError &r_call_error) const {
	if (!callable.is_valid()) {
		r_call_error.error = Callable::CallError::CALL_ERROR_INVALID_METHOD;
		ERR_FAIL_MSG("LuaStateBoundCallable.call(): Callable is not valid.");
	}

	if (p_argcount < 1) {
		r_call_error.error = Callable::CallError::CALL_ERROR_TOO_FEW_ARGUMENTS;
		r_call_error.argument = 0;
		r_call_error.expected = 1;
		ERR_FAIL_MSG("LuaStateBoundCallable.call(): At least one argument (the LuaState) is required.");
	}

	LuaState *state = Object::cast_to<LuaState>(*p_arguments[0]);
	if (!state) {
		r_call_error.error = Callable::CallError::CALL_ERROR_INVALID_ARGUMENT;
		ERR_FAIL_MSG("LuaStateBoundCallable.call(): First argument must be a valid LuaState.");
	}

	Array args;
	args.resize(p_argcount);
	for (int i = 0; i < p_argcount; i++) {
		args[i] = *(p_arguments[i]);
	}

	r_return_value = callable.callv(args);
	r_call_error.error = Callable::CallError::CALL_OK;
}

bool LuaStateBoundCallable::compare_equal(const CallableCustom *p_a, const CallableCustom *p_b) {
	const LuaStateBoundCallable *a = static_cast<const LuaStateBoundCallable *>(p_a);
	const LuaStateBoundCallable *b = static_cast<const LuaStateBoundCallable *>(p_b);
	return a->callable == b->callable;
}

bool LuaStateBoundCallable::compare_less(const CallableCustom *p_a, const CallableCustom *p_b) {
	const LuaStateBoundCallable *a = static_cast<const LuaStateBoundCallable *>(p_a);
	const LuaStateBoundCallable *b = static_cast<const LuaStateBoundCallable *>(p_b);

	return Variant(a->callable) < Variant(b->callable);
}
