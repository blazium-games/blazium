/**************************************************************************/
/*  telemetry_consent.h                                                   */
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

#include "core/error/error_list.h"
#include "core/string/ustring.h"
#include "core/variant/dictionary.h"

class TelemetryConsent {
public:
	enum State {
		STATE_UNSET = 0,
		STATE_ACCEPTED = 1,
		STATE_DECLINED = 2,
	};

	static constexpr const char *CATEGORY_CRASHES = "crashes";
	static constexpr const char *CATEGORY_ERRORS = "errors";
	static constexpr const char *CATEGORY_PERFORMANCE = "performance";
	static constexpr const char *CATEGORY_USAGE = "usage";

	static bool is_valid_category(const String &p_category);
	static State parse_state(const String &p_value);
	static String state_to_string(State p_state);

	static String consent_file_path();
	static void reload();
	static void clear_runtime_cache();

	static bool has_saved_choice();
	static State get_category(const String &p_category);
	static String get_category_string(const String &p_category);
	static Error set_category(const String &p_category, State p_state);
	static Error set_choices(const Dictionary &p_choices);
	static Dictionary get_choices();

	static void set_restricted_session(bool p_restricted);
	static bool is_restricted_session();
	static bool is_category_allowed(const String &p_category, bool p_require_consent);
};
