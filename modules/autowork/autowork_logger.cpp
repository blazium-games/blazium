/**************************************************************************/
/*  autowork_logger.cpp                                                   */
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

#include "autowork_logger.h"

#include "core/config/engine.h"
#include "core/io/file_access.h"
#include "core/io/json.h"
#include "core/object/class_db.h"
#include "core/os/os.h"
#include "core/string/string_name.h"
#include "core/templates/hash_map.h"

void AutoworkLogger::_bind_methods() {
	ClassDB::bind_method(D_METHOD("add_pass", "message"), &AutoworkLogger::add_pass);
	ClassDB::bind_method(D_METHOD("add_fail", "message"), &AutoworkLogger::add_fail);
	ClassDB::bind_method(D_METHOD("add_warning", "message"), &AutoworkLogger::add_warning);
	ClassDB::bind_method(D_METHOD("inc_orphans", "count"), &AutoworkLogger::inc_orphans);
	ClassDB::bind_method(D_METHOD("inc_test_count"), &AutoworkLogger::inc_test_count);
	ClassDB::bind_method(D_METHOD("print_summary"), &AutoworkLogger::print_summary);
	ClassDB::bind_method(D_METHOD("export_json", "file_path"), &AutoworkLogger::export_json);
	ClassDB::bind_method(D_METHOD("export_xml", "file_path"), &AutoworkLogger::export_xml);
}

AutoworkLogger::AutoworkLogger() {
}

AutoworkLogger::~AutoworkLogger() {
}

void AutoworkLogger::begin_test(const StringName &p_script, const StringName &p_method) {
	if (current_test.script_name != p_script && log_level >= 1) {
		print_log(vformat("\n[b]=== Script: %s ===[/b]", p_script));
	}

	current_test.script_name = p_script;
	current_test.method_name = p_method;
	current_test.passes = 0;
	current_test.fails = 0;
	current_test.orphans = 0;
	current_test.skipped = false;
	current_test.duration_usec = 0;
	current_test.fail_messages.clear();

	if (log_level >= 1) {
		print_log(vformat("  [b]%s[/b]", p_method));
	}
}

void AutoworkLogger::end_test() {
	test_results.push_back(current_test);
	current_test.script_name = StringName();
	current_test.method_name = StringName();
	current_test.passes = 0;
	current_test.fails = 0;
	current_test.orphans = 0;
	current_test.skipped = false;
	current_test.duration_usec = 0;
	current_test.fail_messages.clear();
}

void AutoworkLogger::set_output_ui(Object *p_ui) {
	output_ui = p_ui;
}

void AutoworkLogger::print_log(const String &p_msg, bool p_error) {
	String bbmsg = p_msg;
	String console_msg = p_msg;

	// UI bbcode formatting
	if (!disable_colors && (p_error || p_msg.contains("[FAIL]"))) {
		bbmsg = "[color=red]" + p_msg + "[/color]";
		console_msg = "\033[31;1m" + p_msg + "\033[0m";
	} else if (!disable_colors && p_msg.contains("[PASS]")) {
		bbmsg = "[color=green]" + p_msg + "[/color]";
		console_msg = "\033[32;1m" + p_msg + "\033[0m";
	} else if (!disable_colors && (p_msg.contains("[WARN]") || p_msg.contains("[PENDING]"))) {
		bbmsg = "[color=yellow]" + p_msg + "[/color]";
		console_msg = "\033[33;1m" + p_msg + "\033[0m";
	}

	if (p_error) {
		print_error(p_msg); // Error stream gets plain text natively
	} else {
		// Drop the literal [b] from script titles on console
		console_msg = console_msg.replace("[b]", "\033[1m").replace("[/b]", "\033[0m");
		print_line(console_msg);
	}

	StringName ui_method;
	if (output_ui && output_ui->has_method("append_text")) {
		ui_method = "append_text";
	} else if (output_ui && output_ui->has_method("add_text")) {
		ui_method = "add_text";
	}
	if (ui_method != StringName()) {
		if (Engine::get_singleton() && Engine::get_singleton()->is_editor_hint()) {
			output_ui->call_deferred(ui_method, bbmsg + "\n");
		} else {
			output_ui->call(ui_method, bbmsg + "\n");
		}
	}
}

