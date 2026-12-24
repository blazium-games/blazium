/**************************************************************************/
/*  autowork_main.cpp                                                     */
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

#include "autowork_main.h"

#include "autowork_config.h"
#include "autowork_doubler.h"
#include "autowork_hook_script.h"
#include "autowork_logger.h"
#include "autowork_runtime_ui.h"
#include "autowork_signal_watcher.h"
#include "autowork_spy.h"
#include "autowork_stubber.h"

#include "core/config/engine.h"
#include "core/config/project_settings.h"
#include "core/io/file_access.h"
#include "core/io/json.h"
#include "core/io/resource_loader.h"
#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "core/object/object.h"
#include "core/object/script_instance.h"
#include "core/object/script_language.h"
#include "core/os/os.h"
#include "core/os/time.h"
#include "scene/main/scene_tree.h"
#include "scene/main/window.h"
#include "servers/display/display_server.h"

#include "modules/gdscript/gdscript.h"

void Autowork::_bind_methods() {
	ClassDB::bind_method(D_METHOD("add_directory", "path", "prefix", "suffix"), &Autowork::add_directory, DEFVAL(""), DEFVAL(""));
	ClassDB::bind_method(D_METHOD("add_script", "path"), &Autowork::add_script);
	ClassDB::bind_method(D_METHOD("set_test", "test_name"), &Autowork::set_test);
	ClassDB::bind_method(D_METHOD("run_tests"), &Autowork::run_tests);
	ClassDB::bind_method(D_METHOD("abort"), &Autowork::abort);
	ClassDB::bind_method(D_METHOD("is_finished"), &Autowork::is_finished);
	ClassDB::bind_method(D_METHOD("is_aborted"), &Autowork::is_aborted);
	ClassDB::bind_method(D_METHOD("set_json_output_path", "path"), &Autowork::set_json_output_path);
	ClassDB::bind_method(D_METHOD("set_xml_output_path", "path"), &Autowork::set_xml_output_path);
	ADD_SIGNAL(MethodInfo("tests_finished"));

	ClassDB::bind_method(D_METHOD("get_test_count"), &Autowork::get_test_count);
	ClassDB::bind_method(D_METHOD("get_assert_count"), &Autowork::get_assert_count);
	ClassDB::bind_method(D_METHOD("get_pass_count"), &Autowork::get_pass_count);
	ClassDB::bind_method(D_METHOD("get_fail_count"), &Autowork::get_fail_count);
	ClassDB::bind_method(D_METHOD("get_pending_count"), &Autowork::get_pending_count);
	ClassDB::bind_method(D_METHOD("get_test_script_count"), &Autowork::get_test_script_count);

	ClassDB::bind_method(D_METHOD("get_test_collector"), &Autowork::get_test_collector);
	ClassDB::bind_method(D_METHOD("get_logger"), &Autowork::get_logger);
	ClassDB::bind_method(D_METHOD("get_doubler"), &Autowork::get_doubler);
	ClassDB::bind_method(D_METHOD("get_spy"), &Autowork::get_spy);
	ClassDB::bind_method(D_METHOD("get_stubber"), &Autowork::get_stubber);
}

Autowork::Autowork() {
	collector.instantiate();
	logger.instantiate();
	doubler.instantiate();
	spy.instantiate();
	stubber.instantiate();
	doubler->set_spy(spy);
	doubler->set_stubber(stubber);
}

Autowork::~Autowork() {
	_remove_error_handler();
	if (!finished) {
		aborted = true;
		finished = true;
		_restore_editor_scripting_if_needed();
	}
}

void Autowork::add_directory(const String &p_path, const String &p_prefix, const String &p_suffix) {
	if (collector.is_valid()) {
		if (!p_prefix.is_empty()) {
			collector->script_prefix = p_prefix;
		}
		if (!p_suffix.is_empty()) {
			collector->script_suffix = p_suffix;
		}
		collector->process_directory(p_path);
	}
}

void Autowork::add_script(const String &p_path) {
	if (collector.is_valid()) {
		collector->add_script(p_path);
	}
}

void Autowork::set_test(const String &p_test_name) {
	if (collector.is_valid()) {
		collector->test_pattern = p_test_name;
	}
}

void Autowork::maybe_place_runtime_ui() {
	AutoworkRuntimeUI::place_if_enabled(this);
}

