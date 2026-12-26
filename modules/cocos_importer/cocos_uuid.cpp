/**************************************************************************/
/*  cocos_uuid.cpp                                                        */
/**************************************************************************/
/*                         This file is part of:                          */
/*                             BLAZIUM ENGINE                             */
/*                          https://blazium.app                           */
/**************************************************************************/
/* Copyright (c) 2024-present Blazium Engine contributors.                */
/* Copyright (c) 2014-present Godot Engine contributors (see AUTHORS.md). */
/* Copyright (c) 2007-2014 Juan Linietsky, Ariel Manzur.                  */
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

#include "cocos_uuid.h"

static int _b64_value(char32_t c) {
	if (c >= 'A' && c <= 'Z') {
		return c - 'A';
	}
	if (c >= 'a' && c <= 'z') {
		return c - 'a' + 26;
	}
	if (c >= '0' && c <= '9') {
		return c - '0' + 52;
	}
	if (c == '+') {
		return 62;
	}
	if (c == '/') {
		return 63;
	}
	return -1;
}

static bool _is_hex(char32_t c) {
	return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F');
}

bool CocosUUID::is_compressed(const String &p_str) {
	const int len = p_str.length();
	if (len != 22 && len != 23) {
		return false;
	}
	const int keep = len == 22 ? 2 : 5;
	for (int i = 0; i < len; i++) {
		if (i < keep ? !_is_hex(p_str[i]) : _b64_value(p_str[i]) < 0) {
			return false;
		}
	}
	return true;
}

String CocosUUID::decompress(const String &p_compressed) {
	if (!is_compressed(p_compressed)) {
		return String();
	}
	static const char *hex = "0123456789abcdef";
	const int len = p_compressed.length();
	// 22 chars: 2 hex + 20 base64 (30 hex). 23 chars: 5 hex + 18 base64 (27 hex).
	const int keep = len == 22 ? 2 : 5;

	String flat = p_compressed.substr(0, keep).to_lower();
	for (int i = keep; i + 1 < len; i += 2) {
		const int lhs = _b64_value(p_compressed[i]);
		const int rhs = _b64_value(p_compressed[i + 1]);
		flat += String::chr(hex[lhs >> 2]);
		flat += String::chr(hex[((lhs & 3) << 2) | (rhs >> 4)]);
		flat += String::chr(hex[rhs & 0xF]);
	}
	if (flat.length() != 32) {
		return String();
	}
	return flat.substr(0, 8) + "-" + flat.substr(8, 4) + "-" + flat.substr(12, 4) + "-" + flat.substr(16, 4) + "-" + flat.substr(20, 12);
}

String CocosUUID::base(const String &p_uuid) {
	const int at = p_uuid.find_char('@');
	return at < 0 ? p_uuid : p_uuid.substr(0, at);
}
