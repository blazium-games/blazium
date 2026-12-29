/**************************************************************************/
/*  blazium_bug_report_form.cpp                                           */
/*                         This file is part of:                          */
/*                            BLAZIUM ENGINE                              */
/*                          https://blazium.app                           */
/**************************************************************************/
/* Copyright (c) 2024-present Blazium Engine contributors.                */
/* Copyright (c) 2014-present Godot Engine contributors (see AUTHORS.md). */
/* Copyright (c) 2007-2014 Juan Linietsky, Ariel Manzur.                  */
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

#include "blazium_bug_report_form.h"

#include "blazium_games.h"
#include "blazium_games_connect.h"
#include "blazium_games_log_text.h"

#include "core/config/engine.h"
#include "core/config/project_settings.h"
#include "core/config/telemetry_consent.h"
#include "core/input/input_event.h"
#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#if __has_include("core/object/callable_mp.h")
#include "core/object/callable_mp.h"
#else
#include "core/object/callable_method_pointer.h"
#endif
#include "core/object/class_db.h"
#include "core/os/os.h"
#include "core/os/time.h"
#include "scene/gui/box_container.h"
#include "scene/gui/button.h"
#include "scene/gui/check_box.h"
#include "scene/gui/color_rect.h"
#include "scene/gui/label.h"
#include "scene/gui/margin_container.h"
#include "scene/gui/panel_container.h"
#include "scene/gui/scroll_container.h"
#include "scene/gui/text_edit.h"
#include "scene/gui/texture_rect.h"
#include "scene/main/scene_tree.h"
#include "scene/main/viewport.h"
#include "scene/resources/image_texture.h"
#include "scene/theme/theme_db.h"
#include "servers/display/display_server.h"
#include "servers/rendering/rendering_server.h"

#include <algorithm>
#include <iterator>

static const char *const PICTURE_PATH = "user://blazium_bug_report_form.jpg";
static constexpr int MAX_MESSAGE = 4000;

// Every word the player can read, in the order of FormText. The two texts about technical details name each of the
// details that _technical_details() sends, and so does the privacy policy. Change all of them together.
static const struct {
	const char *property;
	const char *text;
} FORM_TEXTS[] = {
	{ "title_text", "Report a bug" },
	{ "hint_text", "What happened, and what did you expect?" },
	{ "picture_text", "Send this picture" },
	{ "details_text", "Send technical details (scene, time, engine, operating system and its version, window size, language, last log lines)" },
	{ "details_note_text", "Send technical details (scene, time, engine, operating system and its version, window size, language, last log lines, and a note from the game)" },
	{ "send_text", "Send" },
	{ "cancel_text", "Cancel" },
	{ "close_text", "Close" },
	{ "sending_text", "Sending..." },
	{ "sent_text", "Thank you. The report was sent." },
	{ "saved_text", "There is no connection. The report is kept on this device and is sent later." },
	{ "no_picture_text", "The picture could not be sent. The report was sent without it." },
	{ "no_picture_saved_text", "The picture could not be kept. The report is sent without it." },
	{ "no_connection_text", "There is no connection. The report was not sent. Please try again." },
	{ "too_many_saved_text", "There is no connection, and five reports are already waiting on this device. The report was not sent." },
	{ "not_available_text", "This version of the game cannot send reports." },
	{ "restricted_text", "Bug reports are off in this session." },
	{ "delete_saved_text", "Delete waiting reports" },
	{ "saved_deleted_text", "The reports that waited on this device were deleted." },
};
static_assert(std_size(FORM_TEXTS) == BlaziumBugReportForm::TEXT_MAX);

BlaziumBugReportForm::BlaziumBugReportForm() {
	for (int i = 0; i < TEXT_MAX; i++) {
		texts[i] = FORM_TEXTS[i].text;
	}
	set_layer(120);
	set_process_mode(PROCESS_MODE_ALWAYS);
	set_visible(false);
}

void BlaziumBugReportForm::set_form_theme(const Ref<Theme> &p_theme) {
	form_theme = p_theme;
	if (root != nullptr) {
		root->set_theme(form_theme);
	}
}

void BlaziumBugReportForm::set_text(FormText p_text, const String &p_value) {
	ERR_FAIL_INDEX(p_text, TEXT_MAX);
	texts[p_text] = p_value;
}

