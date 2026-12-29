/**************************************************************************/
/*  telemetry_consent_dialog.cpp                                          */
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

#include "telemetry_consent_dialog.h"

#include "analytics.h"

#include "core/config/engine.h"
#include "core/config/telemetry_consent.h"
#include "core/input/input_event.h"
#include "core/object/callable_mp.h"
#include "core/os/os.h"
#include "scene/gui/box_container.h"
#include "scene/gui/button.h"
#include "scene/gui/center_container.h"
#include "scene/gui/check_button.h"
#include "scene/gui/color_rect.h"
#include "scene/gui/flow_container.h"
#include "scene/gui/label.h"
#include "scene/gui/link_button.h"
#include "scene/gui/margin_container.h"
#include "scene/gui/panel_container.h"
#include "scene/gui/scroll_container.h"
#include "scene/gui/separator.h"
#include "scene/main/viewport.h"
#include "scene/scene_string_names.h"

#include "modules/modules_enabled.gen.h"

#ifdef MODULE_CRASH_REPORTER_ENABLED
#include "modules/crash_reporter/crash_reporter.h"
#endif

static bool _is_safe_http_url(const String &p_url) {
	const String trimmed = p_url.strip_edges();
	return trimmed.begins_with("https://") || trimmed.begins_with("http://");
}

static CheckButton *_make_category_row(VBoxContainer *p_parent, const String &p_name, Label *&r_desc_label) {
	VBoxContainer *row = memnew(VBoxContainer);
	row->set_name(p_name + "Row");
	row->set_h_size_flags(Control::SIZE_EXPAND_FILL);
	p_parent->add_child(row);

	CheckButton *toggle = memnew(CheckButton);
	toggle->set_name(p_name + "Toggle");
	toggle->set_h_size_flags(Control::SIZE_EXPAND_FILL);
	toggle->set_custom_minimum_size(Size2(0, 44));
	toggle->set_focus_mode(Control::FOCUS_ALL);
	toggle->set_autowrap_mode(TextServer::AUTOWRAP_WORD_SMART);
	row->add_child(toggle);

	r_desc_label = memnew(Label);
	r_desc_label->set_name(p_name + "Description");
	r_desc_label->set_h_size_flags(Control::SIZE_EXPAND_FILL);
	r_desc_label->set_autowrap_mode(TextServer::AUTOWRAP_WORD_SMART);
	row->add_child(r_desc_label);

	return toggle;
}

TelemetryConsentDialog::TelemetryConsentDialog() {
	set_process_unhandled_input(true);
	_build_ui();
	_update_texts();
	_sync_from_saved();
}

