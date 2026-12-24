/**************************************************************************/
/*  test_justamcp_runtime_export.cpp                                      */
/**************************************************************************/
/*                         This file is part of:                          */
/*                             BLAZIUM ENGINE                             */
/*                          https://blazium.app                           */
/**************************************************************************/

#ifdef TESTS_ENABLED

#include "test_justamcp_runtime_export.h"

#include "../justamcp_cli_args.h"
#include "../justamcp_json_rpc_transport.h"
#include "../justamcp_project_registry.h"
#include "../justamcp_runtime.h"
#include "../justamcp_server.h"
#include "../tools/justamcp_json_rpc_router.h"
#include "../tools/justamcp_settings_resolver.h"
#include "test_justamcp_fixture.h"

#include "core/config/project_settings.h"
#include "core/object/callable_mp.h"
#include "core/object/object.h"
#include "core/object/ref_counted.h"
#include "core/object/script_language.h"

#include "modules/modules_enabled.gen.h"
#ifdef MODULE_GDSCRIPT_ENABLED
#include "modules/gdscript/gdscript.h"
#endif
#ifdef MODULE_HTTPSERVER_ENABLED
#include "modules/httpserver/http_response.h"
#include "modules/httpserver/http_server.h"
#endif
#include "scene/main/node.h"
#include "tests/test_macros.h"

class JustAMCPTestProjectHost : public Object {
public:
	String echo(const Dictionary &p_args) {
		return String(p_args.get("text", ""));
	}
	String hello(const Dictionary &p_args) {
		return "hello " + String(p_args.get("name", "world"));
	}
	String self_unregister_tool(const Dictionary &p_args) {
		JustAMCPProjectRegistry::unregister_tool("self_unregister_tool");
		Dictionary schema;
		schema["type"] = "object";
		JustAMCPProjectRegistry::register_tool("added_during_call", "Added re-entrantly", schema, Callable());
		return "tool_reentrant_ok";
	}
	String self_unregister_prompt(const Dictionary &p_args) {
		JustAMCPProjectRegistry::unregister_prompt("self_unregister_prompt");
		return "prompt_reentrant_ok";
	}
};

static Vector<String> _args(const char *p_a, const char *p_b = nullptr, const char *p_c = nullptr) {
	Vector<String> args;
	args.push_back(p_a);
	if (p_b) {
		args.push_back(p_b);
	}
	if (p_c) {
		args.push_back(p_c);
	}
	return args;
}

void test_justamcp_skip_autowork_unless_enable_mcp() {
	CHECK(JustAMCPCliArgs::skip_mcp_server_for_args(_args("--aw-dir", ".")));
	CHECK(!JustAMCPCliArgs::skip_mcp_server_for_args(_args("--aw-dir", ".", "--enable-mcp")));
	CHECK(!JustAMCPCliArgs::skip_mcp_server_for_args(_args("--aw-dir", ".", "--enable-mcp-game-control")));
	CHECK(JustAMCPCliArgs::skip_mcp_server_for_args(_args("--test")));
	CHECK(JustAMCPCliArgs::skip_mcp_server_for_args(_args("--export-release")));
	CHECK(!JustAMCPCliArgs::skip_mcp_server_for_args(Vector<String>()));
}

void test_justamcp_instantiate_gates() {
	CHECK(!JustAMCPCliArgs::should_instantiate_editor_server_for(true, true));
	CHECK(!JustAMCPCliArgs::should_instantiate_editor_server_for(false, false));
	CHECK(JustAMCPCliArgs::should_instantiate_editor_server_for(false, true));
	CHECK(!JustAMCPCliArgs::should_instantiate_runtime_for(true, true));
	CHECK(!JustAMCPCliArgs::should_instantiate_runtime_for(false, false));
	CHECK(JustAMCPCliArgs::should_instantiate_runtime_for(false, true));
}

