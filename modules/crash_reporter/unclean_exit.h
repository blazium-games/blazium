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
#include "core/templates/hash_map.h"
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
	static constexpr uint64_t LOOK_AGAIN_MSEC = 30000; // Longer than BEAT_SEC, so a run that goes on renews its file in between.
	static constexpr int64_t MAX_AGE_SEC = 7 * 24 * 3600; // The service takes nothing older.
	static constexpr int MAX_REPORTS = 5; // For each start of the game.

	struct Report {
		String id; // Random, and the same after a retry, so that nothing counts twice.
		String app_id;
		String build_id;
		Vector<uint8_t> body;
	};

	// An old file is only a sign. A second copy of the game can still be open and stand still, for
	// example while it loads or after the computer slept. So a run is gone only if its file is
	// the same in two looks. This holds the first look at each old file.
	struct Look {
		int64_t seen = 0;
		uint64_t at_ms = 0;
	};
	typedef HashMap<String, Look> Looks;

	// Where errors go for this address of crash reports. Empty for another kind of address.
	static String errors_endpoint(const String &p_crash_endpoint);
	static String run_path(const String &p_dir, const String &p_id);
	static Error save_run(const String &p_dir, const String &p_id, const Dictionary &p_run, const String &p_scene, int64_t p_now);
	static void remove_run(const String &p_dir, const String &p_id);
	static void forget_all(const String &p_dir);
	// Finds a run that is gone, and removes files that can never be sent. r_later is
	// set when another file needs one more look: a second window of the game, or a run
	// that ended. p_now is the time of the clock, p_ticks_ms the time since the start.
	static bool find_gone(const String &p_dir, const String &p_own_id, const String &p_app_id, int64_t p_now, uint64_t p_ticks_ms, Looks &r_looks, Report &r_report, bool &r_later);
};
