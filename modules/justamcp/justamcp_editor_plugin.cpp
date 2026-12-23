/**************************************************************************/
/*  justamcp_editor_plugin.cpp                                            */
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

#include "justamcp_editor_plugin.h"

#include "justamcp_mcp_apps.h"
#include "justamcp_project_settings.h"
#include "justamcp_server.h"
#include "justamcp_skill_dialog.h"
#include "justamcp_tool_context.h"
#include "justamcp_tool_dispatch.h"
#include "tools/justamcp_agent_policy.h"
#include "tools/justamcp_json_rpc_helpers.h"
#include "tools/justamcp_mcp_client_bridge.h"
#include "tools/justamcp_prompt_executor.h"
#include "tools/justamcp_resource_executor.h"
#include "tools/justamcp_resource_subscriptions.h"
#include "tools/justamcp_settings_resolver.h"
#include "tools/justamcp_tool_executor.h"
#include "tools/justamcp_tool_schema_cache.h"
#include "tools/resources/justamcp_materials_resource_provider.h"

#include "core/config/project_settings.h"
#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "core/os/os.h"
#include "editor/editor_interface.h"
#include "editor/editor_node.h"
#include "editor/file_system/editor_file_system.h"
#include "editor/settings/editor_settings.h"
#include "scene/gui/box_container.h"
#include "scene/gui/dialogs.h"
#include "scene/gui/grid_container.h"
#include "scene/gui/text_edit.h"
#include "servers/display/display_server.h"

void JustAMCPConfigUI::_bind_methods() {
	ClassDB::bind_method(D_METHOD("_copy_pressed"), &JustAMCPConfigUI::_copy_pressed);
	ClassDB::bind_method(D_METHOD("_on_settings_changed"), &JustAMCPConfigUI::_on_settings_changed);
}

void JustAMCPConfigUI::_update_config() {
	for (int i = 0; i < tab_container->get_tab_count(); i++) {
		TextEdit *view = Object::cast_to<TextEdit>(tab_container->get_tab_control(i));
		ERR_CONTINUE(!view);
		view->set_text(JustAMCPEditorPlugin::get_mcp_config_json(static_cast<JustAMCPEditorPlugin::MCPConfigClient>(i)));
	}
	_profile_changed(tab_container->get_current_tab());

	int total_tools = JustAMCPToolSchemaCache::get_schemas(false, true, false, true).size();
	int active_tools = JustAMCPToolSchemaCache::get_schemas(false, false, false, false).size();

	JustAMCPResourceExecutor res_exec;
	int total_res = res_exec.list_resources("", true).get("resources", Array()).operator Array().size();
	int listed_res = res_exec.list_resources("", false).get("resources", Array()).operator Array().size();

	JustAMCPPromptExecutor prmpt_exec;
	int total_prompts = prmpt_exec.list_prompts("", true).get("prompts", Array()).operator Array().size();
	int listed_prompts = prmpt_exec.list_prompts("", false).get("prompts", Array()).operator Array().size();

	if (stats_tools_label) {
		stats_tools_label->set_text("Tools (Active): " + itos(active_tools) + " / " + itos(total_tools));
	}
	if (stats_resources_label) {
		stats_resources_label->set_text("Resources: " + itos(listed_res) + " / " + itos(total_res));
	}
	if (stats_prompts_label) {
		stats_prompts_label->set_text("Prompts: " + itos(listed_prompts) + " / " + itos(total_prompts));
	}
}

void JustAMCPConfigUI::_copy_pressed() {
	TextEdit *view = Object::cast_to<TextEdit>(tab_container->get_current_tab_control());
	ERR_FAIL_NULL(view);
	DisplayServer::get_singleton()->clipboard_set(view->get_text());
}

void JustAMCPConfigUI::_profile_changed(int p_index) {
	const Array profiles = JustAMCPAgentPolicy::client_profiles();
	if (p_index < 0 || p_index >= profiles.size()) {
		return;
	}
	const Dictionary info = profiles[p_index];
	const String id = info["id"];
	String hint = vformat("%s  -  %s", info["name"], info["path"]);
	if (id == "grok" || id == "codex") {
		hint += "  -  Set BLAZIUM_MCP_TOKEN in the client environment.";
	}
	profile_label->set_text(hint);
	profile_label->set_tooltip_text(hint);
}

