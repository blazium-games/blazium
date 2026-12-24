/**************************************************************************/
/*  justamcp_perf_collector.h                                             */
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

#include <cstdint>

// Fixed 402-bucket log2 histogram matching Blazium Games metrics (#210 / #211).
// Bucket 0 holds values <= 2^-10; bucket i (1..400) holds values up to 2^(i/8 - 10);
// bucket 401 holds overflow values > 2^40. Each bucket is ~9% wide.
class JustAMCPMetricHistogram {
public:
	static constexpr int BUCKETS_PER_DOUBLING = 8;
	static constexpr int FIRST_EXPONENT = -10;
	static constexpr int TOP_BUCKET = 400;
	static constexpr int OVERFLOW_BUCKET = TOP_BUCKET + 1;
	static constexpr int BUCKET_COUNT = OVERFLOW_BUCKET + 1;

private:
	int64_t counts[BUCKET_COUNT] = {};
	int64_t total_count = 0;
	double sum = 0.0;
	double min_val = 0.0;
	double max_val = 0.0;

public:
	static double bucket_upper(int p_index);
	static int bucket_of(double p_value);

	void clear();
	void add_sample(double p_value);

	int64_t get_count() const { return total_count; }
	double get_sum() const { return sum; }
	double get_min() const { return total_count > 0 ? min_val : 0.0; }
	double get_max() const { return total_count > 0 ? max_val : 0.0; }
	int64_t get_bucket_count(int p_index) const { return (p_index >= 0 && p_index < BUCKET_COUNT) ? counts[p_index] : 0; }

	double percentile(int p_percent) const;
	Array to_wire_buckets() const;
};

class JustAMCPPerfCollector {
public:
	static void register_debugger_capture();
	static void unregister_debugger_capture();

	static void attach_telemetry_observers();
	static void detach_telemetry_observers();

	static void on_frame(uint64_t p_frame_usec, uint64_t p_process_usec, uint64_t p_physics_usec, uint64_t p_navigation_usec, double p_physics_frame_time);
	static void note_input_received(uint64_t p_usec);

	static String current_process_role();
	static bool is_headless();
	static String current_scene_path();

	static Dictionary get_input_latency_snapshot();
	static Dictionary get_feel_metrics_snapshot();
	static Dictionary build_performance_monitors_snapshot(const Dictionary &p_params = Dictionary());

	static Dictionary start_perf_capture(const Dictionary &p_params);
	static Dictionary poll_perf_capture(const Dictionary &p_params = Dictionary());
	static Dictionary stop_perf_capture(const Dictionary &p_params = Dictionary());

	static Dictionary start_profiler_capture(const Dictionary &p_params);
	static Dictionary poll_profiler_capture(const Dictionary &p_params = Dictionary());
	static Dictionary stop_profiler_capture(const Dictionary &p_params = Dictionary());

	static Dictionary compare_captures(const Dictionary &p_before, const Dictionary &p_after);
	static Dictionary execute_runtime_perf_command(const String &p_command, const Dictionary &p_params);

	static Dictionary get_last_crash_service_response();
	static Dictionary get_last_analytics_service_response();
	static void record_crash_service_response(const String &p_id, bool p_ok, int p_status_code, const String &p_message);
	static void record_analytics_service_response(bool p_ok, int p_sent_count, const String &p_message);

	static Dictionary parse_script_signature(const String &p_signature);

#ifdef TESTS_ENABLED
	static void test_reset();
	static void test_set_headless_override(int p_mode); // -1 = none, 0 = false, 1 = true
	static void test_set_process_role_override(const String &p_role); // "" = none, "game" or "editor"
	static void test_record_synthetic_frame(double p_frame_ms, double p_process_ms, double p_physics_ms, const String &p_scene, const Array &p_script_functions = Array(), const Array &p_errors = Array());
#endif
};
