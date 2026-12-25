/**************************************************************************/
/*  justamcp_runtime_tcp.cpp                                              */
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

#include "justamcp_cli_args.h"
#include "justamcp_project_registry.h"
#include "justamcp_runtime.h"
#include "justamcp_server.h"
#include "tools/justamcp_settings_resolver.h"

#include "core/config/engine.h"
#include "core/config/project_settings.h"
#include "core/crypto/crypto.h"
#include "core/io/json.h"
#include "core/object/callable_mp.h"
#include "core/object/message_queue.h"
#include "core/os/os.h"
#include "core/os/time.h"
#include "scene/main/node.h"
#include "scene/main/scene_tree.h"
#include "scene/main/window.h"
#ifdef TOOLS_ENABLED
#include "tools/justamcp_tool_executor.h"
#endif

void JustAMCPRuntime::_thread_poll_wrapper(void *p_user) {
	JustAMCPRuntime *runtime = (JustAMCPRuntime *)p_user;
	if (runtime) {
		runtime->_thread_poll();
	}
}

void JustAMCPRuntime::_thread_poll() {
	while (!quit_thread) {
		poll();
		OS::get_singleton()->delay_usec(16000);
	}
}

void JustAMCPRuntime::poll() {
	if (!enabled || server.is_null()) {
		return;
	}

	Vector<Ref<StreamPeerTCP>> accepted_clients;
	while (server->is_connection_available()) {
		Ref<StreamPeerTCP> client = server->take_connection();
		if (client.is_valid()) {
			accepted_clients.push_back(client);
		} else {
			break;
		}
	}

	struct PendingMessage {
		Ref<StreamPeerTCP> client;
		String message;
	};
	Vector<PendingMessage> pending_messages;
	Vector<Ref<StreamPeerTCP>> clients_to_remove;
	{
		MutexLock lock(clients_mutex);

		for (int i = 0; i < accepted_clients.size(); i++) {
			Ref<StreamPeerTCP> client = accepted_clients[i];
			clients.push_back(client);
			_debug_print("[MCP Runtime] Client connected");
			call_deferred("emit_signal", "client_connected");
			_send_welcome(client);
		}

		for (int i = 0; i < clients.size(); i++) {
			Ref<StreamPeerTCP> client = clients[i];
			if (client->get_status() != StreamPeerTCP::STATUS_CONNECTED) {
				clients_to_remove.push_back(client);
				continue;
			}

			client->poll();
			int available = client->get_available_bytes();
			if (available > 0) {
				String msg_data = client->get_utf8_string(available);
				String &buf = client_buffers[client];
				buf += msg_data;

				if (buf.length() > 16777216) {
					client->disconnect_from_host();
					clients_to_remove.push_back(client);
					continue;
				}

				int newline_pos = buf.find("\n");
				while (newline_pos != -1) {
					String complete_msg = buf.substr(0, newline_pos);
					buf = buf.substr(newline_pos + 1);
					if (!complete_msg.is_empty()) {
						PendingMessage pending;
						pending.client = client;
						pending.message = complete_msg;
						pending_messages.push_back(pending);
					}
					newline_pos = buf.find("\n");
				}
			}
		}

		for (int i = 0; i < clients_to_remove.size(); i++) {
			Ref<StreamPeerTCP> c = clients_to_remove[i];
			clients.erase(c);
			client_buffers.erase(c);
			_debug_print("[MCP Runtime] Client disconnected");
			call_deferred("emit_signal", "client_disconnected");
		}
	}

	for (int i = 0; i < pending_messages.size(); i++) {
		_handle_message(pending_messages[i].client, pending_messages[i].message);
	}
}

void JustAMCPRuntime::set_port(int p_port) {
	port = p_port;
	if (enabled) {
		_start_server();
	}
}

int JustAMCPRuntime::get_port() const {
	return port;
}

void JustAMCPRuntime::set_enabled(bool p_enabled) {
	ERR_FAIL_COND_MSG(this != get_singleton(), "JustAMCPRuntime: only the module singleton may enable/disable the runtime server.");
	enabled = p_enabled;
	if (enabled) {
		_start_server();
	} else if (!enabled) {
		_cleanup();
	}
}

bool JustAMCPRuntime::is_enabled() const {
	return enabled;
}

void JustAMCPRuntime::_print_handler_callback(void *p_user_data, const String &p_string, bool p_error, bool p_rich) {
	JustAMCPRuntime *runtime = static_cast<JustAMCPRuntime *>(p_user_data);
	if (runtime) {
		runtime->push_error_log(p_string, p_error);
	}
}

