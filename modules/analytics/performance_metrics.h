/**************************************************************************/
/*  performance_metrics.h                                                 */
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

#include "core/object/object_id.h"
#include "core/os/mutex.h"
#include "core/os/semaphore.h"
#include "core/os/thread.h"
#include "core/string/ustring.h"
#include "core/templates/hash_map.h"
#include "core/templates/hash_set.h"
#include "core/templates/safe_refcount.h"
#include "core/variant/array.h"
#include "core/variant/callable.h"
#include "core/variant/dictionary.h"
#include "core/variant/typed_array.h"

class Analytics;
class AnalyticsHTTP;

// Measures every frame, sums it up in windows and sends them apart from the
// events. Everything runs on the main thread, except the upload itself and
// writing a closed window to disk, which can take longer than a frame.
class PerformanceMetrics {
public:
	enum Group {
		GROUP_FRAME = 1,
		GROUP_CPU_GPU = 2,
		GROUP_RENDERING = 4,
		GROUP_MEMORY = 8,
		GROUP_NETWORK = 16,
		GROUP_LOADING = 32,
		GROUP_CUSTOM = 64,
	};

	enum CustomType {
		CUSTOM_COUNTER,
		CUSTOM_GAUGE,
		CUSTOM_DISTRIBUTION,
	};

	static constexpr int MAX_QUEUE_BYTES = 1024 * 1024;
	static constexpr int MAX_BATCH_BYTES = 64 * 1024;
	static constexpr int MAX_BYTES_PER_HOUR = 150 * 1024;
	static constexpr int MAX_CUSTOM = 64;

private:
	struct Level {
		const char *unit = "";
		bool counter = false;
		PerformanceValue value;
	};

	// One metric of the game with one set of attributes.
	struct Custom {
		String name;
		String unit;
		CustomType type = CUSTOM_COUNTER;
		Dictionary attributes;
		PerformanceHistogram values; // The buckets are used by distributions only.
	};

	Analytics *analytics = nullptr;
	int groups = 0;
	bool started = false;
	bool stopped = false;
	bool refused = false; // The service said no. Ask again at the next start.
	bool first_frame_seen = false;
	bool measuring_viewport = false;
	uint64_t next_tick = 0;

	PerformanceFrameGate gate;
	PerformanceHistogram frames;
	uint32_t hitches[3] = {};
	uint64_t over_budget = 0;
	double budget_msec = 1000.0 / 60.0;
	HashMap<String, Level> levels;
	Array loading;
	HashMap<String, Custom> custom;
	HashMap<String, String> custom_kinds; // A metric keeps the type and unit it was first sent with.
	HashSet<String> custom_problems;
	Dictionary custom_attributes;

	String scene_path;
	String session_id;
	String shared_session; // The number of the crash report, or empty while session_id is one of its own.
	uint64_t frame_start = 0;
	uint64_t level_start = 0;
	uint64_t closed_minute = 0;
	int closed_in_minute = 0;

	uint64_t last_sample = 0;
	double last_compilations = -1.0;
	ObjectID last_peer;
	int last_hosts = 0;
	uint32_t last_traffic[4] = {};

	String quality;
	Callable filter;

	// The rows of closed windows, and where they go. They have a thread of their
	// own: the worker threads belong to the game, which may keep them all busy.
	TypedArray<Dictionary> closed_rows;
	String rows_dir;
	Mutex rows_mutex; // For the two above.
	Mutex file_mutex; // Held while rows are written. Always taken before rows_mutex.
	Thread write_thread;
	Semaphore write_wanted;
	SafeFlag write_stop;
	// Another program held the file when it had to go. Until it is gone, nothing
	// is written to it or sent from it.
	SafeFlag forget_left;
	String forget_dir; // Guarded by rows_mutex.

	AnalyticsHTTP *request = nullptr;
	Dictionary sending_ids;
	uint64_t next_send = 0;
	int retries = 0;
	PerformanceByteBudget bytes_sent;

	void _level(const char *p_name, const char *p_unit, double p_value, bool p_counter = false);
	void _sample(uint64_t p_now);
	void _sample_network(double p_seconds);
	void _measure_viewport(bool p_enable);
	Dictionary _metric(const String &p_name, const char *p_type, const char *p_unit, uint64_t p_start, uint64_t p_now, const PerformanceValue &p_value) const;
	Dictionary _distribution(const String &p_name, const char *p_unit, uint64_t p_start, uint64_t p_now, const PerformanceHistogram &p_values) const;
	void _restart(uint64_t p_now, bool p_levels);
	bool _custom_problem(const String &p_text);
	static String _attribute_problem(const Dictionary &p_attributes);
	void _store(const Dictionary &p_batch, const String &p_windows, int p_count);
	void _write_closed(bool p_wait);
	void _write_rows();
	static void _writer(void *p_self);
	void _stop_writer();
	void _poll_request(uint64_t p_now);
	void _retry(uint64_t p_now);
	void _forget();
	Dictionary _attributes() const;

public:
	static String gpu_family(const String &p_adapter);
	static String driver_version(const String &p_text, const String &p_adapter, bool p_opengl);
	static String metrics_endpoint(const String &p_endpoint);

	String get_directory() const;
	int get_groups() const { return groups; }

	// Reads the settings and the player's choice. Without both, it deletes
	// whatever is still waiting on disk.
	void refresh(uint64_t p_now);
	// Takes the number that the player's choice allows.
	void refresh_session(uint64_t p_now);
	// Empty: a random number that nothing else has. What was measured before keeps the old one.
	void use_session(uint64_t p_now, const String &p_shared);
	// Deletes everything that was not sent yet, and takes a new number for what is
	// measured from now on. The install ID is added when a window is sent, so an
	// old window must not wait for a new ID.
	void forget_unsent(uint64_t p_now);
	void process(uint64_t p_now, uint64_t p_scene);
	void set_background(bool p_background, uint64_t p_now);
	// With p_wait, the window is on disk when this returns.
	void close_window(uint64_t p_now, bool p_all, bool p_wait = false);
	bool is_writing() const; // A closed window is not on disk yet.
	// All closed windows are on disk when this returns.
	void wait_for_write();
	void send(uint64_t p_now);
	void cancel_send();
	void shutdown(uint64_t p_now);

	// Numbers the game measures itself. False when the value is not counted.
	bool add_custom(uint64_t p_now, CustomType p_type, const String &p_name, double p_value, const String &p_unit, const Dictionary &p_attributes);
	bool set_custom_attributes(const Dictionary &p_attributes);

	void set_quality(const String &p_quality) { quality = p_quality.strip_edges().left(32); }
	void set_filter(const Callable &p_filter) { filter = p_filter; }

	PerformanceMetrics(Analytics *p_analytics) :
			analytics(p_analytics) {}
	~PerformanceMetrics();
};