String BlaziumBugReportForm::get_text(FormText p_text) const {
	ERR_FAIL_INDEX_V(p_text, TEXT_MAX, String());
	return texts[p_text];
}

void BlaziumBugReportForm::open(const String &p_note) {
	ERR_FAIL_COND_MSG(!is_inside_tree(), "Add the form to the scene tree before you open it.");
	if (is_open()) {
		return;
	}
	note = p_note.strip_edges();
	picture.unref();
	state = STATE_TAKING_PICTURE;
	if (DisplayServer::get_singleton()->get_name() == "headless") {
		_show_form();
		return;
	}
	// The picture shows the game, so it is taken before the form is drawn.
	RenderingServer::get_singleton()->connect("frame_post_draw", callable_mp(this, &BlaziumBugReportForm::_on_frame_drawn), CONNECT_ONE_SHOT);
}

void BlaziumBugReportForm::open_with_picture(const Ref<Image> &p_picture, const String &p_note) {
	note = p_note;
	picture = p_picture;
	_show_form();
}

void BlaziumBugReportForm::_on_frame_drawn() {
	if (state != STATE_TAKING_PICTURE) {
		return;
	}
	Ref<Image> image = Node::get_viewport()->get_texture()->get_image();
	if (image.is_valid() && !image->is_empty() && (!image->is_compressed() || image->decompress() == OK)) {
		image->convert(Image::FORMAT_RGB8);
		// Small enough for the report of a guest, which takes 2 MiB.
		const int longest = MAX(image->get_width(), image->get_height());
		if (longest > 1600) {
			image->resize(MAX(1, image->get_width() * 1600 / longest), MAX(1, image->get_height() * 1600 / longest), Image::INTERPOLATE_BILINEAR);
		}
		picture = image;
	}
	_show_form();
}

void BlaziumBugReportForm::_show_form() {
	was_paused = get_tree()->is_paused();
	if (pause_game) {
		get_tree()->set_pause(true);
	}
	state = STATE_OPEN;
	_build();
	set_visible(true);
	set_process_input(true);
	message->grab_focus();
}

void BlaziumBugReportForm::close() {
	if (!is_open()) {
		return;
	}
	const bool shown = state != STATE_TAKING_PICTURE;
	state = STATE_CLOSED;
	picture.unref();
	const Callable drawn = callable_mp(this, &BlaziumBugReportForm::_on_frame_drawn);
	if (RenderingServer::get_singleton()->is_connected("frame_post_draw", drawn)) {
		RenderingServer::get_singleton()->disconnect("frame_post_draw", drawn);
	}
	if (!shown) {
		return;
	}
	// A report on its way goes on without the form.
	_stop_listening();
	set_process_input(false);
	set_visible(false);
	root->queue_free();
	root = nullptr;
	panel = nullptr;
	fields = nullptr;
	message = nullptr;
	preview = nullptr;
	picture_box = nullptr;
	details_box = nullptr;
	status = nullptr;
	delete_button = nullptr;
	cancel_button = nullptr;
	send_button = nullptr;
	if (pause_game) {
		get_tree()->set_pause(was_paused);
	}
	emit_signal(SNAME("closed"));
}

void BlaziumBugReportForm::_notification(int p_what) {
	if (p_what == NOTIFICATION_EXIT_TREE) {
		close();
	}
}

Label *BlaziumBugReportForm::_make_label(const String &p_name) {
	Label *label = memnew(Label);
	label->set_name(p_name);
	label->set_autowrap_mode(TextServer::AUTOWRAP_WORD_SMART);
	return label;
}

Button *BlaziumBugReportForm::_make_button(const String &p_name, FormText p_text, const Callable &p_pressed) {
	Button *button = memnew(Button);
	button->set_name(p_name);
	button->set_text(texts[p_text]);
	button->set_custom_minimum_size(Size2(110, 48));
	button->connect("pressed", p_pressed);
	return button;
}

