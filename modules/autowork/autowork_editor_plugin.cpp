/**************************************************************************/
/*  autowork_editor_plugin.cpp                                            */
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

#include "autowork_editor_plugin.h"

#include "autowork_config.h"
#include "autowork_logger.h"
#include "autowork_main.h"

#include "core/io/file_access.h"
#include "core/io/resource_loader.h"
#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "core/object/script_language.h"
#include "editor/editor_interface.h"
#include "editor/editor_node.h"
#include "editor/script/script_editor_plugin.h"
#include "scene/gui/code_edit.h"

void AutoworkEditorPlugin::_bind_methods() {
	ClassDB::bind_method(D_METHOD("_run_tests_pressed"), &AutoworkEditorPlugin::_run_tests_pressed);
	ClassDB::bind_method(D_METHOD("_run_script_pressed"), &AutoworkEditorPlugin::_run_script_pressed);
	ClassDB::bind_method(D_METHOD("_run_test_pressed"), &AutoworkEditorPlugin::_run_test_pressed);
	ClassDB::bind_method(D_METHOD("_rerun_pressed"), &AutoworkEditorPlugin::_rerun_pressed);
}

AutoworkEditorPlugin::AutoworkEditorPlugin() {
	main_panel = memnew(VBoxContainer);
	main_panel->set_v_size_flags(Control::SIZE_EXPAND_FILL);
	main_panel->set_h_size_flags(Control::SIZE_EXPAND_FILL);

	HBoxContainer *toolbar = memnew(HBoxContainer);
	main_panel->add_child(toolbar);

	run_button = memnew(Button);
	run_button->set_text("Run All Tests");
	run_button->connect("pressed", callable_mp(this, &AutoworkEditorPlugin::_run_tests_pressed));
	toolbar->add_child(run_button);

	run_script_button = memnew(Button);
	run_script_button->set_text("Run Script");
	run_script_button->connect("pressed", callable_mp(this, &AutoworkEditorPlugin::_run_script_pressed));
	toolbar->add_child(run_script_button);

	run_test_button = memnew(Button);
	run_test_button->set_text("Run Test");
	run_test_button->connect("pressed", callable_mp(this, &AutoworkEditorPlugin::_run_test_pressed));
	toolbar->add_child(run_test_button);

	rerun_button = memnew(Button);
	rerun_button->set_text("Rerun");
	rerun_button->connect("pressed", callable_mp(this, &AutoworkEditorPlugin::_rerun_pressed));
	toolbar->add_child(rerun_button);

	output_log = memnew(RichTextLabel);
	output_log->set_v_size_flags(Control::SIZE_EXPAND_FILL);
	output_log->set_h_size_flags(Control::SIZE_EXPAND_FILL);
	output_log->set_use_bbcode(true);
	output_log->set_scroll_follow(true);
	output_log->set_selection_enabled(true);

	main_panel->add_child(output_log);

	add_blazium_window("Autowork", "Autowork", main_panel);
}

AutoworkEditorPlugin::~AutoworkEditorPlugin() {
	if (main_panel) {
		remove_blazium_item("Autowork", "Autowork");
		memdelete(main_panel);
		main_panel = nullptr;
	}
}

void AutoworkEditorPlugin::_set_buttons_disabled(bool p_disabled) {
	if (run_button) {
		run_button->set_disabled(p_disabled);
	}
	if (run_script_button) {
		run_script_button->set_disabled(p_disabled);
	}
	if (run_test_button) {
		run_test_button->set_disabled(p_disabled);
	}
	if (rerun_button) {
		rerun_button->set_disabled(p_disabled);
	}
}

String AutoworkEditorPlugin::_current_script_path() const {
	EditorInterface *editor = EditorInterface::get_singleton();
	if (!editor) {
		return String();
	}
	ScriptEditor *script_editor = editor->get_script_editor();
	if (!script_editor) {
		return String();
	}
	Variant current = script_editor->call(SNAME("get_current_script"));
	Ref<Script> current_script = current;
	if (current_script.is_null()) {
		return String();
	}
	return current_script->get_path();
}