void test_justamcp_runtime_port_is_editor_plus_one() {
	ProjectSettings *ps = ProjectSettings::get_singleton();
	CHECK(ps);
	const int prev_port = int(ps->get_setting("blazium/justamcp/server_port", 6506));
	const int prev_export = int(ps->get_setting("blazium/justamcp/export_port", 0));
	const bool prev_override = bool(ps->get_setting("blazium/justamcp/override_editor_settings", false));

	ps->set_setting("blazium/justamcp/override_editor_settings", true);
	ps->set_setting("blazium/justamcp/server_port", 6506);
	ps->set_setting("blazium/justamcp/export_port", 0);
	JustAMCPCliArgs::clear_test_overrides();

	CHECK(JustAMCPSettingsResolver::resolve_server_port() == 6506);
	CHECK(JustAMCPSettingsResolver::resolve_runtime_port() == 6507);
	CHECK(!JustAMCPSettingsResolver::runtime_port_conflicts_with_editor());

	ps->set_setting("blazium/justamcp/export_port", 6600);
	CHECK(JustAMCPSettingsResolver::resolve_runtime_port() == 6600);

	JustAMCPCliArgs::set_test_mcp_port(6506);
	CHECK(JustAMCPSettingsResolver::resolve_server_port() == 6506);
	CHECK(JustAMCPSettingsResolver::resolve_runtime_port() == 6600);

	JustAMCPCliArgs::set_test_mcp_game_port(6700);
	CHECK(JustAMCPSettingsResolver::resolve_runtime_port() == 6700);

	JustAMCPCliArgs::clear_test_overrides();
	ps->set_setting("blazium/justamcp/export_port", 6506);
	JustAMCPCliArgs::set_test_mcp_port(6506);
	CHECK(JustAMCPSettingsResolver::runtime_port_conflicts_with_editor());

	JustAMCPCliArgs::clear_test_overrides();
	ps->set_setting("blazium/justamcp/server_port", prev_port);
	ps->set_setting("blazium/justamcp/export_port", prev_export);
	ps->set_setting("blazium/justamcp/override_editor_settings", prev_override);
}

void test_justamcp_register_tool_in_tools_list() {
	JustAMCPProjectRegistry::clear();
	Dictionary schema;
	schema["type"] = "object";
	JustAMCPProjectRegistry::register_tool("proj_echo", "Echo a value", schema, Callable());

	CHECK(JustAMCPProjectRegistry::has_tool("proj_echo"));
	const Array listed = JustAMCPProjectRegistry::list_tool_schemas();
	bool found = false;
	for (int i = 0; i < listed.size(); i++) {
		Dictionary tool = listed[i];
		if (String(tool.get("name", "")) == "proj_echo") {
			found = true;
		}
	}
	CHECK(found);

#ifdef TOOLS_ENABLED
	Dictionary routed = JustAMCPJsonRpcRouter::route_tools_list("", 42);
	CHECK(routed.has("result"));
	Dictionary result = routed["result"];
	Array tools = result.get("tools", Array());
	bool listed_in_rpc = false;
	for (int i = 0; i < tools.size(); i++) {
		Dictionary tool = tools[i];
		if (String(tool.get("name", "")) == "proj_echo") {
			listed_in_rpc = true;
		}
	}
	CHECK(listed_in_rpc);
#endif

	JustAMCPRuntime runtime;
	CHECK(runtime.list_tools().size() >= 1);
	CHECK(!runtime.is_listening());

	JustAMCPProjectRegistry::clear();
}