// The empty box of the default theme is dark on dark. A theme with a box of its own keeps it.
static void show_empty_box(CheckBox *p_box) {
	const Ref<Texture2D> icon = p_box->get_theme_icon("unchecked");
	const Ref<Theme> plain = ThemeDB::get_singleton()->get_default_theme();
	if (plain.is_null() || icon != plain->get_icon("unchecked", "CheckBox")) {
		return;
	}
	const int side = MAX(icon.is_valid() ? icon->get_width() : 0, 16);
	const int line = MAX(1, (side + 6) / 12);
	Ref<Image> image = Image::create_empty(side, side, false, Image::FORMAT_RGBA8);
	image->fill(Color(0.7, 0.7, 0.7));
	image->fill_rect(Rect2i(line, line, side - 2 * line, side - 2 * line), Color(0.1, 0.1, 0.1));
	p_box->add_theme_icon_override("unchecked", ImageTexture::create_from_image(image));
}

CheckBox *BlaziumBugReportForm::_make_check(VBoxContainer *p_column, const String &p_name, FormText p_text) {
	CheckBox *box = memnew(CheckBox);
	box->set_name(p_name);
	box->set_text(texts[p_text]);
	box->set_custom_minimum_size(Size2(0, 44));
	box->set_autowrap_mode(TextServer::AUTOWRAP_WORD_SMART);
	p_column->add_child(box);
	show_empty_box(box);
	return box;
}

void BlaziumBugReportForm::_build() {
	root = memnew(Control);
	root->set_name("Form");
	root->set_theme(form_theme);
	root->set_anchors_and_offsets_preset(Control::PRESET_FULL_RECT);
	add_child(root, false, INTERNAL_MODE_FRONT);

	ColorRect *shade = memnew(ColorRect);
	shade->set_color(Color(0, 0, 0, 0.6));
	shade->set_anchors_and_offsets_preset(Control::PRESET_FULL_RECT);
	root->add_child(shade);

	panel = memnew(PanelContainer);
	panel->set_name("Panel");
	root->add_child(panel);
	MarginContainer *margin = memnew(MarginContainer);
	for (const char *side : { "margin_left", "margin_top", "margin_right", "margin_bottom" }) {
		margin->add_theme_constant_override(side, 16);
	}
	panel->add_child(margin);

	// The buttons and the answer stay in view on a small screen. Only the fields scroll.
	VBoxContainer *outer = memnew(VBoxContainer);
	outer->add_theme_constant_override("separation", 12);
	margin->add_child(outer);
	fields = memnew(ScrollContainer);
	fields->set_name("Fields");
	fields->set_horizontal_scroll_mode(ScrollContainer::SCROLL_MODE_DISABLED);
	fields->set_follow_focus(true);
	fields->set_v_size_flags(Control::SIZE_EXPAND_FILL);
	outer->add_child(fields);
	VBoxContainer *column = memnew(VBoxContainer);
	column->set_h_size_flags(Control::SIZE_EXPAND_FILL);
	column->set_v_size_flags(Control::SIZE_EXPAND_FILL);
	column->add_theme_constant_override("separation", 12);
	fields->add_child(column);

	Label *title = _make_label("Title");
	title->set_text(texts[TEXT_TITLE]);
	column->add_child(title);
	message = memnew(TextEdit);
	message->set_name("Message");
	message->set_placeholder(texts[TEXT_HINT]);
	message->set_line_wrapping_mode(TextEdit::LINE_WRAPPING_BOUNDARY);
	message->set_custom_minimum_size(Size2(0, 110));
	message->set_v_size_flags(Control::SIZE_EXPAND_FILL);
	message->connect("gui_input", callable_mp(this, &BlaziumBugReportForm::_on_message_input));
	column->add_child(message);

	if (picture.is_valid()) {
		preview = memnew(TextureRect);
		preview->set_name("Preview");
		preview->set_texture(ImageTexture::create_from_image(picture));
		preview->set_expand_mode(TextureRect::EXPAND_IGNORE_SIZE);
		preview->set_stretch_mode(TextureRect::STRETCH_KEEP_ASPECT_CENTERED);
		preview->set_custom_minimum_size(Size2(0, 140));
		column->add_child(preview);
		picture_box = _make_check(column, "SendPicture", TEXT_PICTURE);
		picture_box->connect("toggled", callable_mp(this, &BlaziumBugReportForm::_on_picture_toggled));
		_on_picture_toggled(false);
	}
	details_box = _make_check(column, "SendDetails", note.is_empty() ? TEXT_DETAILS : TEXT_DETAILS_NOTE);

	status = _make_label("Status");
	outer->add_child(status);
	delete_button = _make_button("DeleteSaved", TEXT_DELETE_SAVED, callable_mp(this, &BlaziumBugReportForm::_on_delete_pressed));
	outer->add_child(delete_button);
	_update_delete_button();
	HBoxContainer *row = memnew(HBoxContainer);
	row->set_alignment(BoxContainer::ALIGNMENT_END);
	row->add_theme_constant_override("separation", 12);
	outer->add_child(row);
	cancel_button = _make_button("Cancel", TEXT_CANCEL, callable_mp(this, &BlaziumBugReportForm::close));
	row->add_child(cancel_button);
	send_button = _make_button("Send", TEXT_SEND, callable_mp(this, &BlaziumBugReportForm::_on_send_pressed));
	row->add_child(send_button);

	root->connect(SceneStringName(resized), callable_mp(this, &BlaziumBugReportForm::_update_layout));
	_update_layout();
}

