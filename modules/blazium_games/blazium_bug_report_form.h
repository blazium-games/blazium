/**************************************************************************/
/*  blazium_bug_report_form.h                                             */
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

#pragma once

#include "core/io/image.h"
#include "scene/main/canvas_layer.h"
#include "scene/resources/theme.h"

class Button;
class CheckBox;
class Control;
class Label;
class PanelContainer;
class ScrollContainer;
class TextEdit;
class TextureRect;
class VBoxContainer;

// A ready "Report a bug" form on top of BlaziumGames.report_bug. The Godot plugin has the class BlaziumBugForm, so this
// one has another name.
class BlaziumBugReportForm : public CanvasLayer {
	GDCLASS(BlaziumBugReportForm, CanvasLayer);

public:
	enum FormText {
		TEXT_TITLE,
		TEXT_HINT,
		TEXT_PICTURE,
		TEXT_DETAILS,
		TEXT_DETAILS_NOTE,
		TEXT_SEND,
		TEXT_CANCEL,
		TEXT_CLOSE,
		TEXT_SENDING,
		TEXT_SENT,
		TEXT_SAVED,
		TEXT_NO_PICTURE,
		TEXT_NO_PICTURE_SAVED,
		TEXT_NO_CONNECTION,
		TEXT_TOO_MANY_SAVED,
		TEXT_NOT_AVAILABLE,
		TEXT_RESTRICTED,
		TEXT_DELETE_SAVED,
		TEXT_SAVED_DELETED,
		TEXT_MAX,
	};

private:
	enum State {
		STATE_CLOSED,
		STATE_TAKING_PICTURE,
		STATE_OPEN,
		STATE_SENDING,
		STATE_DONE,
	};

	State state = STATE_CLOSED;
	String texts[TEXT_MAX];
	Ref<Theme> form_theme;
	bool pause_game = true;
	bool was_paused = false;
	bool picture_lost = false;
	String note;
	Ref<Image> picture;

	Control *root = nullptr;
	PanelContainer *panel = nullptr;
	ScrollContainer *fields = nullptr;
	TextEdit *message = nullptr;
	TextureRect *preview = nullptr;
	CheckBox *picture_box = nullptr;
	CheckBox *details_box = nullptr;
	Label *status = nullptr;
	Button *delete_button = nullptr;
	Button *cancel_button = nullptr;
	Button *send_button = nullptr;

	void _on_frame_drawn();
	void _show_form();
	void _build();
	void _update_layout();
	Label *_make_label(const String &p_name);
	Button *_make_button(const String &p_name, FormText p_text, const Callable &p_pressed);
	CheckBox *_make_check(VBoxContainer *p_column, const String &p_name, FormText p_text);
	void _update_delete_button();
	void _on_picture_toggled(bool p_on);
	void _on_message_input(const Ref<InputEvent> &p_event);
	void _on_send_pressed();
	void _on_delete_pressed();
	void _send();
	void _on_answer(const Dictionary &p_result);
	void _stop_listening();
	void _fail(const String &p_text);
	String _technical_details() const;

protected:
	void _notification(int p_what);
	virtual void input(const Ref<InputEvent> &p_event) override;
	static void _bind_methods();

public:
	// For the tests: opens at once with this picture.
	void open_with_picture(const Ref<Image> &p_picture, const String &p_note = String());
	static String failure_text(const Dictionary &p_result);

	void open(const String &p_note = String());
	void close();
	bool is_open() const { return state != STATE_CLOSED; }

	void set_form_theme(const Ref<Theme> &p_theme);
	Ref<Theme> get_form_theme() const { return form_theme; }
	void set_pause_game(bool p_pause) { pause_game = p_pause; }
	bool is_pause_game() const { return pause_game; }
	void set_text(FormText p_text, const String &p_value);
	String get_text(FormText p_text) const;

	BlaziumBugReportForm();
};

VARIANT_ENUM_CAST(BlaziumBugReportForm::FormText);
