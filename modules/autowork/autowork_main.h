/**************************************************************************/
/*  autowork_main.h                                                       */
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

#include "autowork_collector.h"
#include "autowork_doubler.h"
#include "autowork_logger.h"
#include "autowork_spy.h"
#include "autowork_stubber.h"
#include "autowork_test.h"

#include "core/error/error_macros.h"
#include "core/string/ustring.h"
#include "core/templates/list.h"
#include "scene/main/node.h"
#include "scene/main/scene_tree.h"

class SceneTree;

class Autowork : public Node {
	GDCLASS(Autowork, Node);

	AutoworkTest *_get_test_instance(Dictionary script_info);
	void _on_test_over();
	void _restore_editor_scripting_if_needed();
	void _install_error_handler();
	void _remove_error_handler();
	static void _on_script_error(void *p_userdata, const char *p_function, const char *p_file, int p_line, const char *p_error, const char *p_explanation, bool p_editor_notify, ErrorHandlerType p_type);
	static String _value_after_equals(const String &p_arg);

	ErrorHandlerList error_handler;
	bool error_handler_installed = false;

#ifdef TOOLS_ENABLED
	bool restore_editor_scripting = false;
#endif
	bool finished = false;
	mutable bool aborted = false;
	bool yield_frames = false;
	mutable uint64_t abort_after_usec = 0;
	Ref<RefCounted> runner_script;
	String json_output_path;
	String xml_output_path;
	String resolved_junit_path;
	String resolved_json_path;
	String resolved_pre_run_path;
	String resolved_post_run_path;
	bool junit_xml_timestamp = false;
	bool errors_do_not_cause_failure = false;
	double paint_after = 0.0;
	String background_color = "262626ff";

protected:
	static void _bind_methods();

	Ref<AutoworkCollector> collector;
	Ref<AutoworkLogger> logger;
	Ref<AutoworkDoubler> doubler;
	Ref<AutoworkSpy> spy;
	Ref<AutoworkStubber> stubber;

public:
	Autowork();
	~Autowork();

	void add_directory(const String &p_path, const String &p_prefix = "", const String &p_suffix = "");
	void add_script(const String &p_path);
	void set_test(const String &p_test_name);
	void set_yield_frames(bool p_yield) { yield_frames = p_yield; }
	void set_abort_after_usec(uint64_t p_usec) { abort_after_usec = p_usec; }
	void run_tests();
	void abort();
	void maybe_place_runtime_ui();

	static bool has_unit_runner_flags(const List<String> &p_args);
	static bool has_unit_runner_cli_flags();
	static void start_from_cli(SceneTree *p_tree);
	void set_json_output_path(const String &p_path) { json_output_path = p_path; }
	void set_xml_output_path(const String &p_path) { xml_output_path = p_path; }
	void set_pre_run_script(const String &p_path) { resolved_pre_run_path = p_path; }
	void set_post_run_script(const String &p_path) { resolved_post_run_path = p_path; }
	void set_junit_xml_timestamp(bool p_enabled) { junit_xml_timestamp = p_enabled; }
	void set_errors_do_not_cause_failure(bool p_enabled) { errors_do_not_cause_failure = p_enabled; }
	bool get_errors_do_not_cause_failure() const { return errors_do_not_cause_failure; }
	void set_paint_after(double p_seconds) { paint_after = p_seconds; }
	double get_paint_after() const { return paint_after; }
	void set_background_color(const String &p_html) { background_color = p_html; }
	String get_background_color() const { return background_color; }
	int get_orphan_count() { return logger.is_valid() ? logger->get_orphans() : 0; }
	int get_skipped_count() { return logger.is_valid() ? logger->get_skipped() : 0; }
	bool is_finished() const { return finished; }
	bool is_aborted() const;

	int get_test_count() { return logger.is_valid() ? logger->get_test_count() : 0; }
	int get_assert_count() { return logger.is_valid() ? (logger->get_passes() + logger->get_fails()) : 0; }
	int get_pass_count() { return logger.is_valid() ? logger->get_passes() : 0; }
	int get_fail_count() { return logger.is_valid() ? logger->get_fails() : 0; }
	int get_pending_count() { return logger.is_valid() ? logger->get_pending() : 0; }
	int get_test_script_count() { return collector.is_valid() ? collector->get_scripts().size() : 0; }

	Ref<AutoworkCollector> get_test_collector() const { return collector; }
	Ref<AutoworkLogger> get_logger() const { return logger; }
	Ref<AutoworkDoubler> get_doubler() const { return doubler; }
	Ref<AutoworkSpy> get_spy() const { return spy; }
	Ref<AutoworkStubber> get_stubber() const { return stubber; }
};
