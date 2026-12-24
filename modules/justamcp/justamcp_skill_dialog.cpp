/**************************************************************************/
/*  justamcp_skill_dialog.cpp                                             */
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

#include "justamcp_skill_dialog.h"

#include "core/config/project_settings.h"
#include "core/io/file_access.h"
#include "core/io/json.h"
#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "core/object/worker_thread_pool.h"
#include "core/os/os.h"

struct JustAMCPSkillCliTaskData {
	ObjectID target_id;
	StringName callback;
	PackedStringArray args;
	String op;
};

static void _skill_cli_worker(void *p_userdata) {
	JustAMCPSkillCliTaskData *task = static_cast<JustAMCPSkillCliTaskData *>(p_userdata);
	if (!task) {
		return;
	}
	Dictionary res = JustAMCPSkillDialog::run_skill_cli_sync(task->args);
	res["op"] = task->op;
	Object *obj = ObjectDB::get_instance(task->target_id);
	if (obj) {
		obj->call_deferred(task->callback, res);
	}
	memdelete(task);
}

String JustAMCPSkillDialog::resolve_cli_binary() {
	const String env_bin = OS::get_singleton()->get_environment("BLAZIUM_CLI");
	if (!env_bin.is_empty() && FileAccess::exists(env_bin)) {
		return env_bin;
	}
#ifdef WINDOWS_ENABLED
	return "blazium-cli.exe";
#else
	return "blazium-cli";
#endif
}

Dictionary JustAMCPSkillDialog::run_skill_cli_sync(const PackedStringArray &p_args) {
	Dictionary out;
	out["ok"] = false;
	const String bin = resolve_cli_binary();
	List<String> args;
	for (int i = 0; i < p_args.size(); i++) {
		args.push_back(p_args[i]);
	}
	String pipe;
	int exit_code = -1;
	Error err = OS::get_singleton()->execute(bin, args, &pipe, &exit_code, true);
	out["binary"] = bin;
	out["exit_code"] = exit_code;
	out["raw_output"] = pipe;
	if (err != OK) {
		out["cli_missing"] = true;
		out["error"] = vformat("Could not execute '%s' (err %d). Ensure blazium-cli is installed on PATH or set BLAZIUM_CLI.", bin, int(err));
		return out;
	}
	JSON json;
	if (json.parse(pipe.strip_edges()) == OK && json.get_data().get_type() == Variant::DICTIONARY) {
		Dictionary parsed = json.get_data();
		parsed["exit_code"] = exit_code;
		if (!parsed.has("ok")) {
			parsed["ok"] = (exit_code == 0);
		}
		return parsed;
	}
	out["ok"] = (exit_code == 0);
	if (exit_code != 0) {
		out["error"] = pipe.strip_edges().is_empty() ? vformat("blazium-cli exited with code %d.", exit_code) : pipe.strip_edges();
	}
	return out;
}

void JustAMCPMcpSetupDialog::_bind_methods() {
	ClassDB::bind_method(D_METHOD("_on_cli_finished", "result"), &JustAMCPMcpSetupDialog::_on_cli_finished);
}

JustAMCPMcpSetupDialog::JustAMCPMcpSetupDialog() {
	set_title("Configure AI Agent MCP Connection");
	set_min_size(Size2(540, 320));

	VBoxContainer *vbox = memnew(VBoxContainer);
	add_child(vbox);

	HBoxContainer *row = memnew(HBoxContainer);
	vbox->add_child(row);

	Label *transport_lbl = memnew(Label);
	transport_lbl->set_text("Transport:");
	row->add_child(transport_lbl);

	transport_option = memnew(OptionButton);
	transport_option->add_item("stdio (blazium-cli mcp Code-Mode)", 0);
	transport_option->add_item("http (Direct Editor JustAMCP)", 1);
	row->add_child(transport_option);

	Label *scope_lbl = memnew(Label);
	scope_lbl->set_text("Scope:");
	row->add_child(scope_lbl);

	scope_option = memnew(OptionButton);
	scope_option->add_item("project", 0);
	scope_option->add_item("global", 1);
	row->add_child(scope_option);

	HBoxContainer *actions = memnew(HBoxContainer);
	vbox->add_child(actions);

	apply_button = memnew(Button);
	apply_button->set_text("Apply MCP Setup");
	apply_button->connect("pressed", callable_mp(this, &JustAMCPMcpSetupDialog::_on_apply_pressed));
	actions->add_child(apply_button);

	remove_button = memnew(Button);
	remove_button->set_text("Remove MCP Entry");
	remove_button->connect("pressed", callable_mp(this, &JustAMCPMcpSetupDialog::_on_remove_pressed));
	actions->add_child(remove_button);

	status_label = memnew(Label);
	status_label->set_text("Select transport and scope, then apply.");
	vbox->add_child(status_label);

	output_preview = memnew(TextEdit);
	output_preview->set_editable(false);
	output_preview->set_v_size_flags(Control::SIZE_EXPAND_FILL);
	vbox->add_child(output_preview);
}

