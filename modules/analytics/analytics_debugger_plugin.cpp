/**************************************************************************/
/*  analytics_debugger_plugin.cpp                                         */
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

#ifdef TOOLS_ENABLED

#include "analytics_debugger_plugin.h"

#include "core/io/json.h"
#include "core/object/callable_mp.h"
#include "editor/themes/editor_scale.h"
#include "scene/gui/button.h"
#include "scene/gui/label.h"
#include "scene/gui/tab_container.h"
#include "scene/gui/tree.h"

static constexpr int MAX_TREE_ROWS = 100;

void AnalyticsDebuggerPanel::_bind_methods() {
	ADD_SIGNAL(MethodInfo("refresh_requested"));
	ADD_SIGNAL(MethodInfo("flush_requested"));
}

AnalyticsDebuggerPanel::AnalyticsDebuggerPanel() {
	set_name(TTR("Analytics"));
	set_v_size_flags(SIZE_EXPAND_FILL);
	set_h_size_flags(SIZE_EXPAND_FILL);

	HBoxContainer *toolbar = memnew(HBoxContainer);
	toolbar->add_theme_constant_override("separation", 8 * EDSCALE);
	add_child(toolbar);

	summary_label = memnew(Label);
	summary_label->set_h_size_flags(SIZE_EXPAND_FILL);
	summary_label->set_clip_text(true);
	summary_label->set_text(TTR("Waiting for running game analytics..."));
	toolbar->add_child(summary_label);

	refresh_button = memnew(Button);
	refresh_button->set_text(TTR("Refresh"));
	refresh_button->set_disabled(true);
	refresh_button->connect("pressed", callable_mp(this, &AnalyticsDebuggerPanel::_on_refresh_pressed));
	toolbar->add_child(refresh_button);

	flush_button = memnew(Button);
	flush_button->set_text(TTR("Flush Now"));
	flush_button->set_disabled(true);
	flush_button->connect("pressed", callable_mp(this, &AnalyticsDebuggerPanel::_on_flush_pressed));
	toolbar->add_child(flush_button);

	clear_button = memnew(Button);
	clear_button->set_text(TTR("Clear"));
	clear_button->connect("pressed", callable_mp(this, &AnalyticsDebuggerPanel::_on_clear_pressed));
	toolbar->add_child(clear_button);

	tabs = memnew(TabContainer);
	tabs->set_v_size_flags(SIZE_EXPAND_FILL);
	tabs->set_h_size_flags(SIZE_EXPAND_FILL);
	add_child(tabs);

	// Tab 1: Live Queue
	queue_tree = memnew(Tree);
	queue_tree->set_name(TTR("Queue (0)"));
	queue_tree->set_columns(4);
	queue_tree->set_column_titles_visible(true);
	queue_tree->set_hide_root(true);
	queue_tree->set_column_title(0, TTR("Event"));
	queue_tree->set_column_title(1, TTR("Time"));
	queue_tree->set_column_title(2, TTR("Event ID"));
	queue_tree->set_column_title(3, TTR("Fields"));
	queue_tree->set_column_expand(0, false);
	queue_tree->set_column_custom_minimum_width(0, 160 * EDSCALE);
	queue_tree->set_column_expand(1, false);
	queue_tree->set_column_custom_minimum_width(1, 160 * EDSCALE);
	queue_tree->set_column_expand(2, false);
	queue_tree->set_column_custom_minimum_width(2, 130 * EDSCALE);
	queue_tree->set_column_expand(3, true);
	queue_tree->create_item();
	tabs->add_child(queue_tree);

	// Tab 2: Last Server Answers
	answers_tree = memnew(Tree);
	answers_tree->set_name(TTR("Server Answers (0)"));
	answers_tree->set_columns(5);
	answers_tree->set_column_titles_visible(true);
	answers_tree->set_hide_root(true);
	answers_tree->set_column_title(0, TTR("Time"));
	answers_tree->set_column_title(1, TTR("HTTP"));
	answers_tree->set_column_title(2, TTR("Accepted"));
	answers_tree->set_column_title(3, TTR("Rejected"));
	answers_tree->set_column_title(4, TTR("Response"));
	answers_tree->set_column_expand(0, false);
	answers_tree->set_column_custom_minimum_width(0, 160 * EDSCALE);
	answers_tree->set_column_expand(1, false);
	answers_tree->set_column_custom_minimum_width(1, 70 * EDSCALE);
	answers_tree->set_column_expand(2, false);
	answers_tree->set_column_custom_minimum_width(2, 80 * EDSCALE);
	answers_tree->set_column_expand(3, false);
	answers_tree->set_column_custom_minimum_width(3, 80 * EDSCALE);
	answers_tree->set_column_expand(4, true);
	answers_tree->create_item();
	tabs->add_child(answers_tree);

	// Tab 3: Refused Events
	refused_tree = memnew(Tree);
	refused_tree->set_name(TTR("Refused Events (0)"));
	refused_tree->set_columns(3);
	refused_tree->set_column_titles_visible(true);
	refused_tree->set_hide_root(true);
	refused_tree->set_column_title(0, TTR("Time"));
	refused_tree->set_column_title(1, TTR("Event"));
	refused_tree->set_column_title(2, TTR("Reason / Fix"));
	refused_tree->set_column_expand(0, false);
	refused_tree->set_column_custom_minimum_width(0, 160 * EDSCALE);
	refused_tree->set_column_expand(1, false);
	refused_tree->set_column_custom_minimum_width(1, 160 * EDSCALE);
	refused_tree->set_column_expand(2, true);
	refused_tree->create_item();
	tabs->add_child(refused_tree);
}