void test_justamcp_runtime_host_list_is_project_only() {
	JustAMCPProjectRegistry::clear();
	Dictionary schema;
	schema["type"] = "object";
	JustAMCPProjectRegistry::register_tool("project_echo", "Echo a value", schema, Callable());
	JustAMCPProjectRegistry::register_prompt("project_hello", "Greet", Callable());

	const Array tools = JustAMCPProjectRegistry::list_tool_schemas();
	CHECK(tools.size() == 1);
	bool found_echo = false;
	for (int i = 0; i < tools.size(); i++) {
		const Dictionary tool = tools[i];
		const String name = String(tool.get("name", ""));
		CHECK(!name.begins_with("blazium_"));
		if (name == "project_echo") {
			found_echo = true;
		}
	}
	CHECK(found_echo);

	const Array prompts = JustAMCPProjectRegistry::list_prompt_schemas();
	CHECK(prompts.size() == 1);
	CHECK(String(Dictionary(prompts[0]).get("name", "")) == "project_hello");

	Dictionary params;
	params["protocolVersion"] = "2025-11-25";
	Dictionary payload;
	payload["params"] = params;
	Dictionary routed = JustAMCPJsonRpcRouter::route_runtime_host_initialize(nullptr, payload, 1);
	CHECK(routed.has("result"));
	const Dictionary result = routed["result"];
	const Dictionary capabilities = result.get("capabilities", Dictionary());
	CHECK(capabilities.has("tools"));
	CHECK(capabilities.has("prompts"));
	CHECK(!capabilities.has("resources"));
	CHECK(!capabilities.has("tasks"));
	CHECK(String(Dictionary(result.get("serverInfo", Dictionary())).get("name", "")) == "blazium-game");

	JustAMCPProjectRegistry::clear();
}

void test_justamcp_runtime_host_refuses_editor_port() {
	ProjectSettings *ps = ProjectSettings::get_singleton();
	CHECK(ps);
	const int prev_port = int(ps->get_setting("blazium/justamcp/server_port", 6506));
	const int prev_export = int(ps->get_setting("blazium/justamcp/export_port", 0));
	const bool prev_override = bool(ps->get_setting("blazium/justamcp/override_editor_settings", false));
	const bool prev_game = bool(ps->get_setting("blazium/justamcp/game_control_enabled", false));

	ps->set_setting("blazium/justamcp/override_editor_settings", true);
	ps->set_setting("blazium/justamcp/server_port", 16506);
	ps->set_setting("blazium/justamcp/export_port", 16506);
	ps->set_setting("blazium/justamcp/game_control_enabled", true);
	CHECK(JustAMCPSettingsResolver::runtime_port_conflicts_with_editor());

	JustAMCPServer server;
	server.set_runtime_host(true);
	server.test_start_server();
	CHECK(!server.is_server_started());

	ps->set_setting("blazium/justamcp/server_port", prev_port);
	ps->set_setting("blazium/justamcp/export_port", prev_export);
	ps->set_setting("blazium/justamcp/override_editor_settings", prev_override);
	ps->set_setting("blazium/justamcp/game_control_enabled", prev_game);
}

void test_justamcp_project_mcp_name_and_dir_validation() {
	CHECK(JustAMCPProjectRegistry::is_valid_entry_name("project_echo"));
	CHECK(!JustAMCPProjectRegistry::is_valid_entry_name(""));
	CHECK(!JustAMCPProjectRegistry::is_valid_entry_name(" project_echo"));
	CHECK(!JustAMCPProjectRegistry::is_valid_entry_name("project echo"));
	CHECK(!JustAMCPProjectRegistry::is_valid_entry_name("blazium_search_tools"));

	CHECK(JustAMCPRuntime::is_valid_project_mcp_dir("res://mcp"));
	CHECK(JustAMCPRuntime::is_valid_project_mcp_dir("res://"));
	CHECK(!JustAMCPRuntime::is_valid_project_mcp_dir("user://mcp"));
	CHECK(!JustAMCPRuntime::is_valid_project_mcp_dir("C:/mcp"));
	CHECK(!JustAMCPRuntime::is_valid_project_mcp_dir("res://foo/../bar"));
	CHECK(!JustAMCPRuntime::is_valid_project_mcp_dir("res://foo//bar"));

	JustAMCPProjectRegistry::clear();
	Dictionary schema;
	schema["type"] = "object";
	ERR_PRINT_OFF;
	JustAMCPProjectRegistry::register_tool("blazium_spoof", "nope", schema, Callable());
	JustAMCPProjectRegistry::register_prompt("bad name", "nope", Callable());
	ERR_PRINT_ON;
	CHECK(!JustAMCPProjectRegistry::has_tool("blazium_spoof"));
	CHECK(!JustAMCPProjectRegistry::has_prompt("bad name"));
	JustAMCPProjectRegistry::clear();
}