void JustAMCPConfigUI::_on_settings_changed() {
	JustAMCPJsonRpcHelpers::mark_mcp_tool_settings_dirty();
	_update_config();
}

void JustAMCPConfigUI::_notification(int p_what) {
	if (p_what == NOTIFICATION_ENTER_TREE) {
		if (ProjectSettings::get_singleton()) {
			ProjectSettings::get_singleton()->connect("settings_changed", callable_mp(this, &JustAMCPConfigUI::_on_settings_changed));
		}
		if (EditorSettings::get_singleton()) {
			EditorSettings::get_singleton()->connect("settings_changed", callable_mp(this, &JustAMCPConfigUI::_on_settings_changed));
		}
		_update_config();
	} else if (p_what == NOTIFICATION_EXIT_TREE) {
		if (ProjectSettings::get_singleton()) {
			ProjectSettings::get_singleton()->disconnect("settings_changed", callable_mp(this, &JustAMCPConfigUI::_on_settings_changed));
		}
		if (EditorSettings::get_singleton()) {
			EditorSettings::get_singleton()->disconnect("settings_changed", callable_mp(this, &JustAMCPConfigUI::_on_settings_changed));
		}
	}
}

JustAMCPConfigUI::JustAMCPConfigUI() {
	VBoxContainer *vbox = memnew(VBoxContainer);
	add_child(vbox);

	Label *info_label = memnew(Label);
	// Keep the initial dialog bounded before the container assigns a wrap width.
	info_label->set_max_lines_visible(2);
	info_label->set_autowrap_mode(TextServer::AUTOWRAP_WORD_SMART);
	info_label->set_text("Merge the blazium entry into your private settings. Never commit your editor token.");
	info_label->set_tooltip_text(info_label->get_text());
	vbox->add_child(info_label);

	GridContainer *stats_grid = memnew(GridContainer);
	stats_grid->set_columns(3);
	stats_grid->set_h_size_flags(Control::SIZE_EXPAND_FILL);
	vbox->add_child(stats_grid);

	stats_tools_label = memnew(Label);
	stats_tools_label->set_h_size_flags(Control::SIZE_EXPAND_FILL);
	stats_grid->add_child(stats_tools_label);

	stats_resources_label = memnew(Label);
	stats_resources_label->set_h_size_flags(Control::SIZE_EXPAND_FILL);
	stats_grid->add_child(stats_resources_label);

	stats_prompts_label = memnew(Label);
	stats_prompts_label->set_h_size_flags(Control::SIZE_EXPAND_FILL);
	stats_grid->add_child(stats_prompts_label);

	profile_label = memnew(Label);
	profile_label->set_max_lines_visible(2);
	profile_label->set_autowrap_mode(TextServer::AUTOWRAP_WORD_SMART);
	vbox->add_child(profile_label);

	tab_container = memnew(TabContainer);
	tab_container->set_v_size_flags(Control::SIZE_EXPAND_FILL);
	tab_container->set_clip_tabs(true);
	vbox->add_child(tab_container);

	const Array profiles = JustAMCPAgentPolicy::client_profiles();
	for (int i = 0; i < profiles.size(); i++) {
		const Dictionary info = profiles[i];
		TextEdit *view = memnew(TextEdit);
		view->set_name(info["name"]);
		view->set_custom_minimum_size(Size2(0, 200));
		view->set_editable(false);
		tab_container->add_child(view);
		tab_container->set_tab_tooltip(i, info["path"]);
	}
	tab_container->connect("tab_changed", callable_mp(this, &JustAMCPConfigUI::_profile_changed));

	copy_button = memnew(Button);
	copy_button->set_text("Copy Config to Clipboard");
	copy_button->connect("pressed", callable_mp(this, &JustAMCPConfigUI::_copy_pressed));
	vbox->add_child(copy_button);
}

bool JustAMCPConfigInspectorPlugin::can_handle(Object *p_object) {
	String cname = p_object->get_class();
	if (cname == "ProjectSettings" || cname == "EditorSettings" || cname == "SectionedInspectorFilter") {
		return true;
	}
	return false;
}

