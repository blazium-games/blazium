/**************************************************************************/
/*  test_justamcp_runtime_export.h                                        */
/**************************************************************************/
/*                         This file is part of:                          */
/*                             BLAZIUM ENGINE                             */
/*                          https://blazium.app                           */
/**************************************************************************/

#pragma once

#include "tests/test_macros.h"

void test_justamcp_skip_autowork_unless_enable_mcp();
void test_justamcp_instantiate_gates();
void test_justamcp_runtime_port_is_editor_plus_one();
void test_justamcp_register_tool_in_tools_list();
void test_justamcp_runtime_host_list_is_project_only();
void test_justamcp_runtime_host_refuses_editor_port();
void test_justamcp_project_mcp_name_and_dir_validation();
void test_justamcp_runtime_host_call_and_get();
void test_justamcp_invalid_ports_are_rejected();
void test_justamcp_project_node_freed_before_runtime_cleanup();
void test_justamcp_project_refcounted_script_lifetime();
void test_justamcp_disabled_runtime_idle_guard();
void test_justamcp_project_registry_reentrant_call();
void test_justamcp_server_stop_unregisters_routes_and_signals();

TEST_CASE("[Modules][JustAMCP] Autowork skips MCP unless --enable-mcp") {
	test_justamcp_skip_autowork_unless_enable_mcp();
}

TEST_CASE("[Modules][JustAMCP] instantiate gates") {
	test_justamcp_instantiate_gates();
}

TEST_CASE("[Modules][JustAMCP] game port is editor plus one") {
	test_justamcp_runtime_port_is_editor_plus_one();
}

TEST_CASE("[Modules][JustAMCP] register_tool appears in tools/list") {
	test_justamcp_register_tool_in_tools_list();
}

TEST_CASE("[Modules][JustAMCP] runtime-host list is project tools only") {
	test_justamcp_runtime_host_list_is_project_only();
}

TEST_CASE("[Modules][JustAMCP] runtime host refuses editor port") {
	test_justamcp_runtime_host_refuses_editor_port();
}

TEST_CASE("[Modules][JustAMCP] project MCP name and dir validation") {
	test_justamcp_project_mcp_name_and_dir_validation();
}

TEST_CASE("[Modules][JustAMCP] runtime-host tools/call and prompts/get") {
	test_justamcp_runtime_host_call_and_get();
}

TEST_CASE("[Modules][JustAMCP] invalid MCP ports are rejected") {
	test_justamcp_invalid_ports_are_rejected();
}

TEST_CASE("[Modules][JustAMCP] project Node freed before runtime cleanup does not UAF") {
	test_justamcp_project_node_freed_before_runtime_cleanup();
}

TEST_CASE("[Modules][JustAMCP] RefCounted project script lifetime and cleanup") {
	test_justamcp_project_refcounted_script_lifetime();
}

TEST_CASE("[Modules][JustAMCP] disabled runtime idle callback does not reload scripts") {
	test_justamcp_disabled_runtime_idle_guard();
}

TEST_CASE("[Modules][JustAMCP] project registry re-entrant call_tool and call_prompt") {
	test_justamcp_project_registry_reentrant_call();
}

TEST_CASE("[Modules][JustAMCP] JustAMCPServer stop unregisters all routes and SSE signals") {
	test_justamcp_server_stop_unregisters_routes_and_signals();
}