void JustAMCPMcpSetupDialog::open_for_agent(const String &p_agent_id, const String &p_default_scope) {
	target_agent = p_agent_id;
	set_title("Configure MCP for " + p_agent_id);
	scope_option->select(p_default_scope == "global" ? 1 : 0);
	status_label->set_text("Ready to configure MCP for " + p_agent_id + ".");
	output_preview->set_text("");
	popup_centered();
}

void JustAMCPMcpSetupDialog::_run_cli_async(const PackedStringArray &p_args, const String &p_action_label) {
	apply_button->set_disabled(true);
	remove_button->set_disabled(true);
	status_label->set_text(p_action_label + "...");
	JustAMCPSkillCliTaskData *task = memnew(JustAMCPSkillCliTaskData);
	task->target_id = get_instance_id();
	task->callback = SNAME("_on_cli_finished");
	task->args = p_args;
	task->op = p_action_label;
	WorkerThreadPool::get_singleton()->add_native_task(_skill_cli_worker, task, false, "JustAMCPMcpSetupCLI");
}

void JustAMCPMcpSetupDialog::_on_apply_pressed() {
	PackedStringArray args;
	args.push_back("skill");
	args.push_back("mcp-setup");
	args.push_back("--agent");
	args.push_back(target_agent);
	args.push_back("--transport");
	args.push_back(transport_option->get_selected() == 1 ? "http" : "stdio");
	args.push_back("--scope");
	args.push_back(scope_option->get_selected() == 1 ? "global" : "project");
	args.push_back("--project-dir");
	args.push_back(ProjectSettings::get_singleton()->globalize_path("res://"));
	args.push_back("--json");
	_run_cli_async(args, "Applying MCP setup");
}

void JustAMCPMcpSetupDialog::_on_remove_pressed() {
	PackedStringArray args;
	args.push_back("skill");
	args.push_back("mcp-remove");
	args.push_back("--agent");
	args.push_back(target_agent);
	args.push_back("--scope");
	args.push_back(scope_option->get_selected() == 1 ? "global" : "project");
	args.push_back("--project-dir");
	args.push_back(ProjectSettings::get_singleton()->globalize_path("res://"));
	args.push_back("--json");
	_run_cli_async(args, "Removing MCP setup");
}

void JustAMCPMcpSetupDialog::_on_cli_finished(const Dictionary &p_result) {
	apply_button->set_disabled(false);
	remove_button->set_disabled(false);
	if (bool(p_result.get("ok", false))) {
		status_label->set_text("Success: " + String(p_result.get("message", "Updated MCP configuration.")));
	} else {
		status_label->set_text("Error: " + String(p_result.get("error", "MCP setup failed.")));
	}
	output_preview->set_text(JSON::stringify(p_result, "\t"));
}

void JustAMCPSkillDialog::_bind_methods() {
	ClassDB::bind_method(D_METHOD("_on_cli_finished", "result"), &JustAMCPSkillDialog::_on_cli_finished);
}