bool Autowork::has_unit_runner_flags(const List<String> &p_args) {
	for (const String &arg : p_args) {
		if (arg.begins_with("--aw-e2e")) {
			continue;
		}
		if (arg.begins_with("--aw-dir=") || arg.begins_with("-gdir=") ||
				arg.begins_with("--aw-file=") || arg.begins_with("-gtest=") ||
				arg.begins_with("--aw-test=") || arg.begins_with("-gunit_test_name=") ||
				arg.begins_with("--aw-select=") || arg.begins_with("-gselect=") ||
				arg.begins_with("--aw-junit=") || arg.begins_with("-gjunit_xml_file=") ||
				arg.begins_with("--aw-json=") ||
				arg.begins_with("--aw-prefix=") || arg.begins_with("-gprefix=") ||
				arg.begins_with("--aw-suffix=") || arg.begins_with("-gsuffix=") ||
				arg.begins_with("--aw-inner-class=") || arg.begins_with("-ginner_class=") ||
				arg.begins_with("--aw-pre-run=") || arg.begins_with("-gpre_run_script=") ||
				arg.begins_with("--aw-post-run=") || arg.begins_with("-gpost_run_script=") ||
				arg == "--aw-include-subdirs" || arg.begins_with("-ginclude_subdirs") ||
				arg == "--aw-hide-orphans" || arg.begins_with("-ghide_orphans")) {
			return true;
		}
	}
	return false;
}

bool Autowork::has_unit_runner_cli_flags() {
	if (OS::get_singleton() == nullptr) {
		return false;
	}
	return has_unit_runner_flags(OS::get_singleton()->get_cmdline_args());
}

void Autowork::start_from_cli(SceneTree *p_tree) {
	ERR_FAIL_NULL(p_tree);
	ERR_FAIL_NULL(p_tree->get_root());
	Autowork *aw = memnew(Autowork);
	aw->set_name("CLI_AutoworkInstance");
	p_tree->get_root()->add_child(aw);
	aw->maybe_place_runtime_ui();
	aw->run_tests();
}

void Autowork::_restore_editor_scripting_if_needed() {
#ifdef TOOLS_ENABLED
	if (restore_editor_scripting) {
		ScriptServer::set_scripting_enabled(false);
		restore_editor_scripting = false;
	}
#endif
}

bool Autowork::is_aborted() const {
	if (!aborted && abort_after_usec != 0 && OS::get_singleton()) {
		if (OS::get_singleton()->get_ticks_usec() >= abort_after_usec) {
			aborted = true;
		}
	}
	return aborted;
}

void Autowork::abort() {
	if (finished && aborted) {
		return;
	}
	_remove_error_handler();
	aborted = true;
	_restore_editor_scripting_if_needed();
	for (int i = get_child_count() - 1; i >= 0; i--) {
		Node *child = get_child(i);
		if (child) {
			child->queue_free();
		}
	}
	finished = true;
	emit_signal("tests_finished");
}