void AnalyticsDebuggerPanel::_update_header() {
	const String app_disp = app_id.is_empty() ? TTR("<missing app_id>") : app_id;
	const String sid_disp = session_id.length() > 8 ? session_id.left(8) + "..." : session_id;
	summary_label->set_text(vformat(TTR("Queue: %d | Enabled: %s | Consent: %s | State: %s | App: %s | Build: %s | Session: %s"),
			queue_count,
			analytics_enabled ? TTR("yes") : TTR("no"),
			consent_state.is_empty() ? String("unset") : consent_state,
			delivery_state.is_empty() ? String("idle") : delivery_state,
			app_disp,
			build_id,
			sid_disp));
	tabs->set_tab_title(0, vformat(TTR("Queue (%d)"), queue_count));
	tabs->set_tab_title(1, vformat(TTR("Server Answers (%d)"), answer_count));
	tabs->set_tab_title(2, vformat(TTR("Refused Events (%d)"), refused_count));
}

void AnalyticsDebuggerPanel::_on_refresh_pressed() {
	emit_signal(SNAME("refresh_requested"));
}

void AnalyticsDebuggerPanel::_on_flush_pressed() {
	emit_signal(SNAME("flush_requested"));
}

void AnalyticsDebuggerPanel::_on_clear_pressed() {
	clear_history();
}

void AnalyticsDebuggerPanel::on_session_started() {
	refresh_button->set_disabled(false);
	flush_button->set_disabled(false);
	clear_history();
	emit_signal(SNAME("refresh_requested"));
}

void AnalyticsDebuggerPanel::on_session_stopped() {
	refresh_button->set_disabled(true);
	flush_button->set_disabled(true);
}

void AnalyticsDebuggerPanel::clear_history() {
	queue_count = 0;
	answer_count = 0;
	refused_count = 0;
	queue_tree->clear();
	queue_tree->create_item();
	answers_tree->clear();
	answers_tree->create_item();
	refused_tree->clear();
	refused_tree->create_item();
	_update_header();
}

void AnalyticsDebuggerPanel::update_queue_snapshot(int p_queue_size, bool p_enabled, const String &p_consent, const String &p_app_id, const String &p_build_id, const String &p_session_id, const String &p_state, const Array &p_preview) {
	queue_count = p_queue_size;
	analytics_enabled = p_enabled;
	consent_state = p_consent;
	app_id = p_app_id;
	build_id = p_build_id;
	session_id = p_session_id;
	delivery_state = p_state;

	queue_tree->clear();
	TreeItem *root = queue_tree->create_item();
	for (int i = 0; i < p_preview.size(); i++) {
		if (p_preview[i].get_type() != Variant::DICTIONARY) {
			continue;
		}
		const Dictionary ev = p_preview[i];
		TreeItem *item = queue_tree->create_item(root);
		item->set_text(0, String(ev.get("event", String())));
		item->set_text(1, String(ev.get("timestamp", String())));
		const String eid = String(ev.get("event_id", String()));
		item->set_text(2, eid.length() > 12 ? eid.left(12) + "..." : eid);
		const Dictionary props = ev.get("properties", Dictionary());
		item->set_text(3, JSON::stringify(props, "", false).left(240));
	}
	_update_header();
}