void TelemetryConsentDialog::_build_ui() {
	backdrop = memnew(ColorRect);
	backdrop->set_name("Backdrop");
	backdrop->set_anchors_and_offsets_preset(Control::PRESET_FULL_RECT);
	backdrop->set_color(Color(0.0f, 0.0f, 0.0f, 0.58f));
	backdrop->set_mouse_filter(Control::MOUSE_FILTER_STOP);
	add_child(backdrop);

	CenterContainer *center = memnew(CenterContainer);
	center->set_name("Center");
	center->set_anchors_and_offsets_preset(Control::PRESET_FULL_RECT);
	center->set_mouse_filter(Control::MOUSE_FILTER_IGNORE);
	add_child(center);

	panel = memnew(PanelContainer);
	panel->set_name("Panel");
	panel->set_custom_minimum_size(Size2(296, 0));
	center->add_child(panel);

	panel_margin = memnew(MarginContainer);
	panel_margin->set_name("Margin");
	panel_margin->add_theme_constant_override("margin_left", 20);
	panel_margin->add_theme_constant_override("margin_top", 20);
	panel_margin->add_theme_constant_override("margin_right", 20);
	panel_margin->add_theme_constant_override("margin_bottom", 20);
	panel->add_child(panel_margin);

	// Scrolls everything when the window is too low for the list and the buttons.
	window_scroll = memnew(ScrollContainer);
	window_scroll->set_name("WindowScroll");
	window_scroll->set_h_size_flags(Control::SIZE_EXPAND_FILL);
	window_scroll->set_horizontal_scroll_mode(ScrollContainer::SCROLL_MODE_DISABLED);
	window_scroll->set_follow_focus(true);
	panel_margin->add_child(window_scroll);

	VBoxContainer *root = memnew(VBoxContainer);
	content = root;
	root->set_name("Content");
	root->set_h_size_flags(Control::SIZE_EXPAND_FILL);
	root->add_theme_constant_override("separation", 12);
	// The text wraps, so the real height is known only after the width was applied.
	root->connect(SceneStringName(minimum_size_changed), callable_mp(this, &TelemetryConsentDialog::_update_layout), CONNECT_DEFERRED);
	window_scroll->add_child(root);

	title_label = memnew(Label);
	title_label->set_name("Title");
	title_label->set_h_size_flags(Control::SIZE_EXPAND_FILL);
	title_label->set_autowrap_mode(TextServer::AUTOWRAP_WORD_SMART);
	root->add_child(title_label);

	intro_label = memnew(Label);
	intro_label->set_name("Intro");
	intro_label->set_h_size_flags(Control::SIZE_EXPAND_FILL);
	intro_label->set_autowrap_mode(TextServer::AUTOWRAP_WORD_SMART);
	root->add_child(intro_label);

	restricted_label = memnew(Label);
	restricted_label->set_name("RestrictedNotice");
	restricted_label->set_h_size_flags(Control::SIZE_EXPAND_FILL);
	restricted_label->set_autowrap_mode(TextServer::AUTOWRAP_WORD_SMART);
	restricted_label->set_visible(false);
	root->add_child(restricted_label);

	root->add_child(memnew(HSeparator));

	scroll = memnew(ScrollContainer);
	scroll->set_name("ChoicesScroll");
	scroll->set_h_size_flags(Control::SIZE_EXPAND_FILL);
	scroll->set_v_size_flags(Control::SIZE_EXPAND_FILL);
	scroll->set_horizontal_scroll_mode(ScrollContainer::SCROLL_MODE_DISABLED);
	scroll->set_follow_focus(true);
	root->add_child(scroll);

	VBoxContainer *choices_box = memnew(VBoxContainer);
	choices_box->set_name("Choices");
	choices_box->set_h_size_flags(Control::SIZE_EXPAND_FILL);
	choices_box->add_theme_constant_override("separation", 10);
	scroll->add_child(choices_box);

	crashes_toggle = _make_category_row(choices_box, "Crashes", crashes_desc);
	errors_toggle = _make_category_row(choices_box, "Errors", errors_desc);
	performance_toggle = _make_category_row(choices_box, "Performance", performance_desc);
	usage_toggle = _make_category_row(choices_box, "Usage", usage_desc);

	privacy_link = memnew(LinkButton);
	privacy_link->set_name("PrivacyPolicyLink");
	privacy_link->set_focus_mode(Control::FOCUS_ALL);
	privacy_link->set_visible(false);
	privacy_link->connect("pressed", callable_mp(this, &TelemetryConsentDialog::_on_privacy_link_pressed));
	root->add_child(privacy_link);

	root->add_child(memnew(HSeparator));

	actions_row = memnew(HFlowContainer);
	actions_row->set_name("Actions");
	actions_row->set_h_size_flags(Control::SIZE_EXPAND_FILL);
	actions_row->add_theme_constant_override("h_separation", 8);
	actions_row->add_theme_constant_override("v_separation", 8);
	root->add_child(actions_row);

	decline_all_button = memnew(Button);
	decline_all_button->set_name("DeclineAllButton");
	decline_all_button->set_custom_minimum_size(Size2(116, 44));
	decline_all_button->set_focus_mode(Control::FOCUS_ALL);
	decline_all_button->connect("pressed", callable_mp(this, &TelemetryConsentDialog::_on_decline_all_pressed));
	actions_row->add_child(decline_all_button);

	save_button = memnew(Button);
	save_button->set_name("SaveButton");
	save_button->set_custom_minimum_size(Size2(116, 44));
	save_button->set_focus_mode(Control::FOCUS_ALL);
	save_button->connect("pressed", callable_mp(this, &TelemetryConsentDialog::_on_save_pressed));
	actions_row->add_child(save_button);

	accept_all_button = memnew(Button);
	accept_all_button->set_name("AcceptAllButton");
	accept_all_button->set_custom_minimum_size(Size2(116, 44));
	accept_all_button->set_focus_mode(Control::FOCUS_ALL);
	accept_all_button->connect("pressed", callable_mp(this, &TelemetryConsentDialog::_on_accept_all_pressed));
	actions_row->add_child(accept_all_button);

	cancel_button = memnew(Button);
	cancel_button->set_name("CancelButton");
	cancel_button->set_custom_minimum_size(Size2(100, 44));
	cancel_button->set_focus_mode(Control::FOCUS_ALL);
	cancel_button->set_visible(allow_cancel);
	cancel_button->connect("pressed", callable_mp(this, &TelemetryConsentDialog::_on_cancel_pressed));
	actions_row->add_child(cancel_button);
}