void AutoworkLogger::add_pass(const String &p_message) {
	passes++;
	current_test.passes++;
	if (log_level >= 2) {
		print_log(vformat("\t\t[PASS] %s", p_message));
	}
}

void AutoworkLogger::add_fail(const String &p_message) {
	fails++;
	current_test.fails++;
	current_test.fail_messages.push_back(p_message);
	if (log_level >= 0) {
		print_log(vformat("\t\t[FAIL] %s", p_message), true);
	}
}

void AutoworkLogger::add_warning(const String &p_message) {
	warnings++;
	print_log(vformat("\t\t[WARN] %s", p_message));
}

void AutoworkLogger::add_pending(const String &p_message) {
	pending++;
	if (log_level >= 1) {
		print_log(vformat("\t\t[PENDING] %s", p_message));
	}
}

void AutoworkLogger::mark_current_skipped() {
	if (!current_test.skipped) {
		skipped_count++;
	}
	current_test.skipped = true;
}

void AutoworkLogger::set_current_duration_usec(uint64_t p_usec) {
	current_test.duration_usec = p_usec;
}

void AutoworkLogger::inc_orphans(int p_count) {
	orphans += p_count;
	current_test.orphans += p_count;
}

void AutoworkLogger::inc_test_count() {
	test_count++;
}

void AutoworkLogger::print_summary() {
	print_log("\n=================================");
	print_log("AUTOWORK TEST SUMMARY");
	print_log(vformat("Tests Run: %d", test_count));
	print_log(vformat("Passing Asserts: %d", passes));
	if (fails > 0) {
		print_log(vformat("Failing Asserts: %d", fails));
	} else {
		print_log("Failing Asserts: None!");
	}
	if (warnings > 0) {
		print_log(vformat("Warnings: %d", warnings));
	}
	if (!hide_orphans && orphans > 0) {
		print_log(vformat("Orphaned Objects: %d", orphans));
	}
	print_log("=================================\n");
}

bool AutoworkLogger::export_json(const String &p_file_path) {
	Dictionary root;
	root["test_count"] = get_test_count();
	root["pass_count"] = get_passes();
	root["fail_count"] = get_fails();
	root["warning_count"] = get_warnings();
	root["orphan_count"] = get_orphans();
	root["pending_count"] = get_pending();
	root["skipped_count"] = get_skipped();

	const Vector<AutoworkTestMethodResult> &results = get_test_results();

	// Group by script
	HashMap<StringName, Array> script_map;
	for (int i = 0; i < results.size(); i++) {
		const AutoworkTestMethodResult &res = results[i];
		Dictionary t_dict;
		t_dict["name"] = res.method_name;
		t_dict["passes"] = res.passes;
		t_dict["fails"] = res.fails;
		t_dict["orphans"] = res.orphans;
		t_dict["skipped"] = res.skipped;
		t_dict["time"] = double(res.duration_usec) / 1000000.0;

		Array errors_arr;
		for (int k = 0; k < res.fail_messages.size(); k++) {
			errors_arr.push_back(res.fail_messages[k]);
		}
		t_dict["errors"] = errors_arr;
		if (!script_map.has(res.script_name)) {
			script_map.insert(res.script_name, Array());
		}
		script_map[res.script_name].push_back(t_dict);
	}

	Array scripts_arr;
	for (const KeyValue<StringName, Array> &E : script_map) {
		Dictionary s_dict;
		s_dict["name"] = E.key;
		s_dict["tests"] = E.value;
		scripts_arr.push_back(s_dict);
	}
	root["scripts"] = scripts_arr;

	Ref<FileAccess> file = FileAccess::open(p_file_path, FileAccess::WRITE);
	if (file.is_null()) {
		ERR_PRINT("AutoworkLogger: Cannot open path for writing: " + p_file_path);
		return false;
	}

	file->store_string(JSON::stringify(root, "  "));

	return true;
}