JustAMCPSkillDialog::JustAMCPSkillDialog() {
	set_title("Install AI Agent Skills");
	set_min_size(Size2(720, 480));

	VBoxContainer *root = memnew(VBoxContainer);
	add_child(root);

	HBoxContainer *toolbar = memnew(HBoxContainer);
	root->add_child(toolbar);

	Label *scope_lbl = memnew(Label);
	scope_lbl->set_text("Scope:");
	toolbar->add_child(scope_lbl);

	scope_option = memnew(OptionButton);
	scope_option->add_item("project", 0);
	scope_option->add_item("global", 1);
	scope_option->connect("item_selected", callable_mp(this, &JustAMCPSkillDialog::_on_option_changed));
	toolbar->add_child(scope_option);

	Label *iface_lbl = memnew(Label);
	iface_lbl->set_text("Interface:");
	toolbar->add_child(iface_lbl);

	interface_option = memnew(OptionButton);
	interface_option->add_item("mcp (Code-Mode)", 0);
	interface_option->add_item("cli", 1);
	interface_option->add_item("direct", 2);
	interface_option->connect("item_selected", callable_mp(this, &JustAMCPSkillDialog::_on_option_changed));
	toolbar->add_child(interface_option);

	refresh_button = memnew(Button);
	refresh_button->set_text("Refresh");
	refresh_button->connect("pressed", callable_mp(this, &JustAMCPSkillDialog::_on_refresh_pressed));
	toolbar->add_child(refresh_button);

	status_label = memnew(Label);
	status_label->set_text("Querying installed AI agent skills...");
	root->add_child(status_label);

	ScrollContainer *scroll = memnew(ScrollContainer);
	scroll->set_v_size_flags(Control::SIZE_EXPAND_FILL);
	root->add_child(scroll);

	rows_container = memnew(VBoxContainer);
	rows_container->set_h_size_flags(Control::SIZE_EXPAND_FILL);
	scroll->add_child(rows_container);

	fallback_box = memnew(TextEdit);
	fallback_box->set_editable(false);
	fallback_box->set_custom_minimum_size(Size2(0, 96));
	fallback_box->set_visible(false);
	root->add_child(fallback_box);

	mcp_setup_dialog = memnew(JustAMCPMcpSetupDialog);
	add_child(mcp_setup_dialog);
}

String JustAMCPSkillDialog::_selected_scope() const {
	return scope_option && scope_option->get_selected() == 1 ? "global" : "project";
}

String JustAMCPSkillDialog::_selected_interface() const {
	if (!interface_option) {
		return "mcp";
	}
	const int idx = interface_option->get_selected();
	if (idx == 1) {
		return "cli";
	}
	if (idx == 2) {
		return "direct";
	}
	return "mcp";
}

void JustAMCPSkillDialog::_set_busy(bool p_busy, const String &p_message) {
	busy = p_busy;
	if (refresh_button) {
		refresh_button->set_disabled(p_busy);
	}
	if (status_label) {
		status_label->set_text(p_message);
	}
}

void JustAMCPSkillDialog::_run_cli_async(const PackedStringArray &p_args, const String &p_op) {
	_set_busy(true, p_op + "...");
	JustAMCPSkillCliTaskData *task = memnew(JustAMCPSkillCliTaskData);
	task->target_id = get_instance_id();
	task->callback = SNAME("_on_cli_finished");
	task->args = p_args;
	task->op = p_op;
	WorkerThreadPool::get_singleton()->add_native_task(_skill_cli_worker, task, false, "JustAMCPSkillCLI");
}

void JustAMCPSkillDialog::refresh_agents() {
	PackedStringArray args;
	args.push_back("skill");
	args.push_back("list");
	args.push_back("--scope");
	args.push_back(_selected_scope());
	args.push_back("--interface");
	args.push_back(_selected_interface());
	args.push_back("--project-dir");
	args.push_back(ProjectSettings::get_singleton()->globalize_path("res://"));
	args.push_back("--json");
	_run_cli_async(args, "list");
}

void JustAMCPSkillDialog::_on_refresh_pressed() {
	refresh_agents();
}

void JustAMCPSkillDialog::_on_option_changed(int p_index) {
	(void)p_index;
	refresh_agents();
}

void JustAMCPSkillDialog::_on_install_agent(const String &p_agent_id) {
	PackedStringArray args;
	args.push_back("skill");
	args.push_back("install");
	args.push_back("--agent");
	args.push_back(p_agent_id);
	args.push_back("--scope");
	args.push_back(_selected_scope());
	args.push_back("--interface");
	args.push_back(_selected_interface());
	args.push_back("--project-dir");
	args.push_back(ProjectSettings::get_singleton()->globalize_path("res://"));
	args.push_back("--json");
	_run_cli_async(args, "install");
}

