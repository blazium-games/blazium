/**************************************************************************/
/*  justamcp_ai_controller_tools.cpp                                      */
/**************************************************************************/
/*                         This file is part of:                          */
/*                             BLAZIUM ENGINE                             */
/*                          https://blazium.app                           */
/**************************************************************************/

#ifdef TOOLS_ENABLED

#include "justamcp_ai_controller_tools.h"

#include "justamcp_tool_schema_builder.h"

#include "core/object/class_db.h"

#include "modules/modules_enabled.gen.h"

#ifdef MODULE_AI_CONTROLLER_ENABLED
#include "modules/ai_controller/ai_controller_client.h"
#include "modules/ai_controller/ai_controller_registry.h"
#include "modules/ai_controller/ai_controller_server.h"
#endif

void JustAMCPAIControllerTools::_bind_methods() {
	ClassDB::bind_method(D_METHOD("provide_tool_schemas", "register_only", "ignore_settings", "include_disabled_tools"), &JustAMCPAIControllerTools::provide_tool_schemas, DEFVAL(false), DEFVAL(false), DEFVAL(false));
	ClassDB::bind_method(D_METHOD("execute_tool", "tool_name", "arguments"), &JustAMCPAIControllerTools::execute_tool);
}

Dictionary JustAMCPAIControllerTools::_make_error(const String &p_message) const {
	Dictionary result;
	result["ok"] = false;
	result["error"] = p_message;
	return result;
}

String JustAMCPAIControllerTools::_normalize_tool_name(const String &p_tool_name) const {
	if (p_tool_name.begins_with("blazium_")) {
		return p_tool_name.substr(8);
	}
	return p_tool_name;
}

Array JustAMCPAIControllerTools::provide_tool_schemas(bool p_register_only, bool p_ignore_settings, bool p_include_disabled_tools) {
	return get_tool_schemas(p_register_only, p_ignore_settings, p_include_disabled_tools);
}

Array JustAMCPAIControllerTools::get_tool_schemas(bool p_register_only, bool p_ignore_settings, bool p_include_disabled_tools) {
	Array tools;
#ifndef MODULE_AI_CONTROLLER_ENABLED
	(void)p_register_only;
	(void)p_ignore_settings;
	(void)p_include_disabled_tools;
	return tools;
#else
	const String current_category = "ai_controller_tools";
	const bool is_core = false;

	auto add_schema = [&](const String &p_name, const String &p_desc, const Vector<String> &p_props, const Vector<String> &p_req) {
		const String full_name = "blazium_" + p_name;
		if (p_register_only) {
			JustAMCPToolSchemaBuilder::register_tool_settings(current_category, full_name, is_core);
			return;
		}
		bool cat_enabled = true;
		bool tool_enabled = true;
		if (!JustAMCPToolSchemaBuilder::resolve_tool_enabled(current_category, full_name, p_ignore_settings, p_include_disabled_tools, cat_enabled, tool_enabled)) {
			return;
		}
		tools.push_back(JustAMCPToolSchemaBuilder::build_tool_schema(full_name, p_desc, current_category, cat_enabled && tool_enabled, p_props, p_req));
	};

	add_schema("ai_controller_status", "Returns active AIControllerClient and AIControllerServer instances and connection states.",
			Vector<String>{}, Vector<String>{});
	add_schema("ai_controller_list_actions", "Lists currently registered actions on an active AIControllerClient (optional game_name filter).",
			Vector<String>{ "game_name", "string" }, Vector<String>{});
	add_schema("ai_controller_send_context", "Sends a context message through an active AIControllerClient.",
			Vector<String>{ "message", "string", "silent", "boolean", "game_name", "string" }, Vector<String>{ "message" });
	add_schema("ai_controller_force_action", "Requests an actions/force prompt on an active AIControllerClient.",
			Vector<String>{ "query", "string", "state", "string", "action_names", "array", "ephemeral_context", "boolean", "game_name", "string" }, Vector<String>{ "query", "action_names" });
	add_schema("ai_controller_invoke_action", "Invokes a registered action locally on an active AIControllerClient with optional JSON arguments.",
			Vector<String>{ "name", "string", "data", "object", "game_name", "string" }, Vector<String>{ "name" });

	return tools;
#endif
}

Dictionary JustAMCPAIControllerTools::execute_tool(const String &p_tool_name, const Dictionary &p_args) {
#ifndef MODULE_AI_CONTROLLER_ENABLED
	(void)p_tool_name;
	(void)p_args;
	return _make_error("ai_controller module is not enabled in this build.");
#else
	AIControllerRegistry *reg = AIControllerRegistry::get_singleton();
	if (!reg) {
		return _make_error("AIControllerRegistry singleton is unavailable.");
	}

	const String name = _normalize_tool_name(p_tool_name);
	if (name == "ai_controller_status") {
		Dictionary out = reg->get_status_snapshot();
		out["ok"] = true;
		return out;
	}

	String game_name = p_args.get("game_name", "");
	AIControllerClient *client = game_name.is_empty()
			? Object::cast_to<AIControllerClient>(reg->get_primary_client())
			: Object::cast_to<AIControllerClient>(reg->find_client_by_game(game_name));

	if (name == "ai_controller_list_actions") {
		Dictionary out;
		out["ok"] = true;
		out["has_client"] = client != nullptr;
		out["actions"] = client ? client->get_registered_action_dicts() : Array();
		return out;
	}

	if (!client) {
		return _make_error("No active AIControllerClient found.");
	}

	if (name == "ai_controller_send_context") {
		String message = p_args.get("message", "");
		bool silent = bool(p_args.get("silent", false));
		client->send_context(message, silent);
		Dictionary out;
		out["ok"] = true;
		return out;
	}

	if (name == "ai_controller_force_action") {
		String query = p_args.get("query", "");
		String state = p_args.get("state", "");
		bool ephemeral = bool(p_args.get("ephemeral_context", false));
		Array arr = p_args.get("action_names", Array());
		PackedStringArray names;
		for (int i = 0; i < arr.size(); i++) {
			names.push_back(String(arr[i]));
		}
		client->force_actions(state, query, names, ephemeral);
		Dictionary out;
		out["ok"] = true;
		return out;
	}

	if (name == "ai_controller_invoke_action") {
		String act_name = p_args.get("name", "");
		Dictionary data = p_args.get("data", Dictionary());
		Dictionary res = client->invoke_action_locally(act_name, data);
		res["ok"] = bool(res.get("success", false));
		return res;
	}

	return _make_error("Unknown AIController tool: " + p_tool_name);
#endif
}

JustAMCPAIControllerTools::JustAMCPAIControllerTools() {
}

JustAMCPAIControllerTools::~JustAMCPAIControllerTools() {
}

#endif