void test_justamcp_runtime_host_call_and_get() {
	JustAMCPProjectRegistry::clear();
	JustAMCPTestProjectHost *host = memnew(JustAMCPTestProjectHost);
	Dictionary schema;
	schema["type"] = "object";
	JustAMCPProjectRegistry::register_tool("proj_echo", "Echo", schema, callable_mp(host, &JustAMCPTestProjectHost::echo));
	JustAMCPProjectRegistry::register_prompt("proj_hello", "Greet", callable_mp(host, &JustAMCPTestProjectHost::hello));

	Dictionary echo_args;
	echo_args["text"] = "ping";
	const Dictionary tool_call = JustAMCPProjectRegistry::call_tool_mcp("proj_echo", echo_args);
	const Dictionary tool_result = tool_call.get("result", Dictionary());
	CHECK(!bool(tool_result.get("isError", true)));
	Array tool_content = tool_result.get("content", Array());
	CHECK(tool_content.size() >= 1);
	CHECK(String(Dictionary(tool_content[0]).get("text", "")) == "ping");

	Dictionary hello_args;
	hello_args["name"] = "cursor";
	const Dictionary prompt_call = JustAMCPProjectRegistry::call_prompt("proj_hello", hello_args);
	CHECK(bool(prompt_call.get("ok", false)));
	Array messages = prompt_call.get("messages", Array());
	CHECK(messages.size() >= 1);
	Array content = Dictionary(messages[0]).get("content", Array());
	CHECK(String(Dictionary(content[0]).get("text", "")) == "hello cursor");

#if defined(MODULE_HTTPSERVER_ENABLED)
	JustAMCPServer server;
	server.set_runtime_host(true);

	Dictionary call_params;
	call_params["name"] = "proj_echo";
	call_params["arguments"] = echo_args;
	Dictionary call_payload;
	call_payload["jsonrpc"] = "2.0";
	call_payload["id"] = 3;
	call_payload["method"] = "tools/call";
	call_payload["params"] = call_params;
	const Dictionary call_rpc = JustAMCPJsonRpcTransport::handle_json_rpc_parsed(&server, call_payload, Ref<HTTPResponse>());
	CHECK(call_rpc.has("result"));
	CHECK(!call_rpc.has("error"));
	Array rpc_content = Dictionary(call_rpc.get("result", Dictionary())).get("content", Array());
	CHECK(String(Dictionary(rpc_content[0]).get("text", "")) == "ping");

	Dictionary bad_call_params;
	bad_call_params["name"] = "missing_tool";
	Dictionary bad_call;
	bad_call["jsonrpc"] = "2.0";
	bad_call["id"] = 4;
	bad_call["method"] = "tools/call";
	bad_call["params"] = bad_call_params;
	const Dictionary unknown_tool = JustAMCPJsonRpcTransport::handle_json_rpc_parsed(&server, bad_call, Ref<HTTPResponse>());
	CHECK(unknown_tool.has("error"));

	Dictionary missing_name;
	missing_name["jsonrpc"] = "2.0";
	missing_name["id"] = 5;
	missing_name["method"] = "tools/call";
	missing_name["params"] = Dictionary();
	const Dictionary invalid_call = JustAMCPJsonRpcTransport::handle_json_rpc_parsed(&server, missing_name, Ref<HTTPResponse>());
	CHECK(invalid_call.has("error"));

	Dictionary get_params;
	get_params["name"] = "proj_hello";
	get_params["arguments"] = hello_args;
	Dictionary get_payload;
	get_payload["jsonrpc"] = "2.0";
	get_payload["id"] = 6;
	get_payload["method"] = "prompts/get";
	get_payload["params"] = get_params;
	const Dictionary get_rpc = JustAMCPJsonRpcTransport::handle_json_rpc_parsed(&server, get_payload, Ref<HTTPResponse>());
	CHECK(get_rpc.has("result"));
	Array get_messages = Dictionary(get_rpc.get("result", Dictionary())).get("messages", Array());
	Array get_content = Dictionary(get_messages[0]).get("content", Array());
	CHECK(String(Dictionary(get_content[0]).get("text", "")) == "hello cursor");

	Dictionary unknown_prompt_params;
	unknown_prompt_params["name"] = "missing_prompt";
	Dictionary unknown_prompt;
	unknown_prompt["jsonrpc"] = "2.0";
	unknown_prompt["id"] = 7;
	unknown_prompt["method"] = "prompts/get";
	unknown_prompt["params"] = unknown_prompt_params;
	CHECK(JustAMCPJsonRpcTransport::handle_json_rpc_parsed(&server, unknown_prompt, Ref<HTTPResponse>()).has("error"));
#endif

	JustAMCPProjectRegistry::clear();
	memdelete(host);
}