void JustAMCPRuntime::push_error_log(const String &p_message, bool p_is_error) {
	MutexLock lock(_error_log_mutex);
	Dictionary entry;
	entry["message"] = p_message;
	if (p_is_error) {
		entry["type"] = "error";
	} else if (p_message.begins_with("WARNING:")) {
		entry["type"] = "warning";
	} else {
		entry["type"] = "log";
	}
	entry["timestamp"] = Time::get_singleton() ? Time::get_singleton()->get_unix_time_from_system() : 0.0;
	if (_error_log_slots.size() != 500) {
		_error_log_slots.resize(500);
	}
	_error_log_slots.write[_error_log_next] = entry;
	_error_log_next = (_error_log_next + 1) % 500;
	if (_error_log_count < 500) {
		_error_log_count++;
	}
	_error_log_written++;
}

static void _justamcp_load_project_scripts_idle() {
	JustAMCPRuntime *runtime = JustAMCPRuntime::get_singleton();
	// Only load while the runtime is enabled: _cleanup() resets project_scripts_loaded, and without
	// this guard a disabled runtime re-instantiates res://mcp/register.gd on the very next frame.
	if (runtime && runtime->is_enabled()) {
		runtime->load_project_mcp_scripts();
	}
}

#ifdef TESTS_ENABLED
void JustAMCPRuntime::test_run_project_scripts_idle_callback() {
	_justamcp_load_project_scripts_idle();
}
#endif

String JustAMCPRuntime::tcp_bind_address() {
	return "127.0.0.1";
}

String JustAMCPRuntime::configured_tcp_token() {
	// The environment goes first, so a token never has to be stored in the project.
	if (OS::get_singleton()) {
		const String env_token = OS::get_singleton()->get_environment("JUSTAMCP_RUNTIME_TOKEN").strip_edges();
		if (!env_token.is_empty()) {
			return env_token;
		}
	}
	if (ProjectSettings::get_singleton() && ProjectSettings::get_singleton()->has_setting("blazium/justamcp/runtime_token")) {
		return String(ProjectSettings::get_singleton()->get_setting("blazium/justamcp/runtime_token")).strip_edges();
	}
	return String();
}

bool JustAMCPRuntime::tcp_token_matches(const String &p_presented) {
	const String expected = configured_tcp_token();
	if (expected.is_empty() || p_presented.is_empty()) {
		return false;
	}
	Ref<Crypto> crypto = Crypto::create();
	if (crypto.is_null()) {
		return false;
	}
	return crypto->constant_time_compare(expected.to_utf8_buffer(), p_presented.to_utf8_buffer());
}

void JustAMCPRuntime::_warn_custom_commands_need_token() {
	WARN_PRINT_ONCE("[MCP Runtime] Commands from register_custom_command() cannot be called from outside, because the raw TCP connection of this game has no token. Set the project setting blazium/justamcp/runtime_token or the environment variable JUSTAMCP_RUNTIME_TOKEN. Tools from register_tool() work without it.");
}

