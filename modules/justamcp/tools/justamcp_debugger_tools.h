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
	HashMap<int, SessionRecord> session_records;

	void _on_session_started(int p_id);
	void _on_session_stopped(int p_id);
	void _on_session_breaked(bool p_can_debug, int p_id);
	void _on_session_continued(int p_id);

protected:
	static void _bind_methods();

public:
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
