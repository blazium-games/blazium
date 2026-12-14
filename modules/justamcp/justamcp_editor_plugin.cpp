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
	text_edit_antigravity->set_text(JustAMCPEditorPlugin::get_mcp_config_json(JustAMCPEditorPlugin::MCP_CONFIG_ANTIGRAVITY));
	text_edit_cursor->set_text(JustAMCPEditorPlugin::get_mcp_config_json(JustAMCPEditorPlugin::MCP_CONFIG_CURSOR));
	text_edit_opencode->set_text(JustAMCPEditorPlugin::get_mcp_config_json(JustAMCPEditorPlugin::MCP_CONFIG_OPENCODE));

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
	const int current_tab = tab_container->get_current_tab();
	if (current_tab == 0) {
		DisplayServer::get_singleton()->clipboard_set(text_edit_antigravity->get_text());
	} else if (current_tab == 1) {
		DisplayServer::get_singleton()->clipboard_set(text_edit_cursor->get_text());
	} else {
		DisplayServer::get_singleton()->clipboard_set(text_edit_opencode->get_text());
	}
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
	info_label->set_text("Default MCP Config (Add to your IDE mcp_config.json):");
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

	tab_container = memnew(TabContainer);
	tab_container->set_v_size_flags(Control::SIZE_EXPAND_FILL);
	vbox->add_child(tab_container);

	text_edit_antigravity = memnew(TextEdit);
	text_edit_antigravity->set_name("AntiGravity");
	text_edit_antigravity->set_custom_minimum_size(Size2(0, 200));
	text_edit_antigravity->set_editable(false);
	tab_container->add_child(text_edit_antigravity);

	text_edit_cursor = memnew(TextEdit);
	text_edit_cursor->set_name("Cursor");
	text_edit_cursor->set_custom_minimum_size(Size2(0, 200));
	text_edit_cursor->set_editable(false);
	tab_container->add_child(text_edit_cursor);

	text_edit_opencode = memnew(TextEdit);
	text_edit_opencode->set_name("OpenCode");
	text_edit_opencode->set_custom_minimum_size(Size2(0, 200));
	text_edit_opencode->set_editable(false);
	tab_container->add_child(text_edit_opencode);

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
	dialog->set_min_size(Size2(600, 300));

	VBoxContainer *vbox = memnew(VBoxContainer);
	dialog->add_child(vbox);

	Label *info_label = memnew(Label);
	info_label->set_text("Add the following JSON to your IDE mcp_config.json:");
	vbox->add_child(info_label);

	TabContainer *tab_container = memnew(TabContainer);
	tab_container->set_v_size_flags(Control::SIZE_EXPAND_FILL);
	vbox->add_child(tab_container);

	TextEdit *text_edit_ag = memnew(TextEdit);
	text_edit_ag->set_name("AntiGravity");
	text_edit_ag->set_v_size_flags(Control::SIZE_EXPAND_FILL);
	text_edit_ag->set_editable(false);
	text_edit_ag->set_text(JustAMCPEditorPlugin::get_mcp_config_json(JustAMCPEditorPlugin::MCP_CONFIG_ANTIGRAVITY));
	tab_container->add_child(text_edit_ag);

	TextEdit *text_edit_cursor = memnew(TextEdit);
	text_edit_cursor->set_name("Cursor");
	text_edit_cursor->set_v_size_flags(Control::SIZE_EXPAND_FILL);
	text_edit_cursor->set_editable(false);
	text_edit_cursor->set_text(JustAMCPEditorPlugin::get_mcp_config_json(JustAMCPEditorPlugin::MCP_CONFIG_CURSOR));
	tab_container->add_child(text_edit_cursor);

	TextEdit *text_edit_opencode = memnew(TextEdit);
	text_edit_opencode->set_name("OpenCode");
	text_edit_opencode->set_v_size_flags(Control::SIZE_EXPAND_FILL);
	text_edit_opencode->set_editable(false);
	text_edit_opencode->set_text(JustAMCPEditorPlugin::get_mcp_config_json(JustAMCPEditorPlugin::MCP_CONFIG_OPENCODE));
	tab_container->add_child(text_edit_opencode);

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
	int port = JustAMCPSettingsResolver::resolve_server_port();
	if (JustAMCPServer::get_singleton() && JustAMCPServer::get_singleton()->get_listening_port() > 0 && !JustAMCPServer::get_singleton()->is_runtime_host()) {
		port = JustAMCPServer::get_singleton()->get_listening_port();
	}
	int game_port = JustAMCPSettingsResolver::resolve_runtime_port();
	if (game_port == port) {
		game_port = port + 1;
	}
	const bool oauth_enabled = JustAMCPSettingsResolver::resolve_bool("blazium/justamcp/oauth_enabled", false);
	const String client_id = JustAMCPSettingsResolver::resolve_string("blazium/justamcp/client_id");
	const String client_secret = JustAMCPSettingsResolver::resolve_string("blazium/justamcp/client_secret");

	if (p_client == MCP_CONFIG_CODEX) {
		return JustAMCPAgentPolicy::client_config("codex");
	}
	if (p_client == MCP_CONFIG_CLAUDE) {
		return JustAMCPAgentPolicy::client_config("claude");
	}
	if (p_client == MCP_CONFIG_VSCODE) {
		return JustAMCPAgentPolicy::client_config("vscode");
	}
	if (p_client == MCP_CONFIG_GEMINI) {
		return JustAMCPAgentPolicy::client_config("gemini");
	}
	if (p_client == MCP_CONFIG_GROK) {
		return JustAMCPAgentPolicy::client_config("grok");
	}
	if (p_client == MCP_CONFIG_WINDSURF) {
		return JustAMCPAgentPolicy::client_config("windsurf");
	}

	const String mcp_url = "http://127.0.0.1:" + itos(port) + "/mcp";
	const String game_url = "http://127.0.0.1:" + itos(game_port) + "/mcp";
	const bool game_enabled = JustAMCPSettingsResolver::resolve_runtime_enabled();

	if (p_client == MCP_CONFIG_OPENCODE) {
		String json_config = "{\n";
		json_config += "  \"$schema\": \"https://opencode.ai/config.json\",\n";
		json_config += "  \"mcp\": {\n";
		json_config += "    \"blazium-mcp\": {\n";
		json_config += "      \"type\": \"remote\",\n";
		json_config += "      \"url\": \"" + mcp_url + "\",\n";
		json_config += "      \"headers\": {\"Authorization\": \"Bearer " + JustAMCPAgentPolicy::instance_bearer() + "\"},\n";
		json_config += "      \"enabled\": true\n";
		json_config += "    }";
		if (game_enabled) {
			json_config += ",\n    \"blazium-game\": {\n";
			json_config += "      \"type\": \"remote\",\n";
			json_config += "      \"url\": \"" + game_url + "\",\n";
			json_config += "      \"enabled\": true\n";
			json_config += "    }";
		}
		json_config += "\n  }\n";
		json_config += "}";
		return json_config;
	}

	String json_config = "{\n";
	json_config += "  \"mcpServers\": {\n";
	json_config += "    \"blazium-mcp\": {\n";
	if (p_client == MCP_CONFIG_CURSOR) {
		json_config += "      \"url\": \"" + mcp_url + "\"";
	} else {
		json_config += "      \"serverUrl\": \"" + mcp_url + "\"";
	}
	json_config += ",\n      \"headers\": {\"Authorization\": \"Bearer " + JustAMCPAgentPolicy::instance_bearer() + "\"}";

	if (oauth_enabled && (!client_id.is_empty() || !client_secret.is_empty())) {
		json_config += ",\n      \"oauth\": {\n";
		json_config += "        \"clientId\": \"" + client_id + "\",\n";
		json_config += "        \"clientSecret\": \"" + client_secret + "\"\n";
		json_config += "      }\n";
	} else {
		json_config += "\n";
	}

	json_config += "    }";
	if (game_enabled) {
		json_config += ",\n    \"blazium-game\": {\n";
		if (p_client == MCP_CONFIG_CURSOR) {
			json_config += "      \"url\": \"" + game_url + "\"\n";
		} else {
			json_config += "      \"serverUrl\": \"" + game_url + "\"\n";
		}
		json_config += "    }";
	}
	json_config += "\n  }\n";
	json_config += "}";
	return json_config;
}

#endif
