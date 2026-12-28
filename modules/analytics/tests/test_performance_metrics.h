/**************************************************************************/
/*  test_performance_metrics.h                                            */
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

void test_performance_statistics();
void test_performance_names();
void test_performance_windows();
void test_performance_filter();
void test_performance_headless();
void test_performance_consent();
void test_performance_session();
void test_performance_session_without_context();
void test_performance_reset_install_id();
void test_performance_delete_held_file();
void test_performance_delete_my_data();
void test_performance_refused();
void test_performance_cost();
void test_performance_custom();
void test_performance_write();
void test_performance_busy_workers();

TEST_CASE("[Modules][Analytics] performance buckets, frame gate and hourly limit") {
	test_performance_statistics();
}

TEST_CASE("[Modules][Analytics] performance GPU families and endpoint") {
	test_performance_names();
}

TEST_CASE("[SceneTree][Modules][Analytics] performance windows close on time, scene change and background") {
	test_performance_windows();
}

TEST_CASE("[SceneTree][Modules][Analytics] performance filter edits and drops windows") {
	test_performance_filter();
}

TEST_CASE("[Modules][Analytics] performance on a headless server has no rendering") {
	test_performance_headless();
}

TEST_CASE("[SceneTree][Modules][Analytics] performance leaves no file and no request without consent") {
	test_performance_consent();
}

TEST_CASE("[SceneTree][Modules][Analytics] performance windows keep the session they were measured in") {
	test_performance_session();
}

TEST_CASE("[SceneTree][Modules][Analytics] performance names an agreed play session without crash context") {
	test_performance_session_without_context();
}

TEST_CASE("[SceneTree][Modules][Analytics] performance keeps nothing unsent after reset_install_id") {
	test_performance_reset_install_id();
}

TEST_CASE("[SceneTree][Modules][Analytics] performance keeps nothing unsent after delete_my_data") {
	test_performance_delete_my_data();
}

TEST_CASE("[SceneTree][Modules][Analytics] performance sends nothing from a file that could not be deleted") {
	test_performance_delete_held_file();
}

TEST_CASE("[SceneTree][Modules][Analytics] performance stops for this run when the service refuses it") {
	test_performance_refused();
}

TEST_CASE("[SceneTree][Modules][Analytics] performance stays within its time and data limits") {
	test_performance_cost();
}

TEST_CASE("[SceneTree][Modules][Analytics] performance metrics of the game itself") {
	test_performance_custom();
}

TEST_CASE("[SceneTree][Modules][Analytics] performance windows are written beside the game and none is lost") {
	test_performance_write();
}

TEST_CASE("[SceneTree][Modules][Analytics] performance never waits for the tasks of the game") {
	test_performance_busy_workers();
}
