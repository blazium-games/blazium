/**************************************************************************/
/*  analytics_queue.h                                                     */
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
#include "core/variant/typed_array.h"

class AnalyticsQueue {
public:
	static constexpr int MAX_BYTES = 5 * 1024 * 1024;
	static constexpr int MAX_BATCH_BYTES = 256 * 1024;
	static int eviction_tier(const String &p_event);
	static String events_path(const String &p_dir);
	// The time that decides which events are too old. A clock that is set forward
	// while the game runs does not make the waiting events older.
	static int64_t expiry_time(int64_t p_start_unix, uint64_t p_running_msec, int64_t p_now_unix);
	static Error append(const String &p_dir, const Dictionary &p_event, int p_max_bytes = MAX_BYTES);
	static TypedArray<Dictionary> load(const String &p_dir, int p_limit = 0);
	static Error acknowledge(const String &p_dir, const Dictionary &p_ids);
	static int size(const String &p_dir);
	static Error clear(const String &p_dir);
	static Error replace(const String &p_dir, const TypedArray<Dictionary> &p_events, int p_max_bytes = MAX_BYTES);
};