bool JustAMCPConfigInspectorPlugin::parse_property(Object *p_object, const Variant::Type p_type, const String &p_path, const PropertyHint p_hint, const String &p_hint_text, const BitField<PropertyUsageFlags> p_usage, const bool p_wide) {
	if (p_path == "blazium/justamcp/z_mcp_config" || p_path == "z_mcp_config") {
		JustAMCPConfigUI *ui = memnew(JustAMCPConfigUI);
		add_custom_control(ui);
		return true;
	}

	return false;
}

void JustAMCPEditorPlugin::_bind_methods() {
	ClassDB::bind_method(D_METHOD("_on_tool_requested", "request_id", "tool_name", "args"), &JustAMCPEditorPlugin::_on_tool_requested);
	ClassDB::bind_method(D_METHOD("_invalidate_subscribed_editor_resources"), &JustAMCPEditorPlugin::_invalidate_subscribed_editor_resources);
	ClassDB::bind_method(D_METHOD("_on_filesystem_changed_for_subscriptions"), &JustAMCPEditorPlugin::_on_filesystem_changed_for_subscriptions);
	ClassDB::bind_method(D_METHOD("_show_configuration_dialog"), &JustAMCPEditorPlugin::_show_configuration_dialog);
	ClassDB::bind_method(D_METHOD("_on_server_status_changed", "started"), &JustAMCPEditorPlugin::_on_server_status_changed);
	ClassDB::bind_method(D_METHOD("_refresh_apps_dock"), &JustAMCPEditorPlugin::_refresh_apps_dock);
	ClassDB::bind_method(D_METHOD("_open_apps_host"), &JustAMCPEditorPlugin::_open_apps_host);
	ClassDB::bind_method(D_METHOD("_auto_connect_bridges"), &JustAMCPEditorPlugin::_auto_connect_bridges);
}

JustAMCPEditorPlugin::JustAMCPEditorPlugin() {
}

JustAMCPEditorPlugin::~JustAMCPEditorPlugin() {
}

void JustAMCPEditorPlugin::_invalidate_subscribed_editor_resources() {
	JustAMCPResourceSubscriptions::notify_uri_changed("blazium://selection/current");
	JustAMCPResourceSubscriptions::notify_uri_changed("blazium://scene/current");
	JustAMCPResourceSubscriptions::notify_uri_changed("blazium://scene/hierarchy");
	JustAMCPResourceSubscriptions::notify_uri_changed("blazium://editor/state");
}

void JustAMCPEditorPlugin::_on_filesystem_changed_for_subscriptions() {
	JustAMCPResourceSubscriptions::notify_uri_changed("blazium://materials");
}

void JustAMCPEditorPlugin::_refresh_apps_dock() {
	if (!apps_list) {
		return;
	}
	apps_list->clear();
	if (!JustAMCPMCPAppsHost::get_singleton()) {
		return;
	}
	const Array apps = JustAMCPMCPAppsHost::get_singleton()->list_open_apps();
	for (int i = 0; i < apps.size(); i++) {
		const Dictionary app = apps[i];
		apps_list->add_item(String(app.get("resourceUri", "app")));
	}
}

void JustAMCPEditorPlugin::_open_apps_host() {
	if (JustAMCPMCPAppsHost::get_singleton() && OS::get_singleton()) {
		OS::get_singleton()->shell_open(JustAMCPMCPAppsHost::get_singleton()->host_url());
	}
}

void JustAMCPEditorPlugin::_auto_connect_bridges() {
	if (JustAMCPMCPClientBridge::get_singleton()) {
		JustAMCPMCPClientBridge::get_singleton()->auto_connect_enabled_bridges();
	}
}

