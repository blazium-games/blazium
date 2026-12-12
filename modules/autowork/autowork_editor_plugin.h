/**************************************************************************/
/*  autowork_editor_plugin.h                                              */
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

#include "core/string/ustring.h"
#include "editor/plugins/editor_plugin.h"
#include "scene/gui/box_container.h"
#include "scene/gui/button.h"
#include "scene/gui/rich_text_label.h"

class Autowork;

class AutoworkEditorPlugin : public EditorPlugin {
	GDCLASS(AutoworkEditorPlugin, EditorPlugin);

	VBoxContainer *main_panel;
	Button *run_button;
	Button *run_script_button;
	Button *run_test_button;
	Button *rerun_button;
	RichTextLabel *output_log;
	String last_script;
	String last_test;

	void _run_tests_pressed();
	void _run_script_pressed();
	void _run_test_pressed();
	void _rerun_pressed();
	void _start_tests();
	void _prepare_runner(Autowork *p_runner);
	void _set_buttons_disabled(bool p_disabled);
	String _current_script_path() const;
	String _test_at_caret(const String &p_path) const;
	void _on_tests_finished(Autowork *p_runner);

protected:
	static void _bind_methods();

public:
	virtual String get_plugin_name() const override { return "Autowork"; }
	bool has_main_screen() const override { return false; }

	AutoworkEditorPlugin();
	~AutoworkEditorPlugin();
};

#endif // TOOLS_ENABLED