void Autowork::run_tests() {
	maybe_place_runtime_ui();
	finished = false;
	aborted = false;
	if (collector.is_null() || logger.is_null() || OS::get_singleton() == nullptr) {
		finished = true;
		emit_signal("tests_finished");
		return;
	}
	ERR_FAIL_COND_MSG(collector.is_null(), "collector is null");
	ERR_FAIL_COND_MSG(logger.is_null(), "logger is null");
	OS *os = OS::get_singleton();
	ERR_FAIL_NULL_MSG(os, "OS singleton is null");

#ifdef TOOLS_ENABLED
	restore_editor_scripting = false;
	if (Engine::get_singleton()->is_editor_hint() && !ScriptServer::is_scripting_enabled()) {
		ScriptServer::set_scripting_enabled(true);
		restore_editor_scripting = true;
	}
#endif

	bool dir_overriden = false;
	String junit_path;
	String json_path;
	String pre_run_path;
	String post_run_path;

	String config_file = "";
	if (FileAccess::exists("res://.autoworkconfig.json")) {
		config_file = "res://.autoworkconfig.json";
	} else if (FileAccess::exists("res://.gutconfig.json")) {
		config_file = "res://.gutconfig.json";
	}

	if (!config_file.is_empty()) {
		Ref<AutoworkConfig> loaded_config;
		loaded_config.instantiate();
		loaded_config->load_options(config_file);
		loaded_config->apply_options(this);
		dir_overriden = !collector->get_scripts().is_empty();
	}
	junit_path = xml_output_path;
	json_path = json_output_path;
	pre_run_path = resolved_pre_run_path;
	post_run_path = resolved_post_run_path;

	for (const String &arg : os->get_cmdline_args()) {
		if (arg.begins_with("--aw-dir=") || arg.begins_with("-gdir=")) {
			if (!dir_overriden) {
				collector->clear();
				dir_overriden = true;
			}
			collector->process_directory(_value_after_equals(arg));
		} else if (arg.begins_with("--aw-test=") || arg.begins_with("-gunit_test_name=")) {
			collector->test_pattern = _value_after_equals(arg);
		} else if (arg.begins_with("--aw-select=") || arg.begins_with("-gselect=")) {
			collector->script_pattern = _value_after_equals(arg);
		} else if (arg.begins_with("--aw-file=") || arg.begins_with("-gtest=")) {
			collector->add_script(_value_after_equals(arg));
		} else if (arg.begins_with("--aw-prefix=") || arg.begins_with("-gprefix=")) {
			collector->script_prefix = _value_after_equals(arg);
		} else if (arg.begins_with("--aw-suffix=") || arg.begins_with("-gsuffix=")) {
			collector->script_suffix = _value_after_equals(arg);
		} else if (arg.begins_with("--aw-inner-class=") || arg.begins_with("-ginner_class=")) {
			collector->inner_class_pattern = _value_after_equals(arg);
		} else if (arg.begins_with("--aw-include-subdirs") || arg.begins_with("-ginclude_subdirs")) {
			collector->include_subdirectories = true;
		} else if (arg.begins_with("--aw-junit=") || arg.begins_with("-gjunit_xml_file=")) {
			junit_path = _value_after_equals(arg);
		} else if (arg.begins_with("--aw-json=")) {
			json_path = _value_after_equals(arg);
		} else if (arg.begins_with("--aw-pre-run=") || arg.begins_with("-gpre_run_script=")) {
			pre_run_path = _value_after_equals(arg);
		} else if (arg.begins_with("--aw-post-run=") || arg.begins_with("-gpost_run_script=")) {
			post_run_path = _value_after_equals(arg);
		} else if (arg.begins_with("--aw-hide-orphans") || arg.begins_with("-ghide_orphans")) {
			logger->set_hide_orphans(true);
		}
	}
	resolved_junit_path = junit_path;
	resolved_json_path = json_path;
	resolved_pre_run_path = pre_run_path;
	resolved_post_run_path = post_run_path;
	if (!junit_path.is_empty()) {
		set_xml_output_path(junit_path);
	}
	if (!json_path.is_empty()) {
		set_json_output_path(json_path);
	}

	if (!pre_run_path.is_empty()) {
		Ref<Script> pre_s = ResourceLoader::load(pre_run_path);
		if (pre_s.is_valid()) {
			Ref<AutoworkHookScript> hook;
			hook.instantiate();
			hook->set_script(pre_s);
			hook->call("_run");
			if (hook->should_abort()) {
				print_line("Autowork Main: Aborting tests due to pre-run script abort() call.");
				_restore_editor_scripting_if_needed();
				finished = true;
				emit_signal("tests_finished");
				return;
			}
		}
	}

	Ref<GDScript> gd_proxy_runner;
	gd_proxy_runner.instantiate();
	String code = R"(
extends Object
static func __run_tests__(
	scripts: Array,

	get_test_instance: Callable,
	on_test_over: Callable,

	begin_test: Callable,
	inc_test_count: Callable,
	inc_orphans: Callable,
	end_test: Callable,
	should_abort: Callable,
	yield_frames: bool,
	mark_skipped: Callable,
	set_duration: Callable,
	paint_after: float,
):
	for script: Dictionary in scripts:
		if should_abort.is_valid() and should_abort.call():
			break
		print("Running Script: %s" % script["path"])

		var test_instance: Node = get_test_instance.call(script)
		if test_instance == null:
			continue

		if (test_instance.has_method("_before_all")):
			await test_instance.call("_before_all")

		for test: String in script["tests"]:
			if should_abort.is_valid() and should_abort.call():
				break
			print("\t- %s" % test)

			var is_parameterized: bool = false
			var param_index: int = 0

			if (test_instance.has_method("clear_parameters")):
				test_instance.call("clear_parameters")

			while (true):
				if (test_instance.has_method("set_current_parameter_index")):
					test_instance.call("set_current_parameter_index", param_index)
				if (test_instance.has_method("clear_skipped")):
					test_instance.call("clear_skipped")
				if (test_instance.has_method("clear_signal_emissions")):
					test_instance.call("clear_signal_emissions")
				if (test_instance.has_method("clear_double_state")):
					test_instance.call("clear_double_state")

				var ds: String = ' (param %d)' % param_index if is_parameterized else ""
				begin_test.call(script["path"], test + ds)
				if (!is_parameterized or param_index == 0):
					inc_test_count.call()

				var objects_before: int = 0
				if Engine.has_singleton("Performance"):
					objects_before = int(Engine.get_singleton("Performance").call("get_monitor", 10))
				if (test_instance.has_method("note_orphan_baseline")):
					test_instance.call("note_orphan_baseline")

				var started_usec: int = Time.get_ticks_usec()
				if (test_instance.has_method("_before_each")):
					await test_instance.call("_before_each")

				var skipped_early: bool = test_instance.has_method("is_skipped") and bool(test_instance.call("is_skipped"))
				if (!skipped_early):
					await test_instance.call(test)

				if (test_instance.has_method("_after_each")):
					await test_instance.call("_after_each")

				if (test_instance.has_method("free_all")):
					test_instance.call("free_all")
				if (set_duration.is_valid()):
					set_duration.call(Time.get_ticks_usec() - started_usec)
				if (mark_skipped.is_valid() and test_instance.has_method("is_skipped") and bool(test_instance.call("is_skipped"))):
					mark_skipped.call()

				var objects_after: int = objects_before
				if Engine.has_singleton("Performance"):
					objects_after = int(Engine.get_singleton("Performance").call("get_monitor", 10))
				if (objects_after > objects_before):
					inc_orphans.call(objects_after - objects_before)

				end_test.call()

				if (test_instance.has_method("has_parameters") and test_instance.call("has_parameters")):
					is_parameterized = true
					param_index += 1
					if (param_index >= test_instance.call("get_parameter_count")):
						break
				else:
					break

		if should_abort.is_valid() and should_abort.call():
			if is_instance_valid(test_instance):
				test_instance.queue_free()
			break

		if (test_instance.has_method("_after_all")):
			await test_instance.call("_after_all")

		test_instance.queue_free()

		if yield_frames:
			var tree = Engine.get_main_loop()
			if tree != null and tree.has_signal(&"process_frame"):
				await tree.process_frame
		if paint_after > 0.0 and Engine.get_main_loop() != null:
			await Engine.get_main_loop().create_timer(paint_after).timeout

	on_test_over.call()
)";
	Array scripts = collector->get_scripts();
	if (scripts.is_empty()) {
		_on_test_over();
		return;
	}

	gd_proxy_runner->set_source_code(code);
	Error err = gd_proxy_runner->reload();
	if (err != OK) {
		_on_test_over();
		return;
	}

	Callable get_test_instance = callable_mp(this, &Autowork::_get_test_instance);
	Callable on_test_over = callable_mp(this, &Autowork::_on_test_over);

	AutoworkLogger *logger_ptr = logger.ptr();
	Callable begin_test = callable_mp(logger_ptr, &AutoworkLogger::begin_test);
	Callable inc_test_count = callable_mp(logger_ptr, &AutoworkLogger::inc_test_count);
	Callable inc_orphans = callable_mp(logger_ptr, &AutoworkLogger::inc_orphans);
	Callable end_test = callable_mp(logger_ptr, &AutoworkLogger::end_test);

	Callable should_abort = callable_mp(this, &Autowork::is_aborted);
	Callable mark_skipped = callable_mp(logger_ptr, &AutoworkLogger::mark_current_skipped);
	Callable set_duration = callable_mp(logger_ptr, &AutoworkLogger::set_current_duration_usec);
	// A headless run has nothing to paint, so do not pause: callers read the results right after run_tests().
	const bool headless = DisplayServer::get_singleton() && DisplayServer::get_singleton()->get_name() == "headless";
	runner_script = gd_proxy_runner;
	_install_error_handler();
	gd_proxy_runner->call("__run_tests__", scripts, get_test_instance, on_test_over, begin_test, inc_test_count, inc_orphans, end_test, should_abort, yield_frames, mark_skipped, set_duration, headless ? 0.0 : paint_after);
	if (!yield_frames) {
		runner_script.unref();
	}
}