void TelemetryConsentDialog::_update_texts() {
	if (!title_label) {
		return;
	}
	title_label->set_text(tr(title_text));
	intro_label->set_text(tr(intro_text));
	restricted_label->set_text(tr("Telemetry is turned off for this school or child session."));

	// When a text covers more than before, raise TelemetryConsent::WINDOW_TEXT.
	crashes_toggle->set_text(tr("Crash reports"));
	crashes_desc->set_text(tr("After a crash or a freeze, send the crash dump, cleaned log lines and details about your computer: language, window size and whether the window was in front, processor, graphics card and driver. Also report when the game did not close properly."));

	errors_toggle->set_text(tr("Script errors"));
	errors_desc->set_text(tr("Send script error reports with the recent scene. They can include the same details about your computer."));

	performance_toggle->set_text(tr("Performance metrics"));
	performance_desc->set_text(tr("Send summaries of frame rate, memory and other measurements of the game, with your graphics card family and driver version, to help find slowdowns. If you also allow usage and launch health, the measurements carry the number of the play session and can carry the random ID of this installation."));

	usage_toggle->set_text(tr("Usage & launch health"));
	usage_desc->set_text(tr("Send play sessions, launch health, and gameplay events with a random ID for this installation. Crash reports you send get the same ID, so a crash can be matched to its play session. If you are signed in, the game can also count your launch for its store page."));

	privacy_link->set_text(tr("Privacy Policy"));
	String effective_url = privacy_policy_url.strip_edges();
#ifdef MODULE_CRASH_REPORTER_ENABLED
	if (effective_url.is_empty() && CrashReporter::get_singleton()) {
		effective_url = CrashReporter::get_singleton()->get_privacy_policy_url().strip_edges();
	}
#endif
	const bool show_link = _is_safe_http_url(effective_url);
	privacy_link->set_visible(show_link);
	privacy_link->set_uri(show_link ? effective_url : String());

	decline_all_button->set_text(tr("Decline all"));
	save_button->set_text(tr("Save choices"));
	accept_all_button->set_text(tr("Accept all"));
	cancel_button->set_text(tr("Cancel"));
	cancel_button->set_visible(allow_cancel);
}

void TelemetryConsentDialog::_update_layout() {
	if (!panel || !window_scroll || !content || !scroll) {
		return;
	}
	Vector2 area = get_size();
	if ((area.x <= 0.0f || area.y <= 0.0f) && get_viewport()) {
		area = get_viewport()->get_visible_rect().size;
	}
	if (area.x <= 0.0f) {
		area.x = float(max_panel_width);
	}
	if (area.y <= 0.0f) {
		area.y = 640.0f;
	}
	const bool narrow = area.x < 420.0f;
	const int pad = narrow ? 12 : 20;
	if (panel_margin) {
		panel_margin->add_theme_constant_override("margin_left", pad);
		panel_margin->add_theme_constant_override("margin_top", pad);
		panel_margin->add_theme_constant_override("margin_right", pad);
		panel_margin->add_theme_constant_override("margin_bottom", pad);
	}
	const float target_w = CLAMP(area.x - (narrow ? 16.0f : 48.0f), 260.0f, float(MAX(max_panel_width, 260)));
	panel->set_custom_minimum_size(Size2(target_w, 0));

	// Measure everything around the list. Its height depends on the font, the language and the width.
	const float frame_h = panel->get_combined_minimum_size().y - window_scroll->get_combined_minimum_size().y;
	const float room = MAX(area.y - frame_h - 16.0f, 0.0f);
	const float list_h = room - (content->get_combined_minimum_size().y - scroll->get_combined_minimum_size().y);
	const bool list_scrolls = list_h >= 140.0f;
	scroll->set_vertical_scroll_mode(list_scrolls ? ScrollContainer::SCROLL_MODE_AUTO : ScrollContainer::SCROLL_MODE_DISABLED);
	scroll->set_custom_minimum_size(Size2(0, list_scrolls ? MIN(list_h, 380.0f) : 0.0f));
	// Let a finger that drags the list move the whole window.
	scroll->set_mouse_filter(list_scrolls ? Control::MOUSE_FILTER_STOP : Control::MOUSE_FILTER_PASS);
	window_scroll->set_vertical_scroll_mode(list_scrolls ? ScrollContainer::SCROLL_MODE_DISABLED : ScrollContainer::SCROLL_MODE_AUTO);
	window_scroll->set_custom_minimum_size(Size2(0, list_scrolls ? 0.0f : room));
}