void JustAMCPRuntime::_start_server() {
	if (JustAMCPCliArgs::skip_mcp_server()) {
		return;
	}
	if (!JustAMCPSettingsResolver::resolve_runtime_enabled()) {
		return;
	}

	port = JustAMCPSettingsResolver::resolve_runtime_port();
	if (JustAMCPSettingsResolver::runtime_port_conflicts_with_editor()) {
		ERR_PRINT(vformat("[MCP Runtime] Game port %d equals the editor MCP port. Set blazium/justamcp/export_port or --mcp-game-port.", port));
		return;
	}
	enabled = true;

	bool start_http_host = true;
#ifdef TOOLS_ENABLED
	if (Engine::get_singleton() && Engine::get_singleton()->is_editor_hint()) {
		start_http_host = false;
	}
#endif
	if (start_http_host) {
		if (!http_host) {
			http_host = memnew(JustAMCPServer);
			http_host->set_runtime_host(true);
		}
		http_host->start_listening();
		if (http_host->is_server_started() && http_host->get_listening_port() > 0) {
			port = http_host->get_listening_port();
		}
		if (Object::cast_to<SceneTree>(OS::get_singleton()->get_main_loop())) {
			load_project_mcp_scripts();
		} else if (!project_scripts_idle_hooked) {
			// Idle callbacks are permanent and run every frame; register once only.
			project_scripts_idle_hooked = true;
			SceneTree::add_idle_callback(_justamcp_load_project_scripts_idle);
		}
	}
#ifdef TOOLS_ENABLED
	// In editor processes, editor tools already call JustAMCPRuntime::get_singleton()->execute_command()
	// directly in-process. Do not bind the raw TCP bridge on port 6507, which otherwise returns a
	// non-HTTP JSON welcome to HTTP clients and collides with Play Mode's game HTTP MCP host.
	if (Engine::get_singleton() && Engine::get_singleton()->is_editor_hint()) {
		return;
	}
#endif

	if (server.is_valid() && server->is_listening()) {
		server->stop();
	}

	if (configured_tcp_token().is_empty()) {
		tcp_off_without_token = true;
		if (http_host && http_host->is_server_started()) {
			// MCP clients use the HTTP address. Only custom commands need the raw connection.
			if (!_custom_commands.is_empty()) {
				_warn_custom_commands_need_token();
			}
			print_line(vformat("BLAZIUM_READY:{\"proto\":\"blazium/1\",\"port\":%d,\"engine\":\"Blazium\",\"mcp\":\"http://127.0.0.1:%d/mcp\"}", port, port));
		} else {
			ERR_PRINT("[MCP Runtime] The raw TCP connection of this game is off, because it has no token. Set the project setting blazium/justamcp/runtime_token or the environment variable JUSTAMCP_RUNTIME_TOKEN.");
			enabled = false;
		}
		return;
	}
	tcp_off_without_token = false;
	const String bind_address = tcp_bind_address();

	int tcp_port = port;
	if (http_host && http_host->is_server_started()) {
		tcp_port = port + 1;
		if (tcp_port == JustAMCPSettingsResolver::resolve_server_port()) {
			tcp_port++;
		}
	}

	Error err = server->listen(tcp_port, bind_address);
	if (err != OK) {
		const int retry_port = tcp_port + 1;
		if (retry_port != JustAMCPSettingsResolver::resolve_server_port()) {
			err = server->listen(retry_port, bind_address);
			if (err == OK) {
				tcp_port = retry_port;
			}
		}
	}
	if (err != OK) {
		ERR_PRINT(vformat("[MCP Runtime] Failed to start TCP bridge on port %d: %d", tcp_port, err));
		if (!http_host || !http_host->is_server_started()) {
			enabled = false;
		}
	} else {
		_debug_print(vformat("[MCP Runtime] TCP bridge listening on port %d", tcp_port));
		if (!http_host || !http_host->is_server_started()) {
			print_line(vformat("BLAZIUM_READY:{\"proto\":\"blazium/1\",\"port\":%d,\"engine\":\"Blazium\"}", tcp_port));
		}
		quit_thread = false;
		if (!server_thread) {
			server_thread = memnew(Thread);
		}
		if (!server_thread->is_started()) {
			server_thread->start(_thread_poll_wrapper, this);
		}
	}
	if (http_host && http_host->is_server_started()) {
		_debug_print(vformat("[MCP Runtime] HTTP MCP host listening on port %d", port));
		print_line(vformat("BLAZIUM_READY:{\"proto\":\"blazium/1\",\"port\":%d,\"engine\":\"Blazium\",\"mcp\":\"http://127.0.0.1:%d/mcp\"}", port, port));
	}
}

void JustAMCPRuntime::_clear_watched_signals() {
	SceneTree *tree = OS::get_singleton() ? Object::cast_to<SceneTree>(OS::get_singleton()->get_main_loop()) : nullptr;
	if (!tree) {
		tree = SceneTree::get_singleton();
	}
	Window *root = tree ? tree->get_root() : nullptr;
	for (const KeyValue<String, Callable> &E : watched_signals) {
		if (root) {
			const int sep = E.key.rfind(":");
			if (sep > 0) {
				const String node_path = E.key.substr(0, sep);
				const String signal_name = E.key.substr(sep + 1);
				if (Node *node = root->get_node_or_null(node_path)) {
					if (node->is_connected(signal_name, E.value)) {
						node->disconnect(signal_name, E.value);
					}
				}
			}
		}
	}
	watched_signals.clear();
}

