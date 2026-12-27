/**************************************************************************/
/*  test_justamcp_analytics_tools.h                                       */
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

#if defined(TESTS_ENABLED) && defined(TOOLS_ENABLED)

#include "tests/test_macros.h"

void test_justamcp_analytics_tools_registration_and_readonly();
void test_justamcp_analytics_status_and_configure_undo();
void test_justamcp_analytics_find_events_catches_typos_locally();
void test_justamcp_analytics_watch_reads_local_queue_before_send();
void test_justamcp_analytics_watch_default_reads_game_queue();
void test_justamcp_analytics_watch_cursor_survives_flush();
void test_justamcp_analytics_find_events_receivers_and_folders();
void test_justamcp_analytics_find_events_limits_and_links();
void test_justamcp_analytics_configure_confirm_and_save_error();
void test_justamcp_analytics_configure_performance();
void test_justamcp_analytics_status_checks_templates();

TEST_CASE("[Modules][JustAMCP] analytics tools registration and readonly flags") {
	test_justamcp_analytics_tools_registration_and_readonly();
}

TEST_CASE("[Modules][JustAMCP] analytics_status and analytics_configure with undo") {
	test_justamcp_analytics_status_and_configure_undo();
}

TEST_CASE("[Modules][JustAMCP] analytics_find_events detects misspelled events locally") {
	test_justamcp_analytics_find_events_catches_typos_locally();
}

TEST_CASE("[Modules][JustAMCP] analytics_watch reads recorded events locally before send") {
	test_justamcp_analytics_watch_reads_local_queue_before_send();
}

TEST_CASE("[Modules][JustAMCP] analytics_watch and analytics_status read the game queue by default") {
	test_justamcp_analytics_watch_default_reads_game_queue();
}

TEST_CASE("[Modules][JustAMCP] analytics_watch continues after the queue was sent") {
	test_justamcp_analytics_watch_cursor_survives_flush();
}

TEST_CASE("[Modules][JustAMCP] analytics_find_events covers BlaziumGames calls and lists skipped folders") {
	test_justamcp_analytics_find_events_receivers_and_folders();
}

TEST_CASE("[Modules][JustAMCP] analytics_find_events stops at limits and does not follow links") {
	test_justamcp_analytics_find_events_limits_and_links();
}

TEST_CASE("[Modules][JustAMCP] analytics_configure asks before weaker protection and reports a failed save") {
	test_justamcp_analytics_configure_confirm_and_save_error();
}

TEST_CASE("[Modules][JustAMCP] analytics_configure sets the performance options and asks first") {
	test_justamcp_analytics_configure_performance();
}

TEST_CASE("[Modules][JustAMCP] analytics_status looks into the export template of each preset") {
	test_justamcp_analytics_status_checks_templates();
}

#endif
