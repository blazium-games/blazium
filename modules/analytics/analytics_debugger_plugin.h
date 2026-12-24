/**************************************************************************/
/*  analytics_debugger_plugin.h                                           */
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

#include "core/object/script_language.h"
#include "core/templates/hash_map.h"
#include "editor/debugger/editor_debugger_plugin.h"
#include "scene/gui/box_container.h"

class Button;
class Label;
class TabContainer;
class Tree;

class AnalyticsDebuggerPanel : public VBoxContainer {
	GDCLASS(AnalyticsDebuggerPanel, VBoxContainer);

	Label *summary_label = nullptr;
	Button *refresh_button = nullptr;
	Button *flush_button = nullptr;
	Button *clear_button = nullptr;
	TabContainer *tabs = nullptr;
	Tree *queue_tree = nullptr;
	Tree *answers_tree = nullptr;
	Tree *refused_tree = nullptr;

	int queue_count = 0;
	int answer_count = 0;
	int refused_count = 0;
	bool analytics_enabled = false;
	String consent_state;
	String app_id;
	String build_id;
	String session_id;
	String delivery_state;

	void _update_header();
	void _on_refresh_pressed();
	void _on_flush_pressed();
	void _on_clear_pressed();

protected:
	static void _bind_methods();

public:
	void on_session_started();
	void on_session_stopped();
	void update_queue_snapshot(int p_queue_size, bool p_enabled, const String &p_consent, const String &p_app_id, const String &p_build_id, const String &p_session_id, const String &p_state, const Array &p_preview);
	void add_server_answer(const String &p_timestamp, int p_http_code, int p_accepted, int p_rejected, int p_error_code, const String &p_message);
	void add_refused_event(const String &p_timestamp, const String &p_event_name, const String &p_reason);
	void clear_history();

	int get_queued_row_count() const { return queue_count; }
	int get_answer_row_count() const { return answer_count; }
	int get_refused_row_count() const { return refused_count; }

	AnalyticsDebuggerPanel();
};

class AnalyticsEditorDebuggerPlugin : public EditorDebuggerPlugin {
	GDCLASS(AnalyticsEditorDebuggerPlugin, EditorDebuggerPlugin);

	HashMap<int, AnalyticsDebuggerPanel *> panels;

	void _request_refresh(int p_session_id);
	void _request_flush(int p_session_id);

public:
	virtual bool has_capture(const String &p_capture) const override;
	virtual bool capture(const String &p_message, const Array &p_data, int p_session_id) override;
	virtual void setup_session(int p_session_id) override;
};

#endif