void test_justamcp_invalid_ports_are_rejected() {
	CHECK(JustAMCPCliArgs::is_valid_port(6506));
	CHECK(JustAMCPCliArgs::is_valid_port(1));
	CHECK(JustAMCPCliArgs::is_valid_port(65535));
	CHECK(!JustAMCPCliArgs::is_valid_port(0));
	CHECK(!JustAMCPCliArgs::is_valid_port(65536));
	CHECK(!JustAMCPCliArgs::is_valid_port(-1));

	ProjectSettings *ps = ProjectSettings::get_singleton();
	CHECK(ps);
	const int prev_port = int(ps->get_setting("blazium/justamcp/server_port", 6506));
	const int prev_export = int(ps->get_setting("blazium/justamcp/export_port", 0));
	const bool prev_override = bool(ps->get_setting("blazium/justamcp/override_editor_settings", false));

	ps->set_setting("blazium/justamcp/override_editor_settings", true);
	ps->set_setting("blazium/justamcp/server_port", 70000);
	ps->set_setting("blazium/justamcp/export_port", 70001);
	JustAMCPCliArgs::clear_test_overrides();
	CHECK(JustAMCPSettingsResolver::resolve_server_port() == 6506);
	CHECK(JustAMCPSettingsResolver::resolve_runtime_port() == 6507);

	JustAMCPCliArgs::set_test_mcp_port(70000);
	CHECK(JustAMCPCliArgs::mcp_port() == -1);
	JustAMCPCliArgs::set_test_mcp_game_port(0);
	CHECK(JustAMCPCliArgs::mcp_game_port() == -1);
	JustAMCPCliArgs::clear_test_overrides();

	ps->set_setting("blazium/justamcp/server_port", prev_port);
	ps->set_setting("blazium/justamcp/export_port", prev_export);
	ps->set_setting("blazium/justamcp/override_editor_settings", prev_override);
}

void test_justamcp_project_node_freed_before_runtime_cleanup() {
	JustAMCPProjectRegistry::clear();
	{
		JustAMCPRuntime runtime;
		Dictionary schema;
		schema["type"] = "object";
		JustAMCPProjectRegistry::register_tool("stale_node_tool", "Tool from freed node", schema, Callable());

		Node *node = memnew(Node);
		const ObjectID node_id = node->get_instance_id();
		runtime.test_attach_project_mcp_instance(node, Ref<Script>());
		CHECK(runtime.test_project_mcp_instance_count() == 1);

		// Simulate SceneTree teardown deleting the Node before JustAMCPRuntime cleans up.
		memdelete(node);
		CHECK(ObjectDB::get_instance(node_id) == nullptr);

		runtime.test_release_project_mcp_instances(false);
		CHECK(runtime.test_project_mcp_instance_count() == 0);
		CHECK(!JustAMCPProjectRegistry::has_tool("stale_node_tool"));

		// Verify non-Node Object instances are released on tree_exiting before ScriptServer finishes.
		Object *obj = memnew(Object);
		const ObjectID obj_id = obj->get_instance_id();
		runtime.test_attach_project_mcp_instance(obj, Ref<Script>());
		CHECK(runtime.test_project_mcp_instance_count() == 1);

		runtime.test_on_scene_tree_exiting();
		CHECK(runtime.test_project_mcp_instance_count() == 0);
		CHECK(ObjectDB::get_instance(obj_id) == nullptr);
	}

	// Verify non-singleton JustAMCPRuntime destructor still runs _cleanup().
	ObjectID dtor_obj_id;
	{
		JustAMCPRuntime non_singleton;
		Object *obj = memnew(Object);
		dtor_obj_id = obj->get_instance_id();
		non_singleton.test_attach_project_mcp_instance(obj, Ref<Script>());
	}
	CHECK(ObjectDB::get_instance(dtor_obj_id) == nullptr);
	JustAMCPProjectRegistry::clear();
}

