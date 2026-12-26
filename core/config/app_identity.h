/**************************************************************************/
/*  app_identity.h                                                        */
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

#include "core/string/ustring.h"
#include "core/templates/vector.h"

class AppIdentity {
public:
	static String cmdline_flag_value(const String &p_flag);
	static String cmdline_equals_value(const String &p_prefix);
	static String env_first(const Vector<String> &p_names);
	static String project_first(const Vector<String> &p_keys);
	static String resolve_app_id(const String &p_baked, const String &p_fallback);
	static String resolve_build_id(const String &p_baked, const String &p_fallback);
	static String resolve_endpoint(const String &p_baked, const String &p_project_key, const String &p_fallback = String());
	static String editor_fallback_app_id();
	static String editor_fallback_build_id();
	// A developer marks a computer as their own for one game, in the editor or the
	// Hub. That game then says so, and its reports do not count as a player's. Other
	// games on the computer are never told.
	static String own_games_file();
	static bool is_own_computer(const String &p_app_id);
	static Error set_own_computer(const String &p_app_id, bool p_own);
};
