/**************************************************************************/
/*  justamcp_error_taxonomy.h                                             */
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
#include "core/variant/dictionary.h"

namespace JustAMCPErrorPrefix {
inline constexpr const char *VALIDATION = "validation:";
inline constexpr const char *DENIED = "denied:";
inline constexpr const char *NOT_READY = "not_ready:";
inline constexpr const char *NO_INSTANCE = "no_instance:";
inline constexpr const char *TIMEOUT = "timeout:";
inline constexpr const char *CANCELLED = "cancelled:";
inline constexpr const char *OUTCOME_UNKNOWN = "outcome_unknown:";
inline constexpr const char *UNSUPPORTED_HEADLESS = "unsupported_headless:";
inline constexpr const char *NO_GAME_SESSION = "no_game_session:";
inline constexpr const char *REMOTE_ERROR = "remote_error:";
} // namespace JustAMCPErrorPrefix

#ifndef JUSTAMCP_ERR_VALIDATION
#define JUSTAMCP_ERR_VALIDATION JustAMCPErrorPrefix::VALIDATION
#define JUSTAMCP_ERR_DENIED JustAMCPErrorPrefix::DENIED
#define JUSTAMCP_ERR_NOT_READY JustAMCPErrorPrefix::NOT_READY
#define JUSTAMCP_ERR_NO_INSTANCE JustAMCPErrorPrefix::NO_INSTANCE
#define JUSTAMCP_ERR_TIMEOUT JustAMCPErrorPrefix::TIMEOUT
#define JUSTAMCP_ERR_CANCELLED JustAMCPErrorPrefix::CANCELLED
#define JUSTAMCP_ERR_OUTCOME_UNKNOWN JustAMCPErrorPrefix::OUTCOME_UNKNOWN
#define JUSTAMCP_ERR_UNSUPPORTED_HEADLESS JustAMCPErrorPrefix::UNSUPPORTED_HEADLESS
#define JUSTAMCP_ERR_NO_GAME_SESSION JustAMCPErrorPrefix::NO_GAME_SESSION
#define JUSTAMCP_ERR_REMOTE_ERROR JustAMCPErrorPrefix::REMOTE_ERROR
#endif

inline bool justamcp_has_standard_error_prefix(const String &p_msg) {
	static const char *k_prefixes[] = {
		JustAMCPErrorPrefix::VALIDATION,
		JustAMCPErrorPrefix::DENIED,
		JustAMCPErrorPrefix::NOT_READY,
		JustAMCPErrorPrefix::NO_INSTANCE,
		JustAMCPErrorPrefix::TIMEOUT,
		JustAMCPErrorPrefix::CANCELLED,
		JustAMCPErrorPrefix::OUTCOME_UNKNOWN,
		JustAMCPErrorPrefix::UNSUPPORTED_HEADLESS,
		JustAMCPErrorPrefix::NO_GAME_SESSION,
		JustAMCPErrorPrefix::REMOTE_ERROR,
		nullptr,
	};
	for (int i = 0; k_prefixes[i] != nullptr; i++) {
		if (p_msg.begins_with(k_prefixes[i])) {
			return true;
		}
	}
	return false;
}

inline String justamcp_format_error(const char *p_prefix, const String &p_message) {
	if (justamcp_has_standard_error_prefix(p_message)) {
		return p_message;
	}
	return String(p_prefix) + " " + p_message;
}

inline Dictionary justamcp_make_error(const char *p_prefix, const String &p_message, const String &p_code = "") {
	Dictionary res;
	res["ok"] = false;
	res["error"] = justamcp_format_error(p_prefix, p_message);
	String kind = String(p_prefix).trim_suffix(":");
	res["error_kind"] = kind;
	res["error_category"] = kind;
	if (!p_code.is_empty()) {
		res["code"] = p_code;
	}
	return res;
}