void JustAMCPEditorPlugin::_notification(int p_what) {
	switch (p_what) {
		case NOTIFICATION_ENTER_TREE: {
			if (EditorSettings::get_singleton()) {
				JustAMCPProjectSettings::register_editor_settings();
			}
			EditorNode *editor_node = EditorNode::get_singleton();
			if (editor_node) {
				mcp_server = Object::cast_to<JustAMCPServer>(editor_node->get_node_or_null(NodePath("JustAMCPServer")));
			}
			if (JustAMCPSettingsResolver::should_instantiate_editor_server()) {
				if (!mcp_server) {
					mcp_server = memnew(JustAMCPServer);
					mcp_server->set_name("JustAMCPServer");
					add_child(mcp_server);
					mcp_server->start_listening();
				} else {
					if (!mcp_server->is_inside_tree()) {
						add_child(mcp_server);
					}
					mcp_server->start_listening();
				}
			}

			tool_executor = memnew(JustAMCPToolExecutor);
			tool_executor->set_as_active_instance();
			tool_executor->set_editor_plugin(this);

			if (mcp_server) {
				mcp_server->disconnect_headless_tool_executor();
				if (!mcp_server->is_connected("tool_requested", callable_mp(this, &JustAMCPEditorPlugin::_on_tool_requested))) {
					mcp_server->connect("tool_requested", callable_mp(this, &JustAMCPEditorPlugin::_on_tool_requested));
				}
				if (!mcp_server->is_connected("request_cancelled", callable_mp(mcp_server, &JustAMCPServer::_on_request_cancelled))) {
					mcp_server->connect("request_cancelled", callable_mp(mcp_server, &JustAMCPServer::_on_request_cancelled));
				}
				if (!mcp_server->is_connected("server_status_changed", callable_mp(this, &JustAMCPEditorPlugin::_on_server_status_changed))) {
					mcp_server->connect("server_status_changed", callable_mp(this, &JustAMCPEditorPlugin::_on_server_status_changed));
				}
			}

			inspector_plugin.instantiate();
			EditorInspector::add_inspector_plugin(inspector_plugin);

			add_blazium_action("JustAMCP", "Configuration", callable_mp(this, &JustAMCPEditorPlugin::_show_configuration_dialog));
			add_blazium_action("JustAMCP", "Install AI Agent Skills...", callable_mp(this, &JustAMCPEditorPlugin::_show_skill_dialog));
			add_tool_menu_item("Install AI Agent Skills...", callable_mp(this, &JustAMCPEditorPlugin::_show_skill_dialog));

			if (editor_node) {
				if (!editor_node->is_connected("scene_changed", callable_mp(this, &JustAMCPEditorPlugin::_invalidate_subscribed_editor_resources))) {
					editor_node->connect("scene_changed", callable_mp(this, &JustAMCPEditorPlugin::_invalidate_subscribed_editor_resources));
				}
			}
			if (EditorInterface::get_singleton() && EditorInterface::get_singleton()->get_selection()) {
				EditorSelection *selection = EditorInterface::get_singleton()->get_selection();
				if (!selection->is_connected("selection_changed", callable_mp(this, &JustAMCPEditorPlugin::_invalidate_subscribed_editor_resources))) {
					selection->connect("selection_changed", callable_mp(this, &JustAMCPEditorPlugin::_invalidate_subscribed_editor_resources));
				}
			}
			if (EditorFileSystem::get_singleton()) {
				if (!EditorFileSystem::get_singleton()->is_connected("filesystem_changed", callable_mp(this, &JustAMCPEditorPlugin::_on_filesystem_changed_for_subscriptions))) {
					EditorFileSystem::get_singleton()->connect("filesystem_changed", callable_mp(this, &JustAMCPEditorPlugin::_on_filesystem_changed_for_subscriptions));
				}
			}

			apps_dock = memnew(VBoxContainer);
			Label *apps_title = memnew(Label);
			apps_title->set_text("MCP Apps");
			apps_dock->add_child(apps_title);
			apps_list = memnew(ItemList);
			apps_list->set_v_size_flags(Control::SIZE_EXPAND_FILL);
			apps_dock->add_child(apps_list);
			Button *refresh_apps = memnew(Button);
			refresh_apps->set_text("Refresh");
			refresh_apps->connect("pressed", callable_mp(this, &JustAMCPEditorPlugin::_refresh_apps_dock));
			apps_dock->add_child(refresh_apps);
			Button *open_host = memnew(Button);
			open_host->set_text("Open host");
			open_host->connect("pressed", callable_mp(this, &JustAMCPEditorPlugin::_open_apps_host));
			apps_dock->add_child(open_host);
			_setup_status_indicator();
			apps_dock->move_child(status_label, 0);
			add_blazium_window("JustAMCP", "Apps", apps_dock);
			_refresh_apps_dock();
			call_deferred(SNAME("_auto_connect_bridges"));

		} break;

		case NOTIFICATION_EXIT_TREE: {
			remove_blazium_item("JustAMCP", "Configuration");
			remove_blazium_item("JustAMCP", "Install AI Agent Skills...");
			remove_blazium_item("JustAMCP", "Apps");
			remove_tool_menu_item("Install AI Agent Skills...");

			if (inspector_plugin.is_valid()) {
				EditorInspector::remove_inspector_plugin(inspector_plugin);
				inspector_plugin.unref();
			}

			if (mcp_server) {
				if (mcp_server->is_connected("tool_requested", callable_mp(this, &JustAMCPEditorPlugin::_on_tool_requested))) {
					mcp_server->disconnect("tool_requested", callable_mp(this, &JustAMCPEditorPlugin::_on_tool_requested));
				}
				if (mcp_server->is_connected("server_status_changed", callable_mp(this, &JustAMCPEditorPlugin::_on_server_status_changed))) {
					mcp_server->disconnect("server_status_changed", callable_mp(this, &JustAMCPEditorPlugin::_on_server_status_changed));
				}

				mcp_server = nullptr;
			}

			if (tool_executor) {
				memdelete(tool_executor);
				tool_executor = nullptr;
			}

			if (apps_dock) {
				apps_dock->queue_free();
				apps_dock = nullptr;
				apps_list = nullptr;
				status_label = nullptr;
			}
		} break;
	}
}