void BlaziumBugReportForm::_update_layout() {
	if (panel == nullptr) {
		return;
	}
	const Size2 room = root->get_size();
	// High enough for the whole list of details, which the player reads before they tick it.
	const Size2 size(MIN(560.0f, room.x - 24.0f), MIN(preview != nullptr ? 680.0f : 460.0f, room.y - 24.0f));
	panel->set_size(size);
	panel->set_position((room - size) / 2.0f);
}

void BlaziumBugReportForm::_update_delete_button() {
	BlaziumGames *games = BlaziumGames::get_singleton();
	delete_button->set_visible(games != nullptr && games->saved_bug_report_count() > 0);
}

void BlaziumBugReportForm::_on_picture_toggled(bool p_on) {
	preview->set_modulate(Color(1, 1, 1, p_on ? 1.0f : 0.25f));
}

// Tab and the gamepad must be able to leave the text field.
void BlaziumBugReportForm::_on_message_input(const Ref<InputEvent> &p_event) {
	bool back = false;
	const Ref<InputEventKey> key = p_event;
	const Ref<InputEventJoypadButton> pad = p_event;
	if (key.is_valid() && key->is_pressed() && key->get_keycode() == Key::TAB) {
		back = key->is_shift_pressed();
	} else if (pad.is_valid() && pad->is_pressed() && (pad->get_button_index() == JoyButton::DPAD_DOWN || pad->get_button_index() == JoyButton::DPAD_UP)) {
		back = pad->get_button_index() == JoyButton::DPAD_UP;
	} else {
		return;
	}
	Control *next = back ? message->find_prev_valid_focus() : message->find_next_valid_focus();
	if (next != nullptr) {
		next->grab_focus();
	}
	message->accept_event();
}

void BlaziumBugReportForm::input(const Ref<InputEvent> &p_event) {
	if (root != nullptr && p_event->is_action_pressed("ui_cancel")) {
		Node::get_viewport()->set_input_as_handled();
		close();
	}
}

void BlaziumBugReportForm::_on_delete_pressed() {
	BlaziumGames::get_singleton()->clear_saved_bug_reports();
	status->set_text(texts[TEXT_SAVED_DELETED]);
	delete_button->hide();
	cancel_button->grab_focus();
}

void BlaziumBugReportForm::_on_send_pressed() {
	if (state != STATE_OPEN) {
		return;
	}
	if (message->get_text().strip_edges().is_empty()) {
		status->set_text(texts[TEXT_HINT]);
		message->grab_focus();
		return;
	}
	BlaziumGames *games = BlaziumGames::get_singleton();
	if (games == nullptr) {
		_fail(texts[TEXT_NOT_AVAILABLE]);
		return;
	}
	// The service knows which accounts may not report. It cannot know that a guest sits in such a session.
	if (TelemetryConsent::is_restricted_session() && !games->logged_on() && blazium_connect_jwt().is_empty()) {
		_fail(texts[TEXT_RESTRICTED]);
		return;
	}
	state = STATE_SENDING;
	send_button->set_disabled(true);
	delete_button->hide();
	status->set_text(texts[TEXT_SENDING]);
	_send();
}