void AnalyticsDebuggerPanel::add_server_answer(const String &p_timestamp, int p_http_code, int p_accepted, int p_rejected, int p_error_code, const String &p_message) {
	TreeItem *root = answers_tree->get_root();
	if (!root) {
		root = answers_tree->create_item();
	}
	TreeItem *item = answers_tree->create_item(root, 0);
	item->set_text(0, p_timestamp);
	item->set_text(1, p_http_code > 0 ? itos(p_http_code) : String("ERR"));
	item->set_text(2, itos(p_accepted));
	item->set_text(3, itos(p_rejected));
	const String detail = p_error_code > 0 ? vformat("[%d] %s", p_error_code, p_message) : p_message;
	item->set_text(4, detail);
	if (p_http_code != 202 && p_http_code != 200) {
		item->set_custom_color(1, Color(1.0, 0.45, 0.45));
		item->set_custom_color(4, Color(1.0, 0.55, 0.55));
	} else if (p_rejected > 0) {
		item->set_custom_color(3, Color(1.0, 0.8, 0.35));
	}
	answer_count++;
	while (root->get_child_count() > MAX_TREE_ROWS) {
		TreeItem *last = root->get_child(root->get_child_count() - 1);
		root->remove_child(last);
		memdelete(last);
	}
	_update_header();
}

void AnalyticsDebuggerPanel::add_refused_event(const String &p_timestamp, const String &p_event_name, const String &p_reason) {
	TreeItem *root = refused_tree->get_root();
	if (!root) {
		root = refused_tree->create_item();
	}
	TreeItem *item = refused_tree->create_item(root, 0);
	item->set_text(0, p_timestamp);
	item->set_text(1, p_event_name.is_empty() ? String("<empty>") : p_event_name);
	item->set_text(2, p_reason);
	item->set_custom_color(1, Color(1.0, 0.78, 0.32));
	item->set_custom_color(2, Color(1.0, 0.55, 0.45));
	refused_count++;
	while (root->get_child_count() > MAX_TREE_ROWS) {
		TreeItem *last = root->get_child(root->get_child_count() - 1);
		root->remove_child(last);
		memdelete(last);
	}
	_update_header();
}

bool AnalyticsEditorDebuggerPlugin::has_capture(const String &p_capture) const {
	return p_capture == "analytics";
}

void AnalyticsEditorDebuggerPlugin::_request_refresh(int p_session_id) {
	Ref<EditorDebuggerSession> session = get_session(p_session_id);
	if (session.is_valid() && session->is_active()) {
		session->send_message("analytics:refresh", Array());
	}
}

void AnalyticsEditorDebuggerPlugin::_request_flush(int p_session_id) {
	Ref<EditorDebuggerSession> session = get_session(p_session_id);
	if (session.is_valid() && session->is_active()) {
		session->send_message("analytics:flush", Array());
	}
}

bool AnalyticsEditorDebuggerPlugin::capture(const String &p_message, const Array &p_data, int p_session_id) {
	if (!panels.has(p_session_id)) {
		return false;
	}
	AnalyticsDebuggerPanel *panel = panels[p_session_id];
	if (!panel) {
		return false;
	}
	if (p_message == "analytics:queue" && p_data.size() >= 8) {
		panel->update_queue_snapshot(
				int(p_data[0]),
				bool(p_data[1]),
				String(p_data[2]),
				String(p_data[3]),
				String(p_data[4]),
				String(p_data[5]),
				String(p_data[6]),
				Array(p_data[7]));
		return true;
	}
	if (p_message == "analytics:answer" && p_data.size() >= 6) {
		panel->add_server_answer(
				String(p_data[0]),
				int(p_data[1]),
				int(p_data[2]),
				int(p_data[3]),
				int(p_data[4]),
				String(p_data[5]));
		return true;
	}
	if (p_message == "analytics:refused" && p_data.size() >= 3) {
		panel->add_refused_event(
				String(p_data[0]),
				String(p_data[1]),
				String(p_data[2]));
		return true;
	}
	return false;
}

void AnalyticsEditorDebuggerPlugin::setup_session(int p_session_id) {
	Ref<EditorDebuggerSession> session = get_session(p_session_id);
	ERR_FAIL_COND(session.is_null());
	AnalyticsDebuggerPanel *panel = memnew(AnalyticsDebuggerPanel);
	panel->connect(SNAME("refresh_requested"), callable_mp(this, &AnalyticsEditorDebuggerPlugin::_request_refresh).bind(p_session_id));
	panel->connect(SNAME("flush_requested"), callable_mp(this, &AnalyticsEditorDebuggerPlugin::_request_flush).bind(p_session_id));
	session->connect(SNAME("started"), callable_mp(panel, &AnalyticsDebuggerPanel::on_session_started));
	session->connect(SNAME("stopped"), callable_mp(panel, &AnalyticsDebuggerPanel::on_session_stopped));
	session->add_session_tab(panel);
	panels[p_session_id] = panel;
}

#endif
