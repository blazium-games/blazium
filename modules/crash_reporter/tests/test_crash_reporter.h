/**************************************************************************/
/*  test_crash_reporter.h                                                 */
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

#include "tests/test_macros.h"

void test_crash_reporter_multipart();
void test_crash_reporter_state_and_scan();
void test_crash_reporter_cleans_game_texts();
void test_crash_reporter_cleans_known_names();
void test_crash_reporter_keeps_the_newest();
void test_crash_reporter_metadata_json();
void test_crash_reporter_log_is_written();
void test_crash_reporter_shared_identity();
void test_crash_reporter_own_computer();
void test_crash_reporter_sidecar_sha256();
void test_crash_reporter_dump_apis();
void test_crash_reporter_player_ids();
void test_crash_reporter_window_language();
void test_crash_reporter_consent_and_cleanup();
void test_crash_reporter_unclean_exits();
void test_crash_reporter_android_exit_kinds();
void test_crash_reporter_android_native_trace();
void test_crash_reporter_android_freeze_trace();
void test_crash_reporter_android_reports();
void test_crash_reporter_android_record_needs_a_yes();
void test_crash_reporter_two_step_upload();
void test_crash_reporter_two_step_incomplete_answer();
void test_crash_reporter_retries_only_what_can_pass();

TEST_CASE("[Modules][CrashReporter] multipart body") {
	test_crash_reporter_multipart();
}

TEST_CASE("[Modules][CrashReporter] state files and pending scan") {
	test_crash_reporter_state_and_scan();
	test_crash_reporter_keeps_the_newest();
}

TEST_CASE("[Modules][CrashReporter] tags, steps and custom data lose personal data") {
	test_crash_reporter_cleans_game_texts();
	test_crash_reporter_cleans_known_names();
}

TEST_CASE("[Modules][CrashReporter] the log file is written at once while reports are allowed") {
	test_crash_reporter_log_is_written();
}

TEST_CASE("[Modules][CrashReporter] metadata JSON") {
	test_crash_reporter_metadata_json();
}

TEST_CASE("[Modules][CrashReporter] shared app_id and build_id") {
	test_crash_reporter_shared_identity();
	test_crash_reporter_own_computer();
}

TEST_CASE("[Modules][CrashReporter] sidecar SHA-256 match") {
	test_crash_reporter_sidecar_sha256();
}

TEST_CASE("[Modules][CrashReporter] dump APIs") {
	test_crash_reporter_dump_apis();
}

TEST_CASE("[Modules][CrashReporter] crash time, and IDs only with the player's agreement") {
	test_crash_reporter_player_ids();
}

TEST_CASE("[Modules][CrashReporter] consent gating and per-category local cleanup") {
	test_crash_reporter_consent_and_cleanup();
}

TEST_CASE("[Modules][CrashReporter] a run that did not end in the normal way is told once, without a player") {
	test_crash_reporter_unclean_exits();
}

TEST_CASE("[Modules][CrashReporter] Android: the record of the last run always needs a yes") {
	test_crash_reporter_android_record_needs_a_yes();
}

TEST_CASE("[Modules][CrashReporter] Android: only a crash, a freeze and too little memory become a report") {
	test_crash_reporter_android_exit_kinds();
	test_crash_reporter_android_reports();
}

TEST_CASE("[Modules][CrashReporter] Android: a trace keeps the calls and nothing else") {
	test_crash_reporter_android_native_trace();
	test_crash_reporter_android_freeze_trace();
}

TEST_CASE("[Modules][CrashReporter] two-step upload sends the files to the offered addresses") {
	test_crash_reporter_two_step_upload();
}

TEST_CASE("[Modules][CrashReporter] an incomplete answer keeps the report") {
	test_crash_reporter_two_step_incomplete_answer();
}

TEST_CASE("[Modules][CrashReporter] only a failure that can pass is tried again") {
	test_crash_reporter_retries_only_what_can_pass();
}

TEST_CASE("[Modules][CrashReporter] the crash window gets the current language") {
	test_crash_reporter_window_language();
}