void BlaziumBugReportForm::_send() {
	if (state != STATE_SENDING) {
		return;
	}
	picture_lost = false;
	String path;
	if (picture_box != nullptr && picture_box->is_pressed()) {
		if (picture->save_jpg(PICTURE_PATH, 0.8) == OK) {
			path = PICTURE_PATH;
		} else {
			picture_lost = true;
		}
	}
	BlaziumGames *games = BlaziumGames::get_singleton();
	const String version = GLOBAL_GET("application/config/version");
	const Dictionary first = games->report_bug(message->get_text().strip_edges().left(MAX_MESSAGE), version, OS::get_singleton()->get_name(), Engine::get_singleton()->get_architecture_name(), details_box->is_pressed() ? _technical_details() : String(), String(), path);
	// The call has read the picture, so the file has done its work.
	if (FileAccess::exists(PICTURE_PATH)) {
		DirAccess::remove_absolute(PICTURE_PATH);
	}
	const bool busy = String(first.get("code", String())) == "busy";
	if (!busy && !first.has("pending")) {
		_on_answer(first); // Refused at once. No signal follows.
		return;
	}
	// A report on its way arrives also when the form is closed. One that still waits can be cancelled.
	cancel_button->set_text(texts[busy ? TEXT_CANCEL : TEXT_CLOSE]);
	// When a report of the game itself is on its way, this one goes after it.
	const Callable next = busy ? callable_mp(this, &BlaziumBugReportForm::_send).unbind(1) : callable_mp(this, &BlaziumBugReportForm::_on_answer);
	games->connect("bug_report_finished", next, CONNECT_ONE_SHOT | CONNECT_DEFERRED);
}

void BlaziumBugReportForm::_stop_listening() {
	BlaziumGames *games = BlaziumGames::get_singleton();
	if (games == nullptr) {
		return;
	}
	List<Object::Connection> listening;
	games->get_signal_connection_list("bug_report_finished", &listening);
	for (const Object::Connection &connection : listening) {
		if (connection.callable.get_object() == this) {
			games->disconnect("bug_report_finished", connection.callable);
		}
	}
}

// What the service says goes to the player as it is. What the engine says is for the developer.
String BlaziumBugReportForm::failure_text(const Dictionary &p_result) {
	const Variant error = p_result.get("error", String());
	String said = error.get_type() == Variant::DICTIONARY ? String(Dictionary(error).get("message", String())) : String(error);
	const String code = p_result.get("code", String());
	return said == code ? String() : said;
}

void BlaziumBugReportForm::_on_answer(const Dictionary &p_result) {
	if (state != STATE_SENDING) {
		return;
	}
	const bool saved = p_result.get("saved", false);
	if (bool(p_result.get("ok", false)) || saved) {
		state = STATE_DONE;
		const bool no_picture = picture_lost || !String(p_result.get("screenshot_missing", String())).is_empty();
		String text = atr(texts[saved ? TEXT_SAVED : TEXT_SENT]);
		if (no_picture) {
			text += "\n" + atr(texts[saved ? TEXT_NO_PICTURE_SAVED : TEXT_NO_PICTURE]);
		}
		status->set_text(text);
		status->set_v_size_flags(Control::SIZE_EXPAND_FILL);
		fields->hide();
		send_button->hide();
		cancel_button->set_text(texts[TEXT_CLOSE]);
		_update_delete_button();
		cancel_button->grab_focus();
	} else {
		// The words of these are for the developer. finished() passes them on.
		static const char *const engine_codes[] = { "NO_HOST", "not_configured", "bad_request", "library_too_old", "library_not_loaded" };
		const String code = p_result.get("code", String());
		String text;
		if (code == "NETWORK" || code == "TIMEOUT" || code == "service_unavailable") {
			const bool full = String(p_result.get("not_saved_code", String())) == "too_many_saved";
			text = texts[full ? TEXT_TOO_MANY_SAVED : TEXT_NO_CONNECTION];
		} else if (std::find(std::begin(engine_codes), std::end(engine_codes), code) == std::end(engine_codes)) {
			text = failure_text(p_result);
		}
		_fail(text.is_empty() ? texts[TEXT_NOT_AVAILABLE] : text);
	}
	emit_signal(SNAME("finished"), p_result);
}

void BlaziumBugReportForm::_fail(const String &p_text) {
	state = STATE_OPEN;
	send_button->set_disabled(false);
	cancel_button->set_text(texts[TEXT_CANCEL]);
	status->set_text(p_text);
	_update_delete_button();
	send_button->grab_focus();
}

