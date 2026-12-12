/**************************************************************************/
/*  justamcp_image_registry.h                                             */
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
#include "core/variant/array.h"
#include "core/variant/dictionary.h"

class JustAMCPImageRegistry {
public:
	static constexpr int MAX_IMAGES_PER_CALL = 8;
	static constexpr int MAX_STORED_IMAGES = 128;

	// Registers a base64-encoded image and returns a lightweight handle Dictionary:
	// { "__blazium_image_id": int, "mime_type": String, "width": int, "height": int, "byte_length": int }
	static Dictionary register_image(const String &p_base64, const String &p_mime_type = "image/png", int p_width = 0, int p_height = 0);

	// Resolves a handle ID into a native MCP ImageContent block:
	// { "type": "image", "data": String, "mimeType": String }
	static bool resolve_image_content(int64_t p_id, Dictionary &r_content);

	// Formats a lightweight placeholder string for text/log outputs.
	static String format_handle_placeholder(const Dictionary &p_handle);

	// Returns true if p_dict is an image handle dictionary.
	static bool is_image_handle(const Dictionary &p_dict);

	// Strips raw base64 image fields recursively from p_result, replacing them with handles
	// and populating r_image_contents (capped at MAX_IMAGES_PER_CALL).
	static Dictionary redact_result(const Dictionary &p_result, Array &r_image_contents);

	// Clears stored images (for tests and shutdown).
	static void clear();
};