void JustAMCPSkillDialog::_on_remove_agent(const String &p_agent_id) {
	PackedStringArray args;
	args.push_back("skill");
	args.push_back("remove");
	args.push_back("--agent");
	args.push_back(p_agent_id);
	args.push_back("--scope");
	args.push_back(_selected_scope());
	args.push_back("--project-dir");
	args.push_back(ProjectSettings::get_singleton()->globalize_path("res://"));
	args.push_back("--json");
	_run_cli_async(args, "remove");
}

void JustAMCPSkillDialog::_on_configure_mcp(const String &p_agent_id) {
	if (mcp_setup_dialog) {
		mcp_setup_dialog->open_for_agent(p_agent_id, _selected_scope());
	}
}

void JustAMCPSkillDialog::_populate_rows(const Array &p_agents) {
	while (rows_container->get_child_count() > 0) {
		Node *child = rows_container->get_child(0);
		rows_container->remove_child(child);
		child->queue_free();
	}

	for (int i = 0; i < p_agents.size(); i++) {
		if (p_agents[i].get_type() != Variant::DICTIONARY) {
			continue;
		}
		const Dictionary agent = p_agents[i];
		const String id = String(agent.get("id", agent.get("agent", "")));
		const String name = String(agent.get("name", id));
		const String status = String(agent.get("status", "not_installed"));

		HBoxContainer *row = memnew(HBoxContainer);
		row->set_h_size_flags(Control::SIZE_EXPAND_FILL);
		rows_container->add_child(row);

		Label *name_lbl = memnew(Label);
		name_lbl->set_text(name + " (" + id + ")");
		name_lbl->set_h_size_flags(Control::SIZE_EXPAND_FILL);
		row->add_child(name_lbl);

		Label *badge = memnew(Label);
		badge->set_text("[" + status + "]");
		if (status == "installed") {
			badge->add_theme_color_override("font_color", Color(0.3, 0.9, 0.4));
		} else if (status == "outdated" || status == "drifted") {
			badge->add_theme_color_override("font_color", Color(1.0, 0.8, 0.2));
		} else {
			badge->add_theme_color_override("font_color", Color(0.7, 0.7, 0.7));
		}
		row->add_child(badge);

		Button *install_btn = memnew(Button);
		install_btn->set_text(status == "not_installed" ? "Install" : "Update");
		install_btn->connect("pressed", callable_mp(this, &JustAMCPSkillDialog::_on_install_agent).bind(id));
		row->add_child(install_btn);

		if (status != "not_installed") {
			Button *remove_btn = memnew(Button);
			remove_btn->set_text("Remove");
			remove_btn->connect("pressed", callable_mp(this, &JustAMCPSkillDialog::_on_remove_agent).bind(id));
			row->add_child(remove_btn);
		}

		Button *mcp_btn = memnew(Button);
		mcp_btn->set_text("Configure MCP...");
		mcp_btn->connect("pressed", callable_mp(this, &JustAMCPSkillDialog::_on_configure_mcp).bind(id));
		row->add_child(mcp_btn);
	}
}

void JustAMCPSkillDialog::_on_cli_finished(const Dictionary &p_result) {
	const String op = String(p_result.get("op", "list"));
	if (bool(p_result.get("cli_missing", false))) {
		_set_busy(false, "blazium-cli was not found on PATH.");
		fallback_box->set_visible(true);
		fallback_box->set_text(
				"Install blazium-cli and ensure it is on PATH (or set BLAZIUM_CLI), then click Refresh.\n"
				"Manual command:\n"
				"  blazium-cli skill install --agent <id> --scope " +
				_selected_scope() + " --interface " + _selected_interface() + "\n"
																			  "  blazium-cli skill mcp-setup --agent <id> --transport stdio");
		return;
	}
	fallback_box->set_visible(false);

	if (!bool(p_result.get("ok", false))) {
		_set_busy(false, "Error: " + String(p_result.get("error", "Skill CLI call failed.")));
		return;
	}

	if (op == "list") {
		Array agents = p_result.get("agents", Array());
		_populate_rows(agents);
		_set_busy(false, vformat("Found %d supported coding agents (scope=%s, interface=%s).", agents.size(), _selected_scope(), _selected_interface()));
	} else {
		_set_busy(false, vformat("Completed %s. Refreshing...", op));
		refresh_agents();
	}
}

#endif