// Without a parent control the window covers the whole view, also when a Camera2D moves or zooms it.
void TelemetryConsentDialog::_cover_view() {
	if (!is_inside_tree() || Engine::get_singleton()->is_editor_hint() || Object::cast_to<Control>(get_parent()) || get_canvas_layer_node()) {
		return;
	}
	const Transform2D view = get_viewport()->get_canvas_transform().affine_inverse();
	if (!get_transform().is_equal_approx(view)) {
		follows_view = true;
		set_rotation(view.get_rotation());
		set_scale(view.get_scale());
		set_position(view.get_origin());
	}
}

void TelemetryConsentDialog::_update_focus_chain() {
	if (!is_inside_tree() || !crashes_toggle) {
		return;
	}
	Vector<Control *> vertical_chain;
	vertical_chain.push_back(crashes_toggle);
	vertical_chain.push_back(errors_toggle);
	vertical_chain.push_back(performance_toggle);
	vertical_chain.push_back(usage_toggle);
	if (privacy_link && privacy_link->is_visible()) {
		vertical_chain.push_back(privacy_link);
	}
	for (int i = 0; i < vertical_chain.size(); i++) {
		Control *curr = vertical_chain[i];
		if (i > 0) {
			curr->set_focus_neighbor(SIDE_TOP, curr->get_path_to(vertical_chain[i - 1]));
		}
		if (i + 1 < vertical_chain.size()) {
			curr->set_focus_neighbor(SIDE_BOTTOM, curr->get_path_to(vertical_chain[i + 1]));
		} else if (save_button && save_button->is_visible()) {
			curr->set_focus_neighbor(SIDE_BOTTOM, curr->get_path_to(save_button));
		}
	}
	Vector<Control *> buttons;
	if (decline_all_button && decline_all_button->is_visible()) {
		buttons.push_back(decline_all_button);
	}
	if (save_button && save_button->is_visible()) {
		buttons.push_back(save_button);
	}
	if (accept_all_button && accept_all_button->is_visible() && !accept_all_button->is_disabled()) {
		buttons.push_back(accept_all_button);
	}
	if (cancel_button && cancel_button->is_visible()) {
		buttons.push_back(cancel_button);
	}
	Control *last_top = vertical_chain[vertical_chain.size() - 1];
	for (int i = 0; i < buttons.size(); i++) {
		Control *btn = buttons[i];
		btn->set_focus_neighbor(SIDE_TOP, btn->get_path_to(last_top));
		if (i > 0) {
			btn->set_focus_neighbor(SIDE_LEFT, btn->get_path_to(buttons[i - 1]));
		}
		if (i + 1 < buttons.size()) {
			btn->set_focus_neighbor(SIDE_RIGHT, btn->get_path_to(buttons[i + 1]));
		}
	}
}