void test_justamcp_project_refcounted_script_lifetime() {
	JustAMCPProjectRegistry::clear();
	{
		JustAMCPRuntime runtime;
		Object *bare_rc = ClassDB::instantiate("RefCounted");
		CHECK(bare_rc != nullptr);
		const ObjectID bare_id = bare_rc->get_instance_id();
		runtime.test_attach_project_mcp_instance(bare_rc, Ref<Script>());
		CHECK(runtime.test_project_mcp_ref_count() == 1);
		CHECK(runtime.test_project_mcp_instance_count() == 0);
		CHECK(ObjectDB::get_instance(bare_id) != nullptr);

		runtime.test_release_project_mcp_instances(false);
		CHECK(runtime.test_project_mcp_ref_count() == 0);
		CHECK(ObjectDB::get_instance(bare_id) == nullptr);
	}

#ifdef MODULE_GDSCRIPT_ENABLED
	{
		JustAMCPRuntime runtime;
		Ref<GDScript> script;
		script.instantiate();
		script->set_source_code(
				"extends RefCounted\n"
				"var registered := false\n"
				"func register():\n"
				"\tregistered = true\n"
				"func _handle(args):\n"
				"\treturn \"rc_ok\"\n");
		CHECK(script->reload() == OK);

		Object *inst = ClassDB::instantiate(script->get_instance_base_type());
		CHECK(inst != nullptr);
		const ObjectID inst_id = inst->get_instance_id();
		runtime.test_attach_project_mcp_instance(inst, script);
		CHECK(runtime.test_project_mcp_ref_count() == 1);
		CHECK(runtime.test_project_mcp_instance_count() == 0);
		CHECK(bool(inst->get("registered")));

		Dictionary schema;
		schema["type"] = "object";
		runtime.register_tool("rc_script_tool", "RefCounted script tool", schema, Callable(inst, "_handle"));
		CHECK(JustAMCPProjectRegistry::has_tool("rc_script_tool"));

		const Dictionary call_res = JustAMCPProjectRegistry::call_tool("rc_script_tool", Dictionary());
		CHECK(bool(call_res.get("ok", false)));
		CHECK(String(call_res.get("result", "")) == "rc_ok");

		runtime.test_release_project_mcp_instances(false);
		CHECK(runtime.test_project_mcp_ref_count() == 0);
		CHECK(!JustAMCPProjectRegistry::has_tool("rc_script_tool"));
		CHECK(ObjectDB::get_instance(inst_id) == nullptr);
	}
#endif
	JustAMCPProjectRegistry::clear();
}

void test_justamcp_disabled_runtime_idle_guard() {
	JustAMCPRuntime *existing = JustAMCPRuntime::get_singleton();
	JustAMCPRuntime *owned = nullptr;
	if (!existing) {
		owned = memnew(JustAMCPRuntime);
		existing = owned;
	}
	const bool prev_enabled = existing->is_enabled();
	existing->test_set_enabled_raw(false);
	existing->test_release_project_mcp_instances(false);
	CHECK(!existing->test_are_project_scripts_loaded());

	JustAMCPRuntime::test_run_project_scripts_idle_callback();
	CHECK(!existing->test_are_project_scripts_loaded());

	existing->test_set_enabled_raw(prev_enabled);
	if (owned) {
		memdelete(owned);
	}
}