void JustAMCPEditorPlugin::_setup_status_indicator() {
	status_label = memnew(Label);
	status_label->set_text("MCP Server Active");
	status_label->add_theme_color_override("font_color", Color(0, 1, 0));
	status_label->add_theme_font_size_override("font_size", 12);
	status_label->set_visible(mcp_server && mcp_server->is_server_started());
	apps_dock->add_child(status_label);
}

void JustAMCPEditorPlugin::_on_server_status_changed(bool p_started) {
	if (status_label) {
		status_label->set_visible(p_started);
	}
}

void JustAMCPEditorPlugin::_show_skill_dialog() {
	JustAMCPSkillDialog *dialog = memnew(JustAMCPSkillDialog);
	EditorInterface::get_singleton()->get_base_control()->add_child(dialog);
	dialog->connect("confirmed", callable_mp(static_cast<Node *>(dialog), &Node::queue_free));
	dialog->connect("canceled", callable_mp(static_cast<Node *>(dialog), &Node::queue_free));
	dialog->popup_centered();
	dialog->refresh_agents();
}

void JustAMCPEditorPlugin::_show_configuration_dialog() {
	AcceptDialog *dialog = memnew(AcceptDialog);
	dialog->set_title("JustAMCP Configuration");
	dialog->set_min_size(Size2(760, 420));
	dialog->add_child(memnew(JustAMCPConfigUI));
	dialog->connect("confirmed", callable_mp(static_cast<Node *>(dialog), &Node::queue_free));
	dialog->connect("canceled", callable_mp(static_cast<Node *>(dialog), &Node::queue_free));
	EditorNode::get_singleton()->get_gui_base()->add_child(dialog);
	dialog->popup_centered();
}

void JustAMCPEditorPlugin::_on_tool_requested(const Variant &p_request_id, const String &p_tool_name, const Dictionary &p_args) {
	if (!mcp_server) {
		return;
	}
	JustAMCPToolDispatch::execute_and_send(mcp_server, tool_executor, p_request_id, p_tool_name, p_args);
}

String JustAMCPEditorPlugin::get_mcp_config_json(MCPConfigClient p_client) {
	const Array profiles = JustAMCPAgentPolicy::client_profiles();
	ERR_FAIL_INDEX_V(int(p_client), profiles.size(), String());
	const Dictionary profile = profiles[int(p_client)];
	return JustAMCPAgentPolicy::client_config(profile["id"], true);
}

#endif
