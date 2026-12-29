/**************************************************************************/
/*  blazium_games_log_text.h                                              */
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
#include "core/variant/variant.h"

// What the ready bug report form may take from the log of the game.
//
// The engine writes the graphics card and more before the game starts, in a form that changes with the version. So a
// line of our own marks where the game starts, and nothing before it is ever sent. Without that line no log is sent.
// The rules are the same as in the Godot, Unity and Unreal plugins. They help, but they cannot know every format.
class BlaziumGamesLogText {
	static int64_t start;

	static int64_t _find(const String &p_file, int64_t p_from);

public:
	static constexpr int64_t LIMIT = 64 * 1024;
	static constexpr int MAX_LINE = 2000;
	static const char *const GAME_START;

	// Only the first call counts.
	static void mark_start();
	static String last_lines();

	// The parts, for the tests.
	static String end(const String &p_file, int64_t p_from, const PackedStringArray &p_homes, const PackedStringArray &p_names);
	static String clean(const String &p_text, const PackedStringArray &p_homes, const PackedStringArray &p_names);
};
