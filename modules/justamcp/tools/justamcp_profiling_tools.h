/**************************************************************************/
/*  justamcp_profiling_tools.h                                            */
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

#include "core/object/class_db.h"
#include "core/object/object.h"
#include "editor/plugins/editor_plugin.h"
#include "scene/main/node.h"

class JustAMCPProfilingTools : public Object {
	GDCLASS(JustAMCPProfilingTools, Object);

private:
	EditorPlugin *editor_plugin = nullptr;

	Dictionary _get_performance_monitors(const Dictionary &p_params);
	Dictionary _get_editor_performance(const Dictionary &p_params);
	Dictionary _detect_bottlenecks(const Dictionary &p_params);
	Dictionary _monitor_thresholds(const Dictionary &p_params);

	Dictionary _crash_list_local(const Dictionary &p_params);
	Dictionary _crash_read_local(const Dictionary &p_params);
	Dictionary _telemetry_status(const Dictionary &p_params);
	Dictionary _runtime_perf_capture(const Dictionary &p_params);
	Dictionary _runtime_perf_compare(const Dictionary &p_params);
	Dictionary _profiler_capture(const Dictionary &p_params);

protected:
	static void _bind_methods();

public:
	static bool is_game_running();
	static bool send_game_command(const String &p_command, const Dictionary &p_params, int p_timeout_ms, Dictionary &r_reply, String &r_error, bool *r_disconnected = nullptr);
	static String resolve_crash_directory(const String &p_source);
	static String redact_local_text(const String &p_text);

	void set_editor_plugin(EditorPlugin *p_plugin) { editor_plugin = p_plugin; }
	Dictionary execute_tool(const String &p_tool_name, const Dictionary &p_args);

#ifdef TESTS_ENABLED
	typedef bool (*GameRunningFn)(void *p_userdata);
	typedef bool (*GameCommandTransportFn)(const String &p_command, const Dictionary &p_params, int p_timeout_ms, Dictionary &r_reply, String &r_error, bool *r_disconnected, void *p_userdata);
	typedef Dictionary (*PerfProgressFn)(const String &p_capture_id, void *p_userdata);

	static void test_set_game_transport(GameRunningFn p_running_fn, GameCommandTransportFn p_cmd_fn, PerfProgressFn p_progress_fn, void *p_userdata);
	static void test_set_crash_dirs(const String &p_project_dir, const String &p_editor_dir);
	static void test_clear_overrides();
	static void test_clear_capture_history();
#endif

	JustAMCPProfilingTools();
	~JustAMCPProfilingTools();
};