void TelemetryConsentDialog::_sync_from_saved() {
	if (!crashes_toggle) {
		return;
	}
	const bool restricted = TelemetryConsent::is_restricted_session();
	Dictionary saved = Analytics::get_singleton() ? Analytics::get_singleton()->get_telemetry_consent() : TelemetryConsent::get_choices();
	const bool crashes_on = !restricted && String(saved.get(TelemetryConsent::CATEGORY_CRASHES, "unset")) == "accepted";
	const bool errors_on = !restricted && String(saved.get(TelemetryConsent::CATEGORY_ERRORS, "unset")) == "accepted";
	const bool perf_on = !restricted && String(saved.get(TelemetryConsent::CATEGORY_PERFORMANCE, "unset")) == "accepted";
	const bool usage_on = !restricted && String(saved.get(TelemetryConsent::CATEGORY_USAGE, "unset")) == "accepted";

	crashes_toggle->set_pressed_no_signal(crashes_on);
	errors_toggle->set_pressed_no_signal(errors_on);
	performance_toggle->set_pressed_no_signal(perf_on);
	usage_toggle->set_pressed_no_signal(usage_on);

	crashes_toggle->set_disabled(restricted);
	errors_toggle->set_disabled(restricted);
	performance_toggle->set_disabled(restricted);
	usage_toggle->set_disabled(restricted);
	accept_all_button->set_disabled(restricted);
	restricted_label->set_visible(restricted);
}

void TelemetryConsentDialog::_on_privacy_link_pressed() {
	const String url = privacy_link ? privacy_link->get_uri().strip_edges() : String();
	if (_is_safe_http_url(url) && OS::get_singleton()) {
		OS::get_singleton()->shell_open(url);
	}
}

void TelemetryConsentDialog::_on_decline_all_pressed() {
	decline_all_and_close();
}

void TelemetryConsentDialog::_on_save_pressed() {
	apply_and_close();
}

void TelemetryConsentDialog::_on_accept_all_pressed() {
	accept_all_and_close();
}

void TelemetryConsentDialog::_on_cancel_pressed() {
	set_visible(false);
	emit_signal(SNAME("cancelled"));
}

void TelemetryConsentDialog::_notification(int p_what) {
	switch (p_what) {
		case NOTIFICATION_PARENTED: {
			// A Node2D has no size to fill. As a top level control the window gets the size of the viewport.
			if (!Engine::get_singleton()->is_editor_hint() && !is_set_as_top_level() && Object::cast_to<CanvasItem>(get_parent()) && !Object::cast_to<Control>(get_parent())) {
				detached = true;
				set_as_top_level(true);
			}
		} break;
		case NOTIFICATION_UNPARENTED: {
			if (detached) {
				detached = false;
				set_as_top_level(false);
			}
			if (follows_view) {
				follows_view = false;
				set_rotation(0);
				set_scale(Size2(1, 1));
			}
		} break;
		case NOTIFICATION_VISIBILITY_CHANGED: {
			set_process_internal(is_visible_in_tree());
			_cover_view();
		} break;
		case NOTIFICATION_INTERNAL_PROCESS: {
			_cover_view();
		} break;
		case NOTIFICATION_ENTER_TREE: {
			set_anchors_and_offsets_preset(Control::PRESET_FULL_RECT);
			set_process_internal(is_visible_in_tree());
			_cover_view();
			_update_layout();
			_update_focus_chain();
		} break;
		case NOTIFICATION_RESIZED: {
			_update_layout();
			_update_focus_chain();
		} break;
		case NOTIFICATION_TRANSLATION_CHANGED: {
			_update_texts();
		} break;
	}
}

void TelemetryConsentDialog::unhandled_input(const Ref<InputEvent> &p_event) {
	if (!is_visible_in_tree() || !allow_cancel || p_event.is_null()) {
		return;
	}
	if (p_event->is_action_pressed("ui_cancel")) {
		_on_cancel_pressed();
		if (get_viewport()) {
			get_viewport()->set_input_as_handled();
		}
	}
}

void TelemetryConsentDialog::set_title_text(const String &p_text) {
	title_text = p_text;
	_update_texts();
}

String TelemetryConsentDialog::get_title_text() const {
	return title_text;
}

void TelemetryConsentDialog::set_intro_text(const String &p_text) {
	intro_text = p_text;
	_update_texts();
}

String TelemetryConsentDialog::get_intro_text() const {
	return intro_text;
}

void TelemetryConsentDialog::set_privacy_policy_url(const String &p_url) {
	privacy_policy_url = p_url;
	_update_texts();
	_update_focus_chain();
}

String TelemetryConsentDialog::get_privacy_policy_url() const {
	return privacy_policy_url;
}

