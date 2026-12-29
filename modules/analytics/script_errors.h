/**************************************************************************/
/*  script_errors.h                                                       */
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

#include "performance_stats.h"

#include "core/io/logger.h"
#include "core/os/mutex.h"
#include "core/string/ustring.h"
#include "core/templates/hash_map.h"
#include "core/templates/safe_refcount.h"
#include "core/variant/array.h"
#include "core/variant/dictionary.h"

class Analytics;
class AnalyticsHTTP;

// Counts script errors by place. The engine calls log_error() on the thread
// that had the error, so nothing here may print or wait for another thread.
class ScriptErrorLog : public Logger {
public:
	static constexpr int MAX_PLACES = 100;
	static constexpr int MAX_FRAMES = 16;
	static constexpr int64_t MAX_COUNT = 1000000;
	static constexpr int NEW_PER_FRAME = 5;
	static constexpr int NEW_PER_SPAN = 20;
	static constexpr uint64_t SPAN_USEC = 10000000;

	struct Frame {
		String file;
		String function;
		int line = 0;
	};

private:
	struct Place {
		Frame place;
		Vector<Frame> stack;
		String scene;
		bool script = false;
		bool reported = false;
		int64_t count = 0;
		int64_t last_time = 0;
	};

	BinaryMutex mutex;
	SafeFlag enabled;
	HashMap<String, Place> places;
	String scene;
	int64_t clock = 0;
	int new_in_frame = 0;
	int new_in_span = 0;
	uint64_t span_start = 0;
	uint64_t dropped = 0;
	uint64_t total = 0;

	static String _key(bool p_script, const Frame &p_place);

public:
	virtual void logv(const char *p_format, va_list p_list, bool p_err) override _PRINTF_FORMAT_ATTRIBUTE_2_0 {}
	virtual void log_error(const char *p_function, const char *p_file, int p_line, const char *p_code, const char *p_rationale, bool p_editor_notify = false, ErrorType p_type = ERR_ERROR, const Vector<Ref<ScriptBacktrace>> &p_script_backtraces = {}) override;

	void set_enabled(bool p_enabled);
	bool is_enabled() const { return enabled.is_set(); }
	void next_frame(const String &p_scene, uint64_t p_now, int64_t p_time);
	void record(bool p_script, const Frame &p_place, const Vector<Frame> &p_stack);
	// Returns what happened since the last call, at most p_max places.
	Array take(int p_max);
	void give_back(const Array &p_errors);
	uint64_t get_dropped();
	uint64_t get_total(); // All errors since the start of the game, also those of full places.
};

// Sends the counts in batches after the player allowed error reports. It never
// opens a window, and never sends the text of an error or a variable's value.
class ScriptErrors {
public:
	static constexpr int MAX_QUEUE_BYTES = 512 * 1024;
	static constexpr int MAX_BYTES_PER_HOUR = 512 * 1024;
	static constexpr int MAX_ENTRIES = 25;

private:
	Analytics *analytics = nullptr;
	ScriptErrorLog *log = nullptr; // The OS deletes it, after this object.
	bool install_tried = false;
	bool started = false;
	bool stopped = false;
	bool refused = false; // The service said no. Ask again at the next start.
	uint64_t next_tick = 0;
	uint64_t next_store = 0;
	uint64_t next_send = 0;
	uint64_t scene_id = 0;
	String scene_path;
	int retries = 0;
	AnalyticsHTTP *request = nullptr;
	Dictionary sending_ids;
	PerformanceByteBudget bytes_sent;

	void _forget();
	bool _store_batch(const Array &p_errors);
	void _retry(uint64_t p_now);
	void _poll_request(uint64_t p_now);

public:
	static bool is_wanted();
	static String errors_endpoint(const String &p_endpoint);

	String get_directory() const;
	ScriptErrorLog *get_log() const { return log; }

	// Call it before the game starts threads. The logger list has no lock.
	void install();
	void refresh(uint64_t p_now);
	void process(uint64_t p_now, uint64_t p_scene);
	void store();
	void send(uint64_t p_now);
	void cancel_send();
	void shutdown();

	ScriptErrors(Analytics *p_analytics) :
			analytics(p_analytics) {}
	~ScriptErrors();
};