// See FORM_TEXTS.
String BlaziumBugReportForm::_technical_details() const {
	const Node *scene = get_tree()->get_current_scene();
	const Size2 window = Node::get_viewport()->get_visible_rect().size;
	PackedStringArray lines;
	lines.push_back("scene: " + (scene != nullptr ? scene->get_scene_file_path() : String()));
	lines.push_back("time: " + Time::get_singleton()->get_datetime_string_from_system(true) + "Z");
	lines.push_back("engine: Blazium " + String(Engine::get_singleton()->get_version_info().get("external_string", String())));
	lines.push_back("system: " + OS::get_singleton()->get_name() + " " + OS::get_singleton()->get_version());
	lines.push_back(vformat("window: %d x %d", int(window.x), int(window.y)));
	lines.push_back("language: " + OS::get_singleton()->get_locale());
	if (!note.is_empty()) {
		lines.push_back("\n" + note);
	}
	const String log = BlaziumGamesLogText::last_lines();
	if (!log.is_empty()) {
		lines.push_back("\n" + log);
	}
	return String("\n").join(lines);
}

void BlaziumBugReportForm::_bind_methods() {
	ClassDB::bind_method(D_METHOD("open", "note"), &BlaziumBugReportForm::open, DEFVAL(String()));
	ClassDB::bind_method(D_METHOD("close"), &BlaziumBugReportForm::close);
	ClassDB::bind_method(D_METHOD("is_open"), &BlaziumBugReportForm::is_open);
	ClassDB::bind_method(D_METHOD("set_form_theme", "theme"), &BlaziumBugReportForm::set_form_theme);
	ClassDB::bind_method(D_METHOD("get_form_theme"), &BlaziumBugReportForm::get_form_theme);
	ClassDB::bind_method(D_METHOD("set_pause_game", "pause"), &BlaziumBugReportForm::set_pause_game);
	ClassDB::bind_method(D_METHOD("is_pause_game"), &BlaziumBugReportForm::is_pause_game);
	ClassDB::bind_method(D_METHOD("set_text", "text", "value"), &BlaziumBugReportForm::set_text);
	ClassDB::bind_method(D_METHOD("get_text", "text"), &BlaziumBugReportForm::get_text);

	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "form_theme", PROPERTY_HINT_RESOURCE_TYPE, "Theme"), "set_form_theme", "get_form_theme");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "pause_game"), "set_pause_game", "is_pause_game");
	ADD_GROUP("Texts", "");
	for (int i = 0; i < TEXT_MAX; i++) {
		ADD_PROPERTYI(PropertyInfo(Variant::STRING, FORM_TEXTS[i].property, PROPERTY_HINT_MULTILINE_TEXT), "set_text", "get_text", i);
	}

	ADD_SIGNAL(MethodInfo("closed"));
	ADD_SIGNAL(MethodInfo("finished", PropertyInfo(Variant::DICTIONARY, "result")));

	BIND_ENUM_CONSTANT(TEXT_TITLE);
	BIND_ENUM_CONSTANT(TEXT_HINT);
	BIND_ENUM_CONSTANT(TEXT_PICTURE);
	BIND_ENUM_CONSTANT(TEXT_DETAILS);
	BIND_ENUM_CONSTANT(TEXT_DETAILS_NOTE);
	BIND_ENUM_CONSTANT(TEXT_SEND);
	BIND_ENUM_CONSTANT(TEXT_CANCEL);
	BIND_ENUM_CONSTANT(TEXT_CLOSE);
	BIND_ENUM_CONSTANT(TEXT_SENDING);
	BIND_ENUM_CONSTANT(TEXT_SENT);
	BIND_ENUM_CONSTANT(TEXT_SAVED);
	BIND_ENUM_CONSTANT(TEXT_NO_PICTURE);
	BIND_ENUM_CONSTANT(TEXT_NO_PICTURE_SAVED);
	BIND_ENUM_CONSTANT(TEXT_NO_CONNECTION);
	BIND_ENUM_CONSTANT(TEXT_TOO_MANY_SAVED);
	BIND_ENUM_CONSTANT(TEXT_NOT_AVAILABLE);
	BIND_ENUM_CONSTANT(TEXT_RESTRICTED);
	BIND_ENUM_CONSTANT(TEXT_DELETE_SAVED);
	BIND_ENUM_CONSTANT(TEXT_SAVED_DELETED);
	BIND_ENUM_CONSTANT(TEXT_MAX);
}