void TelemetryConsentDialog::set_allow_cancel(bool p_allow) {
	allow_cancel = p_allow;
	if (cancel_button) {
		cancel_button->set_visible(allow_cancel);
	}
	_update_focus_chain();
}

bool TelemetryConsentDialog::is_allow_cancel() const {
	return allow_cancel;
}

void TelemetryConsentDialog::set_max_panel_width(int p_width) {
	max_panel_width = MAX(p_width, 260);
	_update_layout();
}

int TelemetryConsentDialog::get_max_panel_width() const {
	return max_panel_width;
}

void TelemetryConsentDialog::open_dialog(bool p_settings_mode) {
	allow_cancel = p_settings_mode;
	_sync_from_saved();
	_update_texts();
	set_visible(true);
	_update_layout();
	_update_focus_chain();
	if (is_inside_tree()) {
		if (!TelemetryConsent::is_restricted_session() && crashes_toggle) {
			crashes_toggle->grab_focus();
		} else if (save_button) {
			save_button->grab_focus();
		}
	}
}

void TelemetryConsentDialog::open_for_settings() {
	open_dialog(true);
}

bool TelemetryConsentDialog::is_answer_outdated() const {
	if (TelemetryConsent::is_restricted_session()) {
		return false;
	}
	for (const char *category : { TelemetryConsent::CATEGORY_CRASHES, TelemetryConsent::CATEGORY_ERRORS, TelemetryConsent::CATEGORY_PERFORMANCE, TelemetryConsent::CATEGORY_USAGE }) {
		if (TelemetryConsent::get_category(category) == TelemetryConsent::STATE_ACCEPTED && TelemetryConsent::get_window_text(category) < TelemetryConsent::WINDOW_TEXT) {
			return true;
		}
	}
	return false;
}

Dictionary TelemetryConsentDialog::get_selected_choices() const {
	Dictionary out;
	const bool restricted = TelemetryConsent::is_restricted_session();
	out[TelemetryConsent::CATEGORY_CRASHES] = !restricted && crashes_toggle && crashes_toggle->is_pressed();
	out[TelemetryConsent::CATEGORY_ERRORS] = !restricted && errors_toggle && errors_toggle->is_pressed();
	out[TelemetryConsent::CATEGORY_PERFORMANCE] = !restricted && performance_toggle && performance_toggle->is_pressed();
	out[TelemetryConsent::CATEGORY_USAGE] = !restricted && usage_toggle && usage_toggle->is_pressed();
	return out;
}

void TelemetryConsentDialog::set_selected_choices(const Dictionary &p_choices) {
	const bool restricted = TelemetryConsent::is_restricted_session();
	if (crashes_toggle && p_choices.has(TelemetryConsent::CATEGORY_CRASHES)) {
		crashes_toggle->set_pressed_no_signal(!restricted && bool(p_choices[TelemetryConsent::CATEGORY_CRASHES]));
	}
	if (errors_toggle && p_choices.has(TelemetryConsent::CATEGORY_ERRORS)) {
		errors_toggle->set_pressed_no_signal(!restricted && bool(p_choices[TelemetryConsent::CATEGORY_ERRORS]));
	}
	if (performance_toggle && p_choices.has(TelemetryConsent::CATEGORY_PERFORMANCE)) {
		performance_toggle->set_pressed_no_signal(!restricted && bool(p_choices[TelemetryConsent::CATEGORY_PERFORMANCE]));
	}
	if (usage_toggle && p_choices.has(TelemetryConsent::CATEGORY_USAGE)) {
		usage_toggle->set_pressed_no_signal(!restricted && bool(p_choices[TelemetryConsent::CATEGORY_USAGE]));
	}
}

void TelemetryConsentDialog::apply_and_close() {
	const Dictionary selected = get_selected_choices();
	// A game can call this without showing the window. Then nobody read the words.
	const int window_text = is_visible_in_tree() ? TelemetryConsent::WINDOW_TEXT : 0;
	if (Analytics::get_singleton()) {
		Analytics::get_singleton()->set_consent_from_window(selected, window_text);
	} else {
		TelemetryConsent::set_choices(selected, window_text);
	}
	set_visible(false);
	emit_signal(SNAME("choices_saved"), Analytics::get_singleton() ? Analytics::get_singleton()->get_telemetry_consent() : TelemetryConsent::get_choices());
}