AutoworkTest *Autowork::_get_test_instance(Dictionary script_info) {
	if (aborted) {
		return nullptr;
	}
	Ref<Script> test_script = script_info["script"];

	print_line(vformat("Running Script: %s", script_info["path"]));

	AutoworkTest *test_instance = Object::cast_to<AutoworkTest>(ClassDB::instantiate(test_script->get_instance_base_type()));
	if (!test_instance) {
		return nullptr;
	}

	test_instance->set_script(test_script);
	if (test_instance->get_script_instance() && test_instance->get_script_instance()->is_placeholder()) {
		ERR_PRINT(vformat("Autowork: test script '%s' is a placeholder in editor mode; enable scripting before run_tests().", script_info["path"]));
		memdelete(test_instance);
		return nullptr;
	}
	test_instance->set_name("TestInstance");
	add_child(test_instance);

	if (test_instance->has_method("set_logger") && logger.is_valid()) {
		test_instance->call("set_logger", logger);
	}
	if (test_instance->has_method("set_doubler") && doubler.is_valid()) {
		test_instance->call("set_doubler", doubler);
	}
	if (test_instance->has_method("set_spy") && spy.is_valid()) {
		test_instance->call("set_spy", spy);
	}
	if (test_instance->has_method("set_stubber") && stubber.is_valid()) {
		test_instance->call("set_stubber", stubber);
	}

	return test_instance;
}

