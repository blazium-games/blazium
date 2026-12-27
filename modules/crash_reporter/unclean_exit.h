/**************************************************************************/
/*  unclean_exit.h                                                        */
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
#include "core/variant/dictionary.h"

// Notices that an earlier run of the game never ended in the normal way, for
// example because the system ended it or the power failed. Each run has a small
// file while it lasts. A file that is left over and no longer renewed belongs to
// a run that is gone. It names no player, installation or play session.
class UncleanExit {
public:
	static constexpr int64_t BEAT_SEC = 20; // A running game renews its file this often.
	static constexpr int64_t GONE_SEC = 50;
	static constexpr int64_t MAX_AGE_SEC = 7 * 24 * 3600; // The service takes nothing older.
	static constexpr int MAX_REPORTS = 5; // For each start of the game.

	struct Report {
		String id; // Random, and the same after a retry, so that nothing counts twice.
		String app_id;
		String build_id;
		Vector<uint8_t> body;
	};

	// Where errors go for this address of crash reports. Empty for another kind of address.
	static String errors_endpoint(const String &p_crash_endpoint);
	static String run_path(const String &p_dir, const String &p_id);
	static Error save_run(const String &p_dir, const String &p_id, const Dictionary &p_run, const String &p_scene, int64_t p_now);
	static void remove_run(const String &p_dir, const String &p_id);
	static void forget_all(const String &p_dir);
	// Finds a run that is gone, and removes files that can never be sent. r_later is
	// set when another file is still fresh: a second window of the game, or a run
	// that ended a moment ago.
	static bool find_gone(const String &p_dir, const String &p_own_id, const String &p_app_id, int64_t p_now, Report &r_report, bool &r_later);
};
