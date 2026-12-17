/**************************************************************************/
/*  autowork_config.cpp                                                   */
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

#include "autowork_config.h"

#include "core/io/file_access.h"
#include "core/io/json.h"
#include "core/object/class_db.h"

void AutoworkConfig::_bind_methods() {
	ClassDB::bind_method(D_METHOD("load_options", "file_path"), &AutoworkConfig::load_options);
	ClassDB::bind_method(D_METHOD("write_options", "file_path"), &AutoworkConfig::write_options);
	ClassDB::bind_method(D_METHOD("apply_options", "runner"), &AutoworkConfig::apply_options);
	ClassDB::bind_method(D_METHOD("get_options"), &AutoworkConfig::get_options);
	ClassDB::bind_method(D_METHOD("set_options", "options"), &AutoworkConfig::set_options);
}

AutoworkConfig::AutoworkConfig() {
	options["background_color"] = "262626ff"; // Color(.15, .15, .15, 1).to_html()
	options["config_file"] = "res://.autoworkconfig.json";
	options["dirs"] = Array();
	options["disable_colors"] = false;
	options["double_strategy"] = "SCRIPT_ONLY";
	options["errors_do_not_cause_failure"] = false;
	options["hide_orphans"] = false;
	options["include_subdirs"] = false;
	options["inner_class"] = "";
	options["junit_xml_file"] = "";
	options["junit_xml_timestamp"] = false;
	options["log_level"] = 1;
	options["paint_after"] = 0.1;
	options["post_run_script"] = "";
	options["pre_run_script"] = "";
	options["prefix"] = "test_";
	options["selected"] = "";
	options["suffix"] = ".gd";
	options["tests"] = Array();
	options["unit_test_name"] = "";
}

AutoworkConfig::~AutoworkConfig() {}

void AutoworkConfig::load_options(const String &p_file_path) {
	if (!FileAccess::exists(p_file_path)) {
		return;
	}

	Ref<FileAccess> f = FileAccess::open(p_file_path, FileAccess::READ);
	if (f.is_null()) {
		return;
	}

	String json_text = f->get_as_text();
	Ref<JSON> json;
	json.instantiate();
	Error err = json->parse(json_text);
	if (err == OK) {
		Variant results = json->get_data();
		if (results.get_type() == Variant::DICTIONARY) {
			Dictionary loaded = results;
			Array keys = loaded.keys();
			for (int i = 0; i < keys.size(); i++) {
				String k = keys[i];
				if (options.has(k)) {
					options[k] = loaded[k];
				}
			}
		}
	}
}

void AutoworkConfig::write_options(const String &p_file_path) {
	String content = JSON::stringify(options, "  ");
	Ref<FileAccess> f = FileAccess::open(p_file_path, FileAccess::WRITE);
	if (f.is_valid()) {
		f->store_string(content);
	}
}

void AutoworkConfig::apply_options(Autowork *p_runner) {
	if (!p_runner) {
		return;
	}

	Ref<AutoworkCollector> collector = p_runner->get_test_collector();
	if (collector.is_valid()) {
		if (options.has("include_subdirs")) {
			collector->set_include_subdirectories(bool(options["include_subdirs"]));
		}
		if (options.has("prefix")) {
			collector->set_script_prefix(options["prefix"]);
		}
		if (options.has("suffix")) {
			collector->set_script_suffix(options["suffix"]);
		}
		if (options.has("selected") && !String(options["selected"]).is_empty()) {
			collector->script_pattern = options["selected"];
		}
		if (options.has("inner_class")) {
			collector->inner_class_pattern = options["inner_class"];
		}
	}

	if (p_runner->get_logger().is_valid()) {
		if (options.has("hide_orphans")) {
			p_runner->get_logger()->set_hide_orphans(bool(options["hide_orphans"]));
		}
		if (options.has("log_level")) {
			p_runner->get_logger()->set_log_level(int(options["log_level"]));
		}
		if (options.has("disable_colors")) {
			p_runner->get_logger()->set_disable_colors(bool(options["disable_colors"]));
		}
	}
	if (p_runner->get_doubler().is_valid() && options.has("double_strategy")) {
		String strategy = options["double_strategy"];
		p_runner->get_doubler()->set_include_native(strategy == "INCLUDE_NATIVE");
	}
	if (options.has("errors_do_not_cause_failure")) {
		p_runner->set_errors_do_not_cause_failure(bool(options["errors_do_not_cause_failure"]));
	}
	if (options.has("junit_xml_timestamp")) {
		p_runner->set_junit_xml_timestamp(bool(options["junit_xml_timestamp"]));
	}
	if (options.has("paint_after")) {
		p_runner->set_paint_after(double(options["paint_after"]));
	}
	if (options.has("background_color")) {
		p_runner->set_background_color(options["background_color"]);
	}
	if (options.has("pre_run_script")) {
		p_runner->set_pre_run_script(options["pre_run_script"]);
	}
	if (options.has("post_run_script")) {
		p_runner->set_post_run_script(options["post_run_script"]);
	}
	if (options.has("junit_xml_file")) {
		const String junit = options["junit_xml_file"];
		if (!junit.is_empty()) {
			p_runner->set_xml_output_path(junit);
		}
	}
	if (options.has("unit_test_name")) {
		const String name = options["unit_test_name"];
		if (!name.is_empty()) {
			p_runner->set_test(name);
		}
	}

	bool discover = !collector.is_valid() || collector->get_scripts().is_empty();
	if (discover && options.has("dirs")) {
		Array dirs = options["dirs"];
		String prefix = options["prefix"];
		String suffix = options["suffix"];
		for (int i = 0; i < dirs.size(); i++) {
			p_runner->add_directory(dirs[i], prefix, suffix);
		}
	}

	if (discover && options.has("tests")) {
		Array tests = options["tests"];
		for (int i = 0; i < tests.size(); i++) {
			p_runner->add_script(tests[i]);
		}
	}
}
