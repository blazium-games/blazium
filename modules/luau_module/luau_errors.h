/**************************************************************************/
/*  luau_errors.h                                                           */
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

#include "core/object/script_language.h"
#include "core/string/ustring.h"
#include "core/templates/vector.h"

struct lua_State;

namespace luau_module {

using LuauStack = Vector<ScriptLanguage::StackInfo>;

// lua_pcall() that keeps the stack of the place that failed. Afterwards the
// failed functions are gone, and nothing could tell where the error was.
int call_protected(lua_State *p_L, int p_nargs, int p_nresults, LuauStack &r_error_stack);
int resume_protected(lua_State *p_L, int p_nargs, LuauStack &r_error_stack);

// Prints it like an error in GDScript, with the file and line of the script.
void report_script_error(const String &p_text, const LuauStack &p_error_stack);

// The stack of the error that is being reported, or of the code that runs now.
LuauStack get_current_stack();

} //namespace luau_module