void JustAMCPRuntime::_release_project_mcp_instances(bool p_tree_exiting) {
	JustAMCPProjectRegistry::clear();
	for (int i = 0; i < project_mcp_instances.size(); i++) {
		// The SceneTree may already have freed the node (normal shutdown: OS::delete_main_loop()
		// runs before uninitialize_modules(SCENE)). Resolve through ObjectDB, never a raw pointer.
		Object *inst = ObjectDB::get_instance(project_mcp_instances[i]);
		if (!inst) {
			continue;
		}
		Node *node = Object::cast_to<Node>(inst);
		if (p_tree_exiting) {
			// During SceneTree::finalize(), root is about to memdelete all of its children;
			// leave tree-owned nodes to root and only free non-Node or detached orphan instances
			// while ScriptServer languages are still alive.
			if (node && (node->get_parent() || node->is_inside_tree())) {
				continue;
			}
			memdelete(inst);
			continue;
		}
		if (node && node->is_inside_tree() && SceneTree::get_singleton()) {
			node->queue_free();
			continue;
		}
		if (node && node->get_parent()) {
			node->get_parent()->remove_child(node);
		}
		memdelete(inst);
	}
	project_mcp_instances.clear();
	project_mcp_refs.clear();
}

void JustAMCPRuntime::_on_scene_tree_exiting() {
	_tree_exit_root_id = ObjectID();
	_clear_watched_signals();
	_custom_commands.clear();
	_release_project_mcp_instances(true);
	project_scripts_loaded = false;
}

void JustAMCPRuntime::_cleanup() {
	quit_thread = true;
	if (server_thread) {
		if (server_thread->is_started()) {
			server_thread->wait_to_finish();
		}
		memdelete(server_thread);
		server_thread = nullptr;
	}

#ifdef TOOLS_ENABLED
	if (executor) {
		memdelete(executor);
		executor = nullptr;
	}
#endif
	if (http_host) {
		memdelete(http_host);
		http_host = nullptr;
	}
	_disconnect_tree_exiting();
	_clear_watched_signals();
	_custom_commands.clear();
	_release_project_mcp_instances(false);
	project_scripts_loaded = false;

	{
		MutexLock lock(clients_mutex);
		for (int i = 0; i < clients.size(); i++) {
			if (clients[i].is_valid()) {
				clients[i]->disconnect_from_host();
			}
		}
		clients.clear();
		client_buffers.clear();
	}

	if (server.is_valid()) {
		server->stop();
	}
}

void JustAMCPRuntime::_send_welcome(Ref<StreamPeerTCP> p_client) {
	Dictionary welcome;
	welcome["type"] = "welcome";
	welcome["engine"] = "Blazium JustAMCP";
	welcome["protocol_version"] = "1.0";
	welcome["godot_version"] = Engine::get_singleton()->get_version_info();
	welcome["project_name"] = ProjectSettings::get_singleton()->get_setting("application/config/name", "Unknown");
	_send_response(p_client, welcome);
}

void JustAMCPRuntime::_send_response(Ref<StreamPeerTCP> p_client, const Dictionary &p_data) {
	if (p_client.is_valid() && p_client->get_status() == StreamPeerTCP::STATUS_CONNECTED) {
		String json_str = JSON::stringify(p_data) + "\n";
		p_client->put_utf8_string(json_str);
	}
}

void JustAMCPRuntime::_send_error(Ref<StreamPeerTCP> p_client, const String &p_message) {
	Dictionary err;
	err["type"] = "error";
	err["message"] = p_message;
	_send_response(p_client, err);
}

void JustAMCPRuntime::_handle_message(Ref<StreamPeerTCP> p_client, const String &p_data) {
	Ref<JSON> json;
	json.instantiate();
	Error err = json->parse(p_data);
	if (err != OK) {
		_send_error(p_client, "Invalid JSON: " + json->get_error_message());
		return;
	}

	Variant result = json->get_data();
	if (result.get_type() != Variant::DICTIONARY) {
		_send_error(p_client, "Message must be an object");
		return;
	}

	Dictionary message = result;
	const String presented = message.get("token", "");
	if (!tcp_token_matches(presented)) {
		_send_error(p_client, "Token required. Send \"token\" with each message. It must match the project setting blazium/justamcp/runtime_token or the environment variable JUSTAMCP_RUNTIME_TOKEN of the game.");
		return;
	}
	String command = message.get("command", "");
	Dictionary params = message.get("params", Dictionary());
	Variant request_id = message.get("id", Variant());

	call_deferred("emit_signal", "command_received", command, params);

	MessageQueue::get_singleton()->push_callable(callable_mp(this, &JustAMCPRuntime::_deferred_execute_command), p_client, command, params, request_id);
}

void JustAMCPRuntime::_deferred_execute_command(Ref<StreamPeerTCP> p_client, String p_command, Dictionary p_params, Variant p_request_id) {
	Dictionary response_data = execute_command(p_command, p_params);
	if (p_request_id.get_type() != Variant::NIL && p_request_id.get_type() != Variant::OBJECT) {
		response_data["id"] = p_request_id;
	}
	_send_response(p_client, response_data);
}