String AutoworkEditorPlugin::_test_at_caret(const String &p_path) const {
	EditorInterface *editor = EditorInterface::get_singleton();
	if (!editor) {
		return String();
	}
	ScriptEditor *script_editor = editor->get_script_editor();
	if (!script_editor) {
		return String();
	}
	int caret_line = 0;
	Variant current_editor = script_editor->call(SNAME("get_current_editor"));
	Object *editor_object = current_editor;
	if (editor_object && editor_object->has_method("get_base_editor")) {
		Object *code_edit = editor_object->call("get_base_editor");
		if (code_edit && code_edit->has_method("get_caret_line")) {
			caret_line = code_edit->call("get_caret_line");
		}
	}
	Ref<Script> loaded_script = ResourceLoader::load(p_path);
	if (loaded_script.is_null()) {
		return String();
	}
	List<MethodInfo> methods;
	loaded_script->get_script_method_list(&methods);
	int best_line = -1;
	String best_name;
	const int caret_one_based = caret_line + 1;
	for (const MethodInfo &method : methods) {
		if (!String(method.name).begins_with("test_")) {
			continue;
		}
		int line = loaded_script->get_member_line(method.name);
		if (line > 0 && line <= caret_one_based && line >= best_line) {
			best_line = line;
			best_name = method.name;
		}
	}
	return best_name;
}

void AutoworkEditorPlugin::_prepare_runner(Autowork *p_runner) {
	if (p_runner->get_logger().is_valid()) {
		p_runner->get_logger()->set_output_ui(output_log);
	}
	p_runner->set_yield_frames(true);
	String config_file;
	if (FileAccess::exists("res://.autoworkconfig.json")) {
		config_file = "res://.autoworkconfig.json";
	} else if (FileAccess::exists("res://.gutconfig.json")) {
		config_file = "res://.gutconfig.json";
	}
	if (!config_file.is_empty()) {
		Ref<AutoworkConfig> config;
		config.instantiate();
		config->load_options(config_file);
		config->apply_options(p_runner);
		Color background = Color::html(p_runner->get_background_color());
		if (main_panel) {
			main_panel->add_theme_color_override("font_color", background.get_luminance() > 0.5 ? Color(0, 0, 0) : Color(1, 1, 1));
		}
		if (output_log) {
			output_log->add_theme_color_override("default_color", background.get_luminance() > 0.5 ? Color(0, 0, 0) : Color(1, 1, 1));
		}
	}
}

void AutoworkEditorPlugin::_run_tests_pressed() {
	if (run_button->is_disabled()) {
		return;
	}
	last_script = String();
	last_test = String();
	output_log->clear();
	output_log->append_text("[b]Initializing Autowork Tests...[/b]\n");
	_set_buttons_disabled(true);
	callable_mp(this, &AutoworkEditorPlugin::_start_tests).call_deferred();
}

void AutoworkEditorPlugin::_run_script_pressed() {
	last_script = _current_script_path();
	last_test = String();
	if (last_script.is_empty()) {
		output_log->append_text("No script is open.\n");
		return;
	}
	output_log->clear();
	_set_buttons_disabled(true);
	callable_mp(this, &AutoworkEditorPlugin::_start_tests).call_deferred();
}

void AutoworkEditorPlugin::_run_test_pressed() {
	last_script = _current_script_path();
	last_test = _test_at_caret(last_script);
	if (last_script.is_empty() || last_test.is_empty()) {
		output_log->append_text("No test method is at the caret.\n");
		return;
	}
	output_log->clear();
	_set_buttons_disabled(true);
	callable_mp(this, &AutoworkEditorPlugin::_start_tests).call_deferred();
}

void AutoworkEditorPlugin::_rerun_pressed() {
	output_log->clear();
	_set_buttons_disabled(true);
	callable_mp(this, &AutoworkEditorPlugin::_start_tests).call_deferred();
}

void AutoworkEditorPlugin::_start_tests() {
	Autowork *aw = memnew(Autowork);
	EditorNode::get_singleton()->add_child(aw);
	_prepare_runner(aw);
	if (!last_script.is_empty()) {
		if (aw->get_test_collector().is_valid()) {
			aw->get_test_collector()->clear();
		}
		aw->add_script(last_script);
		if (!last_test.is_empty()) {
			aw->set_test(last_test);
		}
	} else if (aw->get_test_script_count() == 0) {
		aw->add_directory("res://");
	}
	aw->connect("tests_finished", callable_mp(this, &AutoworkEditorPlugin::_on_tests_finished).bind(aw));
	aw->run_tests();
}

void AutoworkEditorPlugin::_on_tests_finished(Autowork *p_runner) {
	_set_buttons_disabled(false);
	if (p_runner && p_runner->is_inside_tree()) {
		p_runner->queue_free();
	}
}

#endif // TOOLS_ENABLED