void TelemetryConsentDialog::accept_all_and_close() {
	if (!TelemetryConsent::is_restricted_session()) {
		Dictionary all_on;
		all_on[TelemetryConsent::CATEGORY_CRASHES] = true;
		all_on[TelemetryConsent::CATEGORY_ERRORS] = true;
		all_on[TelemetryConsent::CATEGORY_PERFORMANCE] = true;
		all_on[TelemetryConsent::CATEGORY_USAGE] = true;
		set_selected_choices(all_on);
	}
	apply_and_close();
}

void TelemetryConsentDialog::decline_all_and_close() {
	Dictionary all_off;
	all_off[TelemetryConsent::CATEGORY_CRASHES] = false;
	all_off[TelemetryConsent::CATEGORY_ERRORS] = false;
	all_off[TelemetryConsent::CATEGORY_PERFORMANCE] = false;
	all_off[TelemetryConsent::CATEGORY_USAGE] = false;
	set_selected_choices(all_off);
	apply_and_close();
}

void TelemetryConsentDialog::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_title_text", "text"), &TelemetryConsentDialog::set_title_text);
	ClassDB::bind_method(D_METHOD("get_title_text"), &TelemetryConsentDialog::get_title_text);
	ClassDB::bind_method(D_METHOD("set_intro_text", "text"), &TelemetryConsentDialog::set_intro_text);
	ClassDB::bind_method(D_METHOD("get_intro_text"), &TelemetryConsentDialog::get_intro_text);
	ClassDB::bind_method(D_METHOD("set_privacy_policy_url", "url"), &TelemetryConsentDialog::set_privacy_policy_url);
	ClassDB::bind_method(D_METHOD("get_privacy_policy_url"), &TelemetryConsentDialog::get_privacy_policy_url);
	ClassDB::bind_method(D_METHOD("set_allow_cancel", "allow"), &TelemetryConsentDialog::set_allow_cancel);
	ClassDB::bind_method(D_METHOD("is_allow_cancel"), &TelemetryConsentDialog::is_allow_cancel);
	ClassDB::bind_method(D_METHOD("set_max_panel_width", "width"), &TelemetryConsentDialog::set_max_panel_width);
	ClassDB::bind_method(D_METHOD("get_max_panel_width"), &TelemetryConsentDialog::get_max_panel_width);

	ClassDB::bind_method(D_METHOD("open_dialog", "settings_mode"), &TelemetryConsentDialog::open_dialog, DEFVAL(false));
	ClassDB::bind_method(D_METHOD("open_for_settings"), &TelemetryConsentDialog::open_for_settings);
	ClassDB::bind_method(D_METHOD("is_answer_outdated"), &TelemetryConsentDialog::is_answer_outdated);
	ClassDB::bind_method(D_METHOD("get_selected_choices"), &TelemetryConsentDialog::get_selected_choices);
	ClassDB::bind_method(D_METHOD("set_selected_choices", "choices"), &TelemetryConsentDialog::set_selected_choices);
	ClassDB::bind_method(D_METHOD("apply_and_close"), &TelemetryConsentDialog::apply_and_close);
	ClassDB::bind_method(D_METHOD("accept_all_and_close"), &TelemetryConsentDialog::accept_all_and_close);
	ClassDB::bind_method(D_METHOD("decline_all_and_close"), &TelemetryConsentDialog::decline_all_and_close);

	ADD_PROPERTY(PropertyInfo(Variant::STRING, "title_text"), "set_title_text", "get_title_text");
	ADD_PROPERTY(PropertyInfo(Variant::STRING, "intro_text", PROPERTY_HINT_MULTILINE_TEXT), "set_intro_text", "get_intro_text");
	ADD_PROPERTY(PropertyInfo(Variant::STRING, "privacy_policy_url"), "set_privacy_policy_url", "get_privacy_policy_url");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "allow_cancel"), "set_allow_cancel", "is_allow_cancel");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "max_panel_width", PROPERTY_HINT_RANGE, "260,1200,1"), "set_max_panel_width", "get_max_panel_width");

	ADD_SIGNAL(MethodInfo("choices_saved", PropertyInfo(Variant::DICTIONARY, "choices")));
	ADD_SIGNAL(MethodInfo("cancelled"));
}
