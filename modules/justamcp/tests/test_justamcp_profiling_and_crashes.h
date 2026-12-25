/**************************************************************************/
/*  test_justamcp_profiling_and_crashes.h                                 */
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

#ifdef TOOLS_ENABLED

#include "tests/test_macros.h"

void test_justamcp_unknown_profiling_tool_returns_error();
void test_justamcp_performance_monitors_target_game_vs_editor();
void test_justamcp_runtime_perf_capture_300ms_freeze_and_isolation();
void test_justamcp_runtime_perf_capture_edge_cases();
void test_justamcp_histogram_and_perf_compare();
void test_justamcp_profiler_capture_and_gdscript_freeze();
void test_justamcp_feel_metrics_real_input_latency();
void test_justamcp_local_crashes_separation_and_redaction();
void test_justamcp_telemetry_status_schemas_readonly_and_prompt();

TEST_CASE("[Modules][JustAMCP][Profiling] unknown profiling tool returns error") {
	test_justamcp_unknown_profiling_tool_returns_error();
}

TEST_CASE("[Modules][JustAMCP][Profiling] performance monitors target game vs editor") {
	test_justamcp_performance_monitors_target_game_vs_editor();
}

TEST_CASE("[Modules][JustAMCP][Profiling] runtime_perf_capture 300ms freeze without editor leak") {
	test_justamcp_runtime_perf_capture_300ms_freeze_and_isolation();
}

TEST_CASE("[Modules][JustAMCP][Profiling] runtime_perf_capture no game, mid-close, and headless") {
	test_justamcp_runtime_perf_capture_edge_cases();
}

TEST_CASE("[Modules][JustAMCP][Profiling] 402-bucket histogram and runtime_perf_compare") {
	test_justamcp_histogram_and_perf_compare();
}

TEST_CASE("[Modules][JustAMCP][Profiling] profiler_capture top script functions and real GDScript freeze") {
	test_justamcp_profiler_capture_and_gdscript_freeze();
}

TEST_CASE("[Modules][JustAMCP][Profiling] runtime_feel_metrics real input latency") {
	test_justamcp_feel_metrics_real_input_latency();
}

TEST_CASE("[Modules][JustAMCP][Profiling] crash_list_local separation and crash_read_local redaction") {
	test_justamcp_local_crashes_separation_and_redaction();
}

TEST_CASE("[Modules][JustAMCP][Profiling] telemetry_status, schemas, readonly, and reproduce_slow_build prompt") {
	test_justamcp_telemetry_status_schemas_readonly_and_prompt();
}

#endif
