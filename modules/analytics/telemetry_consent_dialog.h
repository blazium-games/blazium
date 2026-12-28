/**************************************************************************/
/*  telemetry_consent_dialog.h                                            */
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

#include "scene/gui/control.h"

class Button;
class CheckButton;
class ColorRect;
class HFlowContainer;
class Label;
class LinkButton;
class MarginContainer;
class PanelContainer;
class ScrollContainer;
class VBoxContainer;

class TelemetryConsentDialog : public Control {
	GDCLASS(TelemetryConsentDialog, Control);

private:
	String title_text = "Diagnostic & Usage Data";
	String intro_text = "Choose what optional data this game may send to help improve stability and performance. You can change these choices anytime in Settings.";
	String privacy_policy_url;
	bool allow_cancel = false;
	int max_panel_width = 560;
	bool detached = false; // From a parent without a size, such as a Node2D.
	bool follows_view = false;

	ColorRect *backdrop = nullptr;
	PanelContainer *panel = nullptr;
	MarginContainer *panel_margin = nullptr;
	ScrollContainer *window_scroll = nullptr;
	VBoxContainer *content = nullptr;
	ScrollContainer *scroll = nullptr;
	Label *title_label = nullptr;
	Label *intro_label = nullptr;
	Label *restricted_label = nullptr;
	CheckButton *crashes_toggle = nullptr;
	Label *crashes_desc = nullptr;
	CheckButton *errors_toggle = nullptr;
	Label *errors_desc = nullptr;
	CheckButton *performance_toggle = nullptr;
	Label *performance_desc = nullptr;
	CheckButton *usage_toggle = nullptr;
	Label *usage_desc = nullptr;
	LinkButton *privacy_link = nullptr;
	HFlowContainer *actions_row = nullptr;
	Button *decline_all_button = nullptr;
	Button *save_button = nullptr;
	Button *accept_all_button = nullptr;
	Button *cancel_button = nullptr;

	void _build_ui();
	void _update_texts();
	void _update_layout();
	void _cover_view();
	void _update_focus_chain();
	void _sync_from_saved();
	void _on_privacy_link_pressed();
	void _on_decline_all_pressed();
	void _on_save_pressed();
	void _on_accept_all_pressed();
	void _on_cancel_pressed();

protected:
	void _notification(int p_what);
	virtual void unhandled_input(const Ref<InputEvent> &p_event) override;
	static void _bind_methods();

public:
	void set_title_text(const String &p_text);
	String get_title_text() const;

	void set_intro_text(const String &p_text);
	String get_intro_text() const;

	void set_privacy_policy_url(const String &p_url);
	String get_privacy_policy_url() const;

	void set_allow_cancel(bool p_allow);
	bool is_allow_cancel() const;

	void set_max_panel_width(int p_width);
	int get_max_panel_width() const;

	void open_dialog(bool p_settings_mode = false);
	void open_for_settings();
	bool is_answer_outdated() const;

	Dictionary get_selected_choices() const;
	void set_selected_choices(const Dictionary &p_choices);
	void apply_and_close();
	void accept_all_and_close();
	void decline_all_and_close();

	TelemetryConsentDialog();
};