void test_justamcp_project_registry_reentrant_call() {
	JustAMCPProjectRegistry::clear();
	JustAMCPTestProjectHost *host = memnew(JustAMCPTestProjectHost);
	Dictionary schema;
	schema["type"] = "object";
	JustAMCPProjectRegistry::register_tool("self_unregister_tool", "Unregisters itself", schema, callable_mp(host, &JustAMCPTestProjectHost::self_unregister_tool));
	JustAMCPProjectRegistry::register_prompt("self_unregister_prompt", "Unregisters itself", callable_mp(host, &JustAMCPTestProjectHost::self_unregister_prompt));

	const Dictionary tool_res = JustAMCPProjectRegistry::call_tool("self_unregister_tool", Dictionary());
	CHECK(bool(tool_res.get("ok", false)));
	CHECK(String(tool_res.get("result", "")) == "tool_reentrant_ok");
	CHECK(!JustAMCPProjectRegistry::has_tool("self_unregister_tool"));
	CHECK(JustAMCPProjectRegistry::has_tool("added_during_call"));

	const Dictionary prompt_res = JustAMCPProjectRegistry::call_prompt("self_unregister_prompt", Dictionary());
	CHECK(bool(prompt_res.get("ok", false)));
	CHECK(!JustAMCPProjectRegistry::has_prompt("self_unregister_prompt"));

	JustAMCPProjectRegistry::clear();
	memdelete(host);
}

void test_justamcp_server_stop_unregisters_routes_and_signals() {
#if defined(MODULE_HTTPSERVER_ENABLED)
	HTTPServer *http = HTTPServer::get_singleton();
	if (!http) {
		return;
	}
	ProjectSettings *ps = ProjectSettings::get_singleton();
	CHECK(ps);
	const int prev_port = int(ps->get_setting("blazium/justamcp/server_port", 6506));
	const int prev_export = int(ps->get_setting("blazium/justamcp/export_port", 0));
	const bool prev_override = bool(ps->get_setting("blazium/justamcp/override_editor_settings", false));
	const bool prev_game = bool(ps->get_setting("blazium/justamcp/game_control_enabled", false));

	ps->set_setting("blazium/justamcp/override_editor_settings", true);
	ps->set_setting("blazium/justamcp/server_port", 16518);
	ps->set_setting("blazium/justamcp/export_port", 16519);
	ps->set_setting("blazium/justamcp/game_control_enabled", true);
	JustAMCPCliArgs::clear_test_overrides();

	const int routes_before = http->get_route_count();
	List<Object::Connection> open_before;
	List<Object::Connection> close_before;
	http->get_signal_connection_list("sse_connection_opened", &open_before);
	http->get_signal_connection_list("sse_connection_closed", &close_before);

	{
		JustAMCPServer server;
		server.set_runtime_host(true);
		server.test_start_server();
		if (server.is_server_started()) {
			CHECK(http->get_route_count() > routes_before);
			List<Object::Connection> open_during;
			List<Object::Connection> close_during;
			http->get_signal_connection_list("sse_connection_opened", &open_during);
			http->get_signal_connection_list("sse_connection_closed", &close_during);
			CHECK(open_during.size() == open_before.size() + 1);
			CHECK(close_during.size() == close_before.size() + 1);

			server.test_stop_server();
			CHECK(!server.is_server_started());
			CHECK(http->get_route_count() == routes_before);

			List<Object::Connection> open_after;
			List<Object::Connection> close_after;
			http->get_signal_connection_list("sse_connection_opened", &open_after);
			http->get_signal_connection_list("sse_connection_closed", &close_after);
			CHECK(open_after.size() == open_before.size());
			CHECK(close_after.size() == close_before.size());
		}
	}

	ps->set_setting("blazium/justamcp/server_port", prev_port);
	ps->set_setting("blazium/justamcp/export_port", prev_export);
	ps->set_setting("blazium/justamcp/override_editor_settings", prev_override);
	ps->set_setting("blazium/justamcp/game_control_enabled", prev_game);
#endif
}

#endif
