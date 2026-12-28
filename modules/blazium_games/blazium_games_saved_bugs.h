/**************************************************************************/
/*  blazium_games_saved_bugs.h                                            */
/**************************************************************************/
/*                         This file is part of:                          */
/*                            BLAZIUM ENGINE                              */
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

#pragma once

#include "core/string/ustring.h"
#include "core/variant/dictionary.h"
#include "core/variant/variant.h"

// A bug report as the engine sends it.
struct BlaziumGamesBug {
	String key; // 32 hex digits. The service makes one ticket for one key.
	String game;
	String build;
	String owner; // Says whose report it is without naming the account. Empty for a guest.
	Dictionary fields;
	PackedByteArray picture;
	String picture_type;
};

// Bug reports that wait on this device because there was no connection. They hold no token.
class BlaziumGamesSavedBugs {
public:
	static constexpr int MOST = 5;
	static constexpr int64_t SECONDS = 7 * 24 * 60 * 60;
	static constexpr uint64_t PICTURE_BYTES = 2 * 1024 * 1024;

	// Deletes what is too old. The oldest report comes first.
	static PackedStringArray keys();
	static bool read(const String &p_key, BlaziumGamesBug &r_bug);
	// Returns why the report was not kept, or "". r_code is "too_many_saved" or "not_saved" then.
	static String save(const BlaziumGamesBug &p_bug, String &r_code);
	static void remove(const String &p_key);
	static void clear();

	// The native library has reports of its own, and deletes them only while it runs. This is kept on the device.
	static void set_library_clear_due(bool p_due);
	static bool is_library_clear_due();

	// Tests keep their reports in a folder of their own and move the clock. Only what is on the disk stays known.
	static void set_test_folder(const String &p_folder, int64_t p_later = 0);

private:
	static String test_folder;
	static int64_t test_later;
	static bool library_clear_due;

	static String _folder();
	static String _library_clear_file();
	static int64_t _now();
	static bool _is_key(const String &p_text);
	static String _file(const String &p_key);
};