bool AutoworkLogger::export_xml(const String &p_file_path) {
	if (p_file_path.is_empty()) {
		return false;
	}

	Ref<FileAccess> file = FileAccess::open(p_file_path, FileAccess::WRITE);
	if (file.is_null()) {
		ERR_PRINT("AutoworkLogger: Cannot open path for writing: " + p_file_path);
		return false;
	}

	const int total_tests = get_test_count();
	const int total_failures = get_fails();
	const Vector<AutoworkTestMethodResult> &results = get_test_results();

	file->store_string("<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n");
	file->store_string(vformat("<testsuites name=\"AutoworkTests\" failures=\"%d\" tests=\"%d\">\n", total_failures, total_tests));

	HashMap<StringName, Vector<const AutoworkTestMethodResult *>> script_map;
	for (int i = 0; i < results.size(); i++) {
		script_map[results[i].script_name].push_back(&results[i]);
	}

	for (const KeyValue<StringName, Vector<const AutoworkTestMethodResult *>> &E : script_map) {
		int suite_fails = 0;
		int suite_skipped = 0;
		double suite_time = 0.0;
		for (int i = 0; i < E.value.size(); i++) {
			suite_fails += E.value[i]->fails;
			if (E.value[i]->skipped) {
				suite_skipped++;
			}
			suite_time += double(E.value[i]->duration_usec) / 1000000.0;
		}
		file->store_string(_xml_indent(1) + vformat("<testsuite name=\"%s\" tests=\"%d\" failures=\"%d\" skipped=\"%d\" time=\"%.6f\">\n", _xml_escape(String(E.key)), E.value.size(), suite_fails, suite_skipped, suite_time));
		for (int i = 0; i < E.value.size(); i++) {
			const AutoworkTestMethodResult *res = E.value[i];
			const int assertions = res->passes + res->fails;
			const String status = res->skipped ? "skipped" : (res->fails > 0 ? "fail" : "pass");
			const double case_time = double(res->duration_usec) / 1000000.0;
			file->store_string(_xml_indent(2) + vformat("<testcase name=\"%s\" assertions=\"%d\" status=\"%s\" classname=\"%s\" time=\"%.6f\"", _xml_escape(String(res->method_name)), assertions, status, _xml_escape(String(res->script_name)), case_time));
			if (res->skipped) {
				file->store_string(">\n");
				file->store_string(_xml_indent(3) + "<skipped/>\n");
				file->store_string(_xml_indent(2) + "</testcase>\n");
			} else if (res->fails > 0) {
				file->store_string(">\n");
				String messages;
				for (int k = 0; k < res->fail_messages.size(); k++) {
					if (k > 0) {
						messages += "\n";
					}
					messages += res->fail_messages[k];
				}
				messages = messages.replace("]]>", "]]]]><![CDATA[>");
				file->store_string(_xml_indent(3) + vformat("<failure message=\"%s\"><![CDATA[%s]]></failure>\n", _xml_escape(messages.get_slice("\n", 0)), messages));
				file->store_string(_xml_indent(2) + "</testcase>\n");
			} else {
				file->store_string("/>\n");
			}
		}
		file->store_string(_xml_indent(1) + "</testsuite>\n");
	}

	file->store_string("</testsuites>\n");

	return true;
}

String AutoworkLogger::_xml_indent(int p_level) {
	return String("  ").repeat(p_level);
}

String AutoworkLogger::_xml_escape(const String &p_text) {
	return p_text.replace("&", "&amp;").replace("<", "&lt;").replace(">", "&gt;").replace("\"", "&quot;");
}
