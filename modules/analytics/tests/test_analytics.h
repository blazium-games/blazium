/**************************************************************************/
/*  test_analytics.h                                                      */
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

void test_analytics_queue_roundtrip();
void test_analytics_queue_delivery();

TEST_CASE("[Modules][Analytics] bounded queue and batch acknowledgments") {
	test_analytics_queue_delivery();
}
void test_analytics_consent_and_identity();
void test_analytics_anonymous_omits_device_uid();
void test_analytics_identified_install_privacy();
void test_analytics_payload_shape();
void test_analytics_shared_identity();
void test_analytics_four_choices_persist_across_restart();
void test_analytics_zero_network_and_files_when_declined();
void test_analytics_restricted_session_blocks_all();
void test_analytics_field_inventory_allowlist();
void test_telemetry_consent_dialog();
void test_telemetry_consent_dialog_layout();
void test_analytics_typed_events_and_contract();
void test_analytics_global_fields_and_user_properties_precedence();
void test_analytics_app_id_no_project_name_fallback();
void test_analytics_reset_install_id_preserves_session_end();
void test_analytics_pause_resume_and_unclean_recovery();
void test_analytics_tiered_queue_eviction();
void test_analytics_http_403_429_and_refused_events();
void test_analytics_play_session_needs_the_new_text();
void test_analytics_performance_session();
void test_analytics_endpoint_address();
void test_analytics_clock_changes();
#ifdef TOOLS_ENABLED
void test_analytics_editor_export();
void test_analytics_endpoint_warning();
void test_analytics_template_modules();
void test_analytics_debugger_panel();
#endif

TEST_CASE("[Modules][Analytics] queue JSONL roundtrip") {
	test_analytics_queue_roundtrip();
}

TEST_CASE("[Modules][Analytics] address of an own server") {
	test_analytics_endpoint_address();
}

TEST_CASE("[Modules][Analytics] a changed clock keeps waiting events") {
	test_analytics_clock_changes();
}

TEST_CASE("[Modules][Analytics] consent gates queue") {
	test_analytics_consent_and_identity();
}

TEST_CASE("[Modules][Analytics] anonymous omits device_uid") {
	test_analytics_anonymous_omits_device_uid();
}

TEST_CASE("[Modules][Analytics] install privacy, consent and reset") {
	test_analytics_identified_install_privacy();
}

TEST_CASE("[Modules][Analytics] payload identity envelope") {
	test_analytics_payload_shape();
}

TEST_CASE("[Modules][Analytics] shared app_id and build_id") {
	test_analytics_shared_identity();
}

TEST_CASE("[Modules][Analytics] four telemetry choices persist across restart") {
	test_analytics_four_choices_persist_across_restart();
}

TEST_CASE("[Modules][Analytics] zero network traffic and zero queue files when declined") {
	test_analytics_zero_network_and_files_when_declined();
}

TEST_CASE("[Modules][Analytics] restricted school or child session blocks all telemetry") {
	test_analytics_restricted_session_blocks_all();
}

TEST_CASE("[Modules][Analytics] payload keys match documented field inventory") {
	test_analytics_field_inventory_allowlist();
}

TEST_CASE("[SceneTree][Modules][Analytics] TelemetryConsentDialog saves and reloads four choices") {
	test_telemetry_consent_dialog();
}

TEST_CASE("[SceneTree][Modules][Analytics] TelemetryConsentDialog keeps its buttons in reach in low windows") {
	test_telemetry_consent_dialog_layout();
}

TEST_CASE("[Modules][Analytics] typed events match unified contract and local validation") {
	test_analytics_typed_events_and_contract();
}

TEST_CASE("[Modules][Analytics] global fields and merged user properties never overwrite event fields") {
	test_analytics_global_fields_and_user_properties_precedence();
}

TEST_CASE("[Modules][Analytics] missing app_id never falls back to project name and analytics app_id wins with warning") {
	test_analytics_app_id_no_project_name_fallback();
}

TEST_CASE("[Modules][Analytics] reset_install_id preserves session_end on shutdown") {
	test_analytics_reset_install_id_preserves_session_end();
}

TEST_CASE("[Modules][Analytics] pause/resume session split and unclean exit recovery") {
	test_analytics_pause_resume_and_unclean_recovery();
}

TEST_CASE("[Modules][Analytics] queue tiered eviction drops free events before sessions and purchases") {
	test_analytics_tiered_queue_eviction();
}

TEST_CASE("[Modules][Analytics] HTTP 202 partial rejections, 403 retry halt, 429 Retry-After, and delete_my_data") {
	test_analytics_http_403_429_and_refused_events();
}

TEST_CASE("[Modules][Analytics] a play session is recorded only after a yes to the text that names it") {
	test_analytics_play_session_needs_the_new_text();
}

TEST_CASE("[Modules][Analytics] performance data has the play session only after a yes to the text that names it") {
	test_analytics_performance_session();
}

#ifdef TOOLS_ENABLED
TEST_CASE("[Modules][Analytics] registered game manifest, crash reporter bundling, test report inputs, and export failure status") {
	test_analytics_editor_export();
}

TEST_CASE("[Modules][Analytics] export finds crash reports in the templates for macOS, Android and iOS") {
	test_analytics_template_modules();
}

TEST_CASE("[Modules][Analytics] export warns when analytics is on without an address") {
	test_analytics_endpoint_warning();
}

TEST_CASE("[SceneTree][Modules][Analytics] editor Analytics debugger panel updates live queue, answers, and refusals") {
	test_analytics_debugger_panel();
}
#endif
