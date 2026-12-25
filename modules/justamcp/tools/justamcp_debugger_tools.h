/**************************************************************************/
/*  justamcp_debugger_tools.h                                             */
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

#include "core/object/object.h"
#include "core/os/mutex.h"
#include "core/string/ustring.h"
#include "core/templates/hash_map.h"
#include "core/templates/hash_set.h"
#include "core/variant/array.h"
#include "core/variant/dictionary.h"
#include "editor/debugger/editor_debugger_plugin.h"

class JustAMCPEditorPlugin;
class ScriptEditorDebugger;

class JustAMCPDebuggerBridge : public EditorDebuggerPlugin {
	GDCLASS(JustAMCPDebuggerBridge, EditorDebuggerPlugin);

public:
	struct SessionRecord {
		int id = 0;
		bool active = false;
		bool breaked = false;
		bool can_debug = false;
		String break_reason;
		Array captured_evals;
		Array captured_errors;
	};

private:
	static Ref<JustAMCPDebuggerBridge> shared_bridge;
	static bool shared_registered;

	mutable Mutex bridge_mutex;
	HashMap<int, SessionRecord> session_records;
	HashMap<int64_t, Dictionary> pending_replies;
	HashMap<String, Dictionary> perf_progress_by_id;
	int64_t next_request_id = 1;

	void _on_session_started(int p_id);
	void _on_session_stopped(int p_id);
	void _on_session_breaked(bool p_can_debug, int p_id);
	void _on_session_continued(int p_id);

protected:
	static void _bind_methods();

public:
	static Ref<JustAMCPDebuggerBridge> get_shared();
	static bool ensure_shared_registered();
	static void shutdown_shared();
	static ScriptEditorDebugger *find_active_debugger(int *r_session_id = nullptr);
	static bool has_active_game_session();
	static bool send_game_command(const String &p_command, const Dictionary &p_params, int p_timeout_ms, Dictionary &r_reply, String &r_error, bool *r_disconnected = nullptr);
	static Dictionary get_last_perf_progress(const String &p_capture_id);
	static void clear_perf_progress(const String &p_capture_id);
	static bool pump_debugger_once(int p_sleep_usec = 5000);

	virtual void setup_session(int p_idx) override;
	virtual bool has_capture(const String &p_capture) const override;
	virtual bool capture(const String &p_message, const Array &p_data, int p_session) override;

	Dictionary get_session_record(int p_id) const;
	Array list_session_records() const;
	void clear_records();
};

class JustAMCPDebuggerTools : public Object {
	GDCLASS(JustAMCPDebuggerTools, Object);

private:
	JustAMCPEditorPlugin *editor_plugin = nullptr;
	Ref<JustAMCPDebuggerBridge> debugger_bridge;
	int selected_session_id = 0;
	bool bridge_registered = false;

	// Local fallback breakpoint tracking when EditorDebuggerNode is not instantiated (e.g. headless unit tests).
	HashMap<String, HashSet<int>> local_breakpoints;

	ScriptEditorDebugger *_resolve_debugger(int p_session_override, int &r_resolved_id) const;
	void _ensure_bridge_registered();

protected:
	static void _bind_methods();

public:
	void set_editor_plugin(JustAMCPEditorPlugin *p_plugin);
	void cleanup();

	static String compute_game_status();

	Dictionary debug_run(const Dictionary &p_args);
	Dictionary debug_stop(const Dictionary &p_args);
	Dictionary debug_status(const Dictionary &p_args);
	Dictionary debug_session_list(const Dictionary &p_args);
	Dictionary debug_session_current(const Dictionary &p_args);
	Dictionary debug_session_select(const Dictionary &p_args);
	Dictionary debug_breakpoint_list(const Dictionary &p_args);
	Dictionary debug_breakpoint_set(const Dictionary &p_args);
	Dictionary debug_breakpoint_clear(const Dictionary &p_args);
	Dictionary debug_pause(const Dictionary &p_args);
	Dictionary debug_resume(const Dictionary &p_args);
	Dictionary debug_step(const Dictionary &p_args);
	Dictionary debug_step_into(const Dictionary &p_args);
	Dictionary debug_step_out(const Dictionary &p_args);
	Dictionary debug_stack(const Dictionary &p_args);
	Dictionary debug_frame_vars(const Dictionary &p_args);
	Dictionary debug_eval(const Dictionary &p_args);
	Dictionary debug_errors(const Dictionary &p_args);

	Dictionary execute_tool(const String &p_tool_name, const Dictionary &p_args);

	JustAMCPDebuggerTools();
	~JustAMCPDebuggerTools();
};

#endif