String Autowork::_value_after_equals(const String &p_arg) {
	int eq = p_arg.find("=");
	if (eq < 0) {
		return String();
	}
	return p_arg.substr(eq + 1);
}

void Autowork::_on_script_error(void *p_userdata, const char *p_function, const char *p_file, int p_line, const char *p_error, const char *p_explanation, bool p_editor_notify, ErrorHandlerType p_type) {
	if (p_type != ERR_HANDLER_ERROR && p_type != ERR_HANDLER_SCRIPT) {
		return;
	}
	Autowork *self = static_cast<Autowork *>(p_userdata);
	if (!self || self->errors_do_not_cause_failure || self->logger.is_null()) {
		return;
	}
	String message = vformat("%s:%d %s", p_file ? p_file : "", p_line, p_error ? p_error : "");
	if (p_explanation && p_explanation[0] != '\0') {
		message += String(" ") + p_explanation;
	}
	self->logger->add_fail(message);
	(void)p_function;
	(void)p_editor_notify;
}

void Autowork::_install_error_handler() {
	if (error_handler_installed) {
		return;
	}
	error_handler.errfunc = _on_script_error;
	error_handler.userdata = this;
	add_error_handler(&error_handler);
	error_handler_installed = true;
}

void Autowork::_remove_error_handler() {
	if (!error_handler_installed) {
		return;
	}
	remove_error_handler(&error_handler);
	error_handler_installed = false;
}

void Autowork::_on_test_over() {
	_remove_error_handler();
	if (aborted) {
		_restore_editor_scripting_if_needed();
		finished = true;
		return;
	}
	ERR_FAIL_COND_MSG(logger.is_null(), "logger is null");
	_restore_editor_scripting_if_needed();
	logger->print_summary();

	int hook_exit = -1;
	if (!resolved_post_run_path.is_empty()) {
		Ref<Script> post_s = ResourceLoader::load(resolved_post_run_path);
		if (post_s.is_valid()) {
			Ref<AutoworkHookScript> hook;
			hook.instantiate();
			hook->set_script(post_s);
			hook->call("_run");
			if (hook->has_exit_code()) {
				hook_exit = hook->get_exit_code();
			}
		}
	}
	String junit_p = resolved_junit_path.is_empty() ? xml_output_path : resolved_junit_path;
	if (junit_xml_timestamp && !junit_p.is_empty()) {
		String stamp = Time::get_singleton() ? Time::get_singleton()->get_datetime_string_from_system().replace(":", "-").replace("T", "_") : String();
		if (!stamp.is_empty()) {
			String ext = junit_p.get_extension();
			String base = junit_p.get_basename();
			junit_p = ext.is_empty() ? base + "_" + stamp : base + "_" + stamp + "." + ext;
		}
	}
	if (!junit_p.is_empty()) {
		logger->export_xml(junit_p);
	}
	String json_p = resolved_json_path.is_empty() ? json_output_path : resolved_json_path;
	if (json_p.is_empty()) {
		json_p = "user://autowork_results.json";
	}
	if (!json_p.is_empty()) {
		logger->export_json(json_p);
	}
	finished = true;
	emit_signal("tests_finished");

	if (DisplayServer::get_singleton() && DisplayServer::get_singleton()->get_name() == "headless") {
		SceneTree *tree = SceneTree::get_singleton();
		ERR_FAIL_NULL_MSG(tree, "SceneTree is available.");
		int code = hook_exit >= 0 ? hook_exit : (logger->get_fails() > 0 ? 1 : 0);
		tree->queue_delete(this);
		tree->quit(code);
	}
}
