/**************************************************************************/
/*  justaacp_client.cpp                                                   */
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

#include "justaacp_client.h"

#include "justaacp_security.h"

#include "core/config/project_settings.h"
#include "core/io/dir_access.h"
#include "core/io/json.h"
#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "editor/editor_node.h"
#include "editor/editor_undo_redo_manager.h"
#include "editor/file_system/editor_file_system.h"
#include "editor/script/script_editor_plugin.h"
#include "scene/gui/code_edit.h"

#include "modules/modules_enabled.gen.h"

#ifdef MODULE_JUSTAMCP_ENABLED
#include "modules/justamcp/justamcp_server.h"
#include "modules/justamcp/tools/justamcp_settings_resolver.h"
#include "modules/justamcp/tools/justamcp_tool_executor.h"
#endif
#ifdef MODULE_AI_CONTEXT_ENABLED
#include "modules/ai_context/ai_memory_store.h"
#endif
#ifdef MODULE_LLAMA_CPP_ENABLED
#include "modules/llama_cpp/llama_cpp.h"
#endif
#ifdef MODULE_SHERPA_ONNX_ENABLED
#include "modules/sherpa_onnx/sherpa_onnx.h"
#endif

void JustAACPClient::_bind_methods() {
	ClassDB::bind_method(D_METHOD("_on_json_rpc_message", "msg"), &JustAACPClient::_on_json_rpc_message);
	ClassDB::bind_method(D_METHOD("_on_stderr_line", "line"), &JustAACPClient::_on_stderr_line);
	ClassDB::bind_method(D_METHOD("_on_process_disconnected", "reason"), &JustAACPClient::_on_process_disconnected);

	ClassDB::bind_method(D_METHOD("start_agent", "command", "args", "workspace_root"), &JustAACPClient::start_agent);
	ClassDB::bind_method(D_METHOD("stop_agent"), &JustAACPClient::stop_agent);
	ClassDB::bind_method(D_METHOD("is_connected_to_agent"), &JustAACPClient::is_connected_to_agent);
	ClassDB::bind_method(D_METHOD("is_initialized"), &JustAACPClient::is_initialized);
	ClassDB::bind_method(D_METHOD("get_session_id"), &JustAACPClient::get_session_id);
	ClassDB::bind_method(D_METHOD("get_current_mode"), &JustAACPClient::get_current_mode);
	ClassDB::bind_method(D_METHOD("get_available_commands"), &JustAACPClient::get_available_commands);
	ClassDB::bind_method(D_METHOD("get_config_options"), &JustAACPClient::get_config_options);
	ClassDB::bind_method(D_METHOD("set_workspace_root", "root"), &JustAACPClient::set_workspace_root);
	ClassDB::bind_method(D_METHOD("get_workspace_root"), &JustAACPClient::get_workspace_root);
	ClassDB::bind_method(D_METHOD("send_initialize"), &JustAACPClient::send_initialize);
	ClassDB::bind_method(D_METHOD("send_session_new", "cwd"), &JustAACPClient::send_session_new, DEFVAL(String()));
	ClassDB::bind_method(D_METHOD("send_session_load", "session_id", "cwd"), &JustAACPClient::send_session_load, DEFVAL(String()));
	ClassDB::bind_method(D_METHOD("send_session_list"), &JustAACPClient::send_session_list);
	ClassDB::bind_method(D_METHOD("send_session_prompt", "text"), &JustAACPClient::send_session_prompt);
	ClassDB::bind_method(D_METHOD("send_session_cancel"), &JustAACPClient::send_session_cancel);
	ClassDB::bind_method(D_METHOD("send_session_set_mode", "mode_id"), &JustAACPClient::send_session_set_mode);
	ClassDB::bind_method(D_METHOD("send_session_set_config_option", "config_id", "value"), &JustAACPClient::send_session_set_config_option);
	ClassDB::bind_method(D_METHOD("respond_permission", "request_id", "outcome", "option_id"), &JustAACPClient::respond_permission, DEFVAL(String()));
	ClassDB::bind_method(D_METHOD("respond_elicitation", "request_id", "action", "content"), &JustAACPClient::respond_elicitation, DEFVAL(Dictionary()));
	ClassDB::bind_method(D_METHOD("build_session_new_params", "cwd"), &JustAACPClient::build_session_new_params);
	ClassDB::bind_static_method("JustAACPClient", D_METHOD("get_local_ai_capabilities"), &JustAACPClient::get_local_ai_capabilities);
	ClassDB::bind_method(D_METHOD("handle_incoming_message", "msg"), &JustAACPClient::handle_incoming_message);
	ClassDB::bind_method(D_METHOD("set_capture_outbound_for_tests", "enable"), &JustAACPClient::set_capture_outbound_for_tests);
	ClassDB::bind_method(D_METHOD("take_test_outbound_messages"), &JustAACPClient::take_test_outbound_messages);

	ADD_SIGNAL(MethodInfo("connected"));
	ADD_SIGNAL(MethodInfo("initialized", PropertyInfo(Variant::DICTIONARY, "info")));
	ADD_SIGNAL(MethodInfo("disconnected", PropertyInfo(Variant::STRING, "reason")));
	ADD_SIGNAL(MethodInfo("session_ready", PropertyInfo(Variant::STRING, "session_id"), PropertyInfo(Variant::DICTIONARY, "details")));
	ADD_SIGNAL(MethodInfo("agent_message_chunk", PropertyInfo(Variant::STRING, "text")));
	ADD_SIGNAL(MethodInfo("agent_thought_chunk", PropertyInfo(Variant::STRING, "text")));
	ADD_SIGNAL(MethodInfo("tool_call_updated", PropertyInfo(Variant::DICTIONARY, "tool_call")));
	ADD_SIGNAL(MethodInfo("plan_updated", PropertyInfo(Variant::ARRAY, "entries")));
	ADD_SIGNAL(MethodInfo("commands_updated", PropertyInfo(Variant::ARRAY, "commands")));
	ADD_SIGNAL(MethodInfo("mode_updated", PropertyInfo(Variant::STRING, "mode_id")));
	ADD_SIGNAL(MethodInfo("config_options_updated", PropertyInfo(Variant::ARRAY, "options")));
	ADD_SIGNAL(MethodInfo("usage_updated", PropertyInfo(Variant::DICTIONARY, "usage")));
	ADD_SIGNAL(MethodInfo("prompt_completed", PropertyInfo(Variant::DICTIONARY, "result")));
	ADD_SIGNAL(MethodInfo("permission_requested", PropertyInfo(Variant::NIL, "request_id"), PropertyInfo(Variant::DICTIONARY, "params")));
	ADD_SIGNAL(MethodInfo("elicitation_requested", PropertyInfo(Variant::NIL, "request_id"), PropertyInfo(Variant::DICTIONARY, "params")));
	ADD_SIGNAL(MethodInfo("stderr_received", PropertyInfo(Variant::STRING, "line")));
	ADD_SIGNAL(MethodInfo("protocol_error", PropertyInfo(Variant::STRING, "message")));
}

JustAACPClient::JustAACPClient() {
	if (ProjectSettings::get_singleton()) {
		workspace_root = JustAACPSecurity::normalize_path(ProjectSettings::get_singleton()->globalize_path("res://"));
	}
}

JustAACPClient::~JustAACPClient() {
	stop_agent();
}

void JustAACPClient::_stdout_reader_func(void *p_userdata) {
	static_cast<JustAACPClient *>(p_userdata)->_read_agent_stream(false);
}

void JustAACPClient::_stderr_reader_func(void *p_userdata) {
	static_cast<JustAACPClient *>(p_userdata)->_read_agent_stream(true);
}

void JustAACPClient::_read_agent_stream(bool p_stderr) {
	Ref<FileAccess> pipe = p_stderr ? agent_stderr : agent_stdio;
	Vector<uint8_t> pending;
	auto dispatch_line = [&]() {
		if (pending.is_empty()) {
			return;
		}
		const String line = String::utf8((const char *)pending.ptr(), pending.size());
		pending.clear();
		const String trimmed = line.strip_edges();
		if (trimmed.is_empty()) {
			return;
		}
		if (p_stderr) {
			call_deferred(SNAME("_on_stderr_line"), line);
			return;
		}
		JSON json;
		if (json.parse(trimmed) == OK && json.get_data().get_type() == Variant::DICTIONARY) {
			call_deferred(SNAME("_on_json_rpc_message"), json.get_data());
		} else {
			call_deferred(SNAME("_on_stderr_line"), "[stdout] " + trimmed);
		}
	};

	// A partial JSON line must never block shutdown, even if a grandchild holds the pipe open.
	uint8_t buffer[4096];
	while (!stop_requested.load() && pipe.is_valid() && pipe->is_open()) {
		const uint64_t available = pipe->get_length();
		if (available == 0) {
			if (pipe->eof_reached() || (agent_pid > 0 && !OS::get_singleton()->is_process_running(agent_pid))) {
				dispatch_line();
				break;
			}
			OS::get_singleton()->delay_usec(5000);
			continue;
		}
		const uint64_t count = pipe->get_buffer(buffer, MIN(available, sizeof(buffer)));
		if (count == 0 || count > sizeof(buffer)) {
			break;
		}
		for (uint64_t i = 0; i < count; i++) {
			if (buffer[i] == '\n') {
				dispatch_line();
			} else if (buffer[i] != '\r') {
				pending.push_back(buffer[i]);
			}
		}
	}
	if (!p_stderr && !stop_requested.load()) {
		call_deferred(SNAME("_on_process_disconnected"), "ACP agent stream closed.");
	}
}

Error JustAACPClient::start_agent(const String &p_command, const PackedStringArray &p_args, const String &p_workspace_root) {
	stop_agent();
	if (p_command.strip_edges().is_empty()) {
		return ERR_INVALID_PARAMETER;
	}
	if (!p_workspace_root.is_empty()) {
		workspace_root = JustAACPSecurity::normalize_path(p_workspace_root);
	}
	List<String> args;
	for (int i = 0; i < p_args.size(); i++) {
		args.push_back(p_args[i]);
	}
	Dictionary proc = OS::get_singleton()->execute_with_pipe(p_command, args, false);
	if (proc.is_empty() || !proc.has("stdio")) {
		return ERR_CANT_CREATE;
	}
	agent_stdio = proc.get("stdio", Variant());
	agent_stderr = proc.get("stderr", Variant());
	agent_pid = int64_t(proc.get("pid", 0));
	if (agent_stdio.is_null()) {
		return ERR_CANT_CREATE;
	}
	stop_requested.store(false);
	connected = true;
	initialized = false;
	active_session_id = "";
	reader_thread.start(_stdout_reader_func, this);
	if (agent_stderr.is_valid()) {
		stderr_thread.start(_stderr_reader_func, this);
	}
	emit_signal("connected");
	send_initialize();
	return OK;
}

void JustAACPClient::stop_agent() {
	stop_requested.store(true);
	if (agent_pid > 0 && OS::get_singleton()) {
		OS::get_singleton()->kill(agent_pid);
	}
	if (reader_thread.is_started()) {
		reader_thread.wait_to_finish();
	}
	if (stderr_thread.is_started()) {
		stderr_thread.wait_to_finish();
	}
	if (agent_stdio.is_valid()) {
		agent_stdio->close();
	}
	if (agent_stderr.is_valid()) {
		agent_stderr->close();
	}
	agent_stdio.unref();
	agent_stderr.unref();
	agent_pid = 0;
	connected = false;
	initialized = false;
	active_session_id = "";
	pending_requests.clear();

	for (KeyValue<String, TerminalSession> &E : terminals) {
		if (E.value.pid > 0 && OS::get_singleton()) {
			OS::get_singleton()->kill(E.value.pid);
		}
		if (E.value.stdio.is_valid()) {
			E.value.stdio->close();
		}
		if (E.value.stderr_pipe.is_valid()) {
			E.value.stderr_pipe->close();
		}
	}
	terminals.clear();
}

void JustAACPClient::_on_stderr_line(const String &p_line) {
	emit_signal("stderr_received", p_line);
}

void JustAACPClient::_on_process_disconnected(const String &p_reason) {
	connected = false;
	initialized = false;
	emit_signal("disconnected", p_reason);
}

bool JustAACPClient::_send_json_line(const Dictionary &p_msg) {
	if (capture_outbound_for_tests) {
		test_outbound_messages.push_back(p_msg.duplicate(true));
	}
	MutexLock lock(write_mutex);
	if (agent_stdio.is_null() || !agent_stdio->is_open()) {
		return capture_outbound_for_tests;
	}
	const String line = JSON::stringify(p_msg) + "\n";
	CharString utf8 = line.utf8();
	agent_stdio->store_buffer(reinterpret_cast<const uint8_t *>(utf8.get_data()), utf8.length());
	agent_stdio->flush();
	return true;
}

int64_t JustAACPClient::_send_request(const String &p_method, const Dictionary &p_params) {
	const int64_t id = next_request_id++;
	pending_requests[id] = p_method;
	Dictionary msg;
	msg["jsonrpc"] = "2.0";
	msg["id"] = id;
	msg["method"] = p_method;
	msg["params"] = p_params;
	_send_json_line(msg);
	return id;
}

void JustAACPClient::_send_notification(const String &p_method, const Dictionary &p_params) {
	Dictionary msg;
	msg["jsonrpc"] = "2.0";
	msg["method"] = p_method;
	msg["params"] = p_params;
	_send_json_line(msg);
}

void JustAACPClient::_send_response(const Variant &p_id, const Variant &p_result) {
	Dictionary msg;
	msg["jsonrpc"] = "2.0";
	msg["id"] = p_id;
	msg["result"] = p_result;
	_send_json_line(msg);
}

void JustAACPClient::_send_error(const Variant &p_id, int p_code, const String &p_message) {
	Dictionary err;
	err["code"] = p_code;
	err["message"] = p_message;
	Dictionary msg;
	msg["jsonrpc"] = "2.0";
	msg["id"] = p_id;
	msg["error"] = err;
	_send_json_line(msg);
}

int64_t JustAACPClient::send_initialize() {
	Dictionary fs_cap;
	fs_cap["readTextFile"] = true;
	fs_cap["writeTextFile"] = true;

	Dictionary caps;
	caps["fs"] = fs_cap;
	caps["terminal"] = true;

	Dictionary client_info;
	client_info["name"] = "blazium-editor";
	client_info["title"] = "Blazium Editor ACP Client";
	client_info["version"] = "1.0.0";

	Dictionary params;
	params["protocolVersion"] = 1;
	params["clientCapabilities"] = caps;
	params["clientInfo"] = client_info;
	return _send_request("initialize", params);
}

Dictionary JustAACPClient::build_session_new_params(const String &p_cwd) const {
	Dictionary params;
	const String cwd = p_cwd.is_empty() ? workspace_root : JustAACPSecurity::normalize_path(p_cwd);
	params["cwd"] = cwd;

	Array mcp_servers;

	// Inject live Blazium Editor JustAMCP Streamable HTTP server only when actively running.
	Array cli_env;
#ifdef MODULE_JUSTAMCP_ENABLED
	if (JustAMCPServer *srv = JustAMCPServer::get_singleton(); srv && srv->is_server_started() && srv->get_listening_port() > 0) {
		const int port = srv->get_listening_port();
		const String mcp_url = vformat("http://127.0.0.1:%d/mcp", port);
		Dictionary http_srv;
		http_srv["type"] = "http";
		http_srv["name"] = "blazium-editor-mcp";
		http_srv["url"] = mcp_url;

		Array headers;
		const bool oauth_enabled = JustAMCPSettingsResolver::resolve_bool("blazium/justamcp/oauth_enabled", false);
		const String client_id = JustAMCPSettingsResolver::resolve_string("blazium/justamcp/client_id");
		const String client_secret = JustAMCPSettingsResolver::resolve_string("blazium/justamcp/client_secret");
		const String bearer = JustAMCPToolExecutor::instance_bearer();
		if (oauth_enabled && !client_id.is_empty() && !client_secret.is_empty()) {
			Dictionary cid_hdr;
			cid_hdr["name"] = "X-Client-Id";
			cid_hdr["value"] = client_id;
			headers.push_back(cid_hdr);
			Dictionary sec_hdr;
			sec_hdr["name"] = "X-Client-Secret";
			sec_hdr["value"] = client_secret;
			headers.push_back(sec_hdr);
		} else if (!bearer.is_empty()) {
			Dictionary auth;
			auth["name"] = "Authorization";
			auth["value"] = "Bearer " + bearer;
			headers.push_back(auth);
		}
		if (!headers.is_empty()) {
			http_srv["headers"] = headers;
		}
		mcp_servers.push_back(http_srv);

		Dictionary url_env;
		url_env["name"] = "BLAZIUM_MCP_URL";
		url_env["value"] = mcp_url;
		cli_env.push_back(url_env);
		if (!bearer.is_empty()) {
			Dictionary tok_env;
			tok_env["name"] = "BLAZIUM_MCP_TOKEN";
			tok_env["value"] = bearer;
			cli_env.push_back(tok_env);
		}
	}
#endif

	// Also inject blazium-cli mcp Code-Mode stdio server for compact 3-tool discovery & execution.
	Dictionary cli_srv;
	cli_srv["name"] = "blazium-cli-mcp";
#ifdef WINDOWS_ENABLED
	cli_srv["command"] = "blazium-cli.exe";
#else
	cli_srv["command"] = "blazium-cli";
#endif
	Array cli_args;
	cli_args.push_back("mcp");
	cli_srv["args"] = cli_args;
	cli_srv["env"] = cli_env;
	mcp_servers.push_back(cli_srv);

	params["mcpServers"] = mcp_servers;

	Dictionary meta;
	meta["blaziumAiCapabilities"] = get_local_ai_capabilities();
	params["_meta"] = meta;
	return params;
}

Dictionary JustAACPClient::get_local_ai_capabilities() {
	Dictionary caps;
#ifdef MODULE_AI_CONTEXT_ENABLED
	caps["ai_context_enabled"] = true;
	caps["sqlite3_available"] = AIMemoryStore::is_sqlite3_available();
#else
	caps["ai_context_enabled"] = false;
	caps["sqlite3_available"] = false;
#endif
#ifdef MODULE_LLAMA_CPP_ENABLED
	LlamaCpp *llama = LlamaCpp::get_singleton();
	caps["llama_cpp_enabled"] = true;
	caps["llama_cpp_loaded"] = llama && llama->is_library_loaded();
#else
	caps["llama_cpp_enabled"] = false;
	caps["llama_cpp_loaded"] = false;
#endif
#ifdef MODULE_SHERPA_ONNX_ENABLED
	SherpaOnnx *sherpa = SherpaOnnx::get_singleton();
	caps["sherpa_onnx_enabled"] = true;
	caps["sherpa_onnx_loaded"] = sherpa && sherpa->is_library_loaded();
#else
	caps["sherpa_onnx_enabled"] = false;
	caps["sherpa_onnx_loaded"] = false;
#endif
#ifdef MODULE_AI_CONTROLLER_ENABLED
	caps["ai_controller_enabled"] = true;
#else
	caps["ai_controller_enabled"] = false;
#endif
	return caps;
}

int64_t JustAACPClient::send_session_new(const String &p_cwd) {
	return _send_request("session/new", build_session_new_params(p_cwd));
}

int64_t JustAACPClient::send_session_load(const String &p_session_id, const String &p_cwd) {
	Dictionary params = build_session_new_params(p_cwd);
	params["sessionId"] = p_session_id;
	return _send_request("session/load", params);
}

int64_t JustAACPClient::send_session_list() {
	Dictionary params;
	if (!workspace_root.is_empty()) {
		params["cwd"] = workspace_root;
	}
	return _send_request("session/list", params);
}

int64_t JustAACPClient::send_session_prompt(const String &p_text) {
	Dictionary block;
	block["type"] = "text";
	block["text"] = p_text;
	Array prompt;
	prompt.push_back(block);
	Dictionary params;
	params["sessionId"] = active_session_id;
	params["prompt"] = prompt;
	return _send_request("session/prompt", params);
}

void JustAACPClient::send_session_cancel() {
	if (active_session_id.is_empty()) {
		return;
	}
	Dictionary params;
	params["sessionId"] = active_session_id;
	_send_notification("session/cancel", params);
}

int64_t JustAACPClient::send_session_set_mode(const String &p_mode_id) {
	Dictionary params;
	params["sessionId"] = active_session_id;
	params["modeId"] = p_mode_id;
	return _send_request("session/set_mode", params);
}

int64_t JustAACPClient::send_session_set_config_option(const String &p_config_id, const String &p_value) {
	Dictionary params;
	params["sessionId"] = active_session_id;
	params["configId"] = p_config_id;
	params["value"] = p_value;
	return _send_request("session/set_config_option", params);
}

void JustAACPClient::respond_permission(const Variant &p_request_id, const String &p_outcome, const String &p_option_id) {
	Dictionary outcome;
	if (p_outcome == "cancelled") {
		outcome["outcome"] = "cancelled";
	} else {
		outcome["outcome"] = "selected";
		outcome["optionId"] = p_option_id.is_empty() ? p_outcome : p_option_id;
	}
	Dictionary res;
	res["outcome"] = outcome;
	_send_response(p_request_id, res);
}

void JustAACPClient::respond_elicitation(const Variant &p_request_id, const String &p_action, const Dictionary &p_content) {
	Dictionary res;
	res["action"] = p_action;
	if (!p_content.is_empty()) {
		res["content"] = p_content;
	}
	_send_response(p_request_id, res);
}

Array JustAACPClient::take_test_outbound_messages() {
	Array out = test_outbound_messages.duplicate(true);
	test_outbound_messages.clear();
	return out;
}

void JustAACPClient::_on_json_rpc_message(const Dictionary &p_msg) {
	handle_incoming_message(p_msg);
}

void JustAACPClient::handle_incoming_message(const Dictionary &p_msg) {
	const bool has_method = p_msg.has("method") && p_msg["method"].get_type() == Variant::STRING;
	const bool has_id = p_msg.has("id") && p_msg["id"].get_type() != Variant::NIL;

	if (has_method && !has_id) {
		const String method = String(p_msg["method"]);
		const Dictionary params = p_msg.get("params", Dictionary());
		if (method == "session/update") {
			_handle_session_update(params);
		}
		return;
	}

	if (has_method && has_id) {
		_handle_agent_request(p_msg);
		return;
	}

	if (has_id && (p_msg.has("result") || p_msg.has("error"))) {
		_handle_response(p_msg);
	}
}

void JustAACPClient::_handle_response(const Dictionary &p_msg) {
	const int64_t id = int64_t(p_msg.get("id", -1));
	String method;
	if (pending_requests.has(id)) {
		method = pending_requests[id];
		pending_requests.erase(id);
	}

	if (p_msg.has("error") && p_msg["error"].get_type() == Variant::DICTIONARY) {
		const Dictionary err = p_msg["error"];
		emit_signal("protocol_error", vformat("%s error (%d): %s", method, int(err.get("code", -1)), String(err.get("message", "Unknown error"))));
		return;
	}

	const Dictionary res = p_msg.get("result", Dictionary());
	if (method == "initialize") {
		initialized = true;
		agent_capabilities = res.get("agentCapabilities", Dictionary());
		emit_signal("initialized", res);
		send_session_new();
	} else if (method == "session/new" || method == "session/load") {
		active_session_id = String(res.get("sessionId", ""));
		if (res.has("modes") && res["modes"].get_type() == Variant::DICTIONARY) {
			current_mode = String(Dictionary(res["modes"]).get("currentModeId", ""));
			if (!current_mode.is_empty()) {
				emit_signal("mode_updated", current_mode);
			}
		}
		if (res.has("configOptions") && res["configOptions"].get_type() == Variant::ARRAY) {
			config_options = res["configOptions"];
			emit_signal("config_options_updated", config_options);
		}
		emit_signal("session_ready", active_session_id, res);
	} else if (method == "session/prompt") {
		emit_signal("prompt_completed", res);
	} else if (method == "session/set_config_option") {
		if (res.has("configOptions") && res["configOptions"].get_type() == Variant::ARRAY) {
			config_options = res["configOptions"];
			emit_signal("config_options_updated", config_options);
		}
	}
}

void JustAACPClient::_handle_session_update(const Dictionary &p_params) {
	const Dictionary update = p_params.has("update") && p_params["update"].get_type() == Variant::DICTIONARY
			? Dictionary(p_params["update"])
			: p_params;
	const String kind = String(update.get("sessionUpdate", update.get("type", "")));

	if (kind == "agent_message_chunk") {
		String text;
		if (update.has("content") && update["content"].get_type() == Variant::DICTIONARY) {
			text = String(Dictionary(update["content"]).get("text", ""));
		} else {
			text = String(update.get("text", ""));
		}
		emit_signal("agent_message_chunk", text);
	} else if (kind == "agent_thought_chunk") {
		String text;
		if (update.has("content") && update["content"].get_type() == Variant::DICTIONARY) {
			text = String(Dictionary(update["content"]).get("text", ""));
		} else {
			text = String(update.get("text", ""));
		}
		emit_signal("agent_thought_chunk", text);
	} else if (kind == "tool_call" || kind == "tool_call_update") {
		emit_signal("tool_call_updated", update);
	} else if (kind == "plan") {
		emit_signal("plan_updated", update.get("entries", Array()));
	} else if (kind == "available_commands_update") {
		available_commands = update.get("availableCommands", Array());
		emit_signal("commands_updated", available_commands);
	} else if (kind == "current_mode_update") {
		current_mode = String(update.get("currentModeId", ""));
		emit_signal("mode_updated", current_mode);
	} else if (kind == "config_option_update") {
		config_options = update.get("configOptions", Array());
		emit_signal("config_options_updated", config_options);
	} else if (kind == "usage_update") {
		emit_signal("usage_updated", update);
	}
}

void JustAACPClient::_handle_agent_request(const Dictionary &p_msg) {
	const Variant id = p_msg["id"];
	const String method = String(p_msg["method"]);
	const Dictionary params = p_msg.get("params", Dictionary());

	if (method == "session/request_permission") {
		emit_signal("permission_requested", id, params);
		return;
	}
	if (method == "elicitation/create") {
		emit_signal("elicitation_requested", id, params);
		return;
	}

	int err_code = 0;
	String err_msg;
	Dictionary result;

	if (method == "fs/read_text_file") {
		result = _handle_fs_read(params, err_code, err_msg);
	} else if (method == "fs/write_text_file") {
		result = _handle_fs_write(params, err_code, err_msg);
	} else if (method == "terminal/create") {
		result = _handle_terminal_create(params, err_code, err_msg);
	} else if (method == "terminal/output") {
		result = _handle_terminal_output(params, err_code, err_msg);
	} else if (method == "terminal/wait_for_exit") {
		result = _handle_terminal_wait(params, err_code, err_msg);
	} else if (method == "terminal/kill") {
		result = _handle_terminal_kill(params, err_code, err_msg);
	} else if (method == "terminal/release") {
		result = _handle_terminal_release(params, err_code, err_msg);
	} else {
		_send_error(id, -32601, "Unsupported ACP client method: " + method);
		return;
	}

	if (err_code != 0) {
		_send_error(id, err_code, err_msg);
	} else {
		_send_response(id, result);
	}
}

static CodeEdit *_find_open_script_code_edit(const String &p_abs_path) {
	if (!ScriptEditor::get_singleton() || !ProjectSettings::get_singleton()) {
		return nullptr;
	}
	const String res_path = ProjectSettings::get_singleton()->localize_path(p_abs_path);
	Variant open_v = ScriptEditor::get_singleton()->call("get_open_script_editors");
	if (open_v.get_type() == Variant::ARRAY) {
		Array open_eds = open_v;
		for (int i = 0; i < open_eds.size(); i++) {
			ScriptEditorBase *ed = Object::cast_to<ScriptEditorBase>(open_eds[i]);
			if (ed && ed->get_edited_resource().is_valid() && ed->get_edited_resource()->get_path() == res_path) {
				return Object::cast_to<CodeEdit>(ed->get_base_editor());
			}
		}
	}
	return nullptr;
}

Dictionary JustAACPClient::_handle_fs_read(const Dictionary &p_params, int &r_err_code, String &r_err_msg) {
	const String req_path = String(p_params.get("path", ""));
	String abs_path;
	if (!JustAACPSecurity::resolve_workspace_path(workspace_root, req_path, abs_path, r_err_msg)) {
		r_err_code = -32602;
		return Dictionary();
	}

	String content;
	bool from_buffer = false;
	if (CodeEdit *editor = _find_open_script_code_edit(abs_path)) {
		content = editor->get_text();
		from_buffer = true;
	} else {
		if (!FileAccess::exists(abs_path)) {
			r_err_code = -32002;
			r_err_msg = "File not found: " + req_path;
			return Dictionary();
		}
		Ref<FileAccess> f = FileAccess::open(abs_path, FileAccess::READ);
		if (f.is_null()) {
			r_err_code = -32000;
			r_err_msg = "Failed to open file: " + req_path;
			return Dictionary();
		}
		content = f->get_as_text();
	}

	// Optional 1-based line and limit slicing per ACP fs/read_text_file spec.
	if (p_params.has("line") || p_params.has("limit")) {
		const Vector<String> lines = content.split("\n");
		const int start = MAX(0, int(p_params.get("line", 1)) - 1);
		const int limit = p_params.has("limit") ? MAX(0, int(p_params["limit"])) : lines.size();
		const int end = MIN(lines.size(), start + limit);
		PackedStringArray slice;
		for (int i = start; i < end; i++) {
			slice.push_back(lines[i]);
		}
		content = String("\n").join(slice);
	}

	Dictionary res;
	res["content"] = content;
	if (from_buffer) {
		res["source"] = "script_editor_buffer";
	}
	return res;
}

Dictionary JustAACPClient::_handle_fs_write(const Dictionary &p_params, int &r_err_code, String &r_err_msg) {
	const String req_path = String(p_params.get("path", ""));
	const String content = String(p_params.get("content", ""));
	String abs_path;
	if (!JustAACPSecurity::resolve_workspace_path(workspace_root, req_path, abs_path, r_err_msg)) {
		r_err_code = -32602;
		return Dictionary();
	}

	String rel = abs_path;
	const String norm_root = JustAACPSecurity::normalize_path(workspace_root);
	if (rel.begins_with(norm_root + "/")) {
		rel = rel.substr(norm_root.length() + 1);
	}
	if (JustAACPSecurity::is_high_risk_write_path(rel) && !bool(p_params.get("allow_high_risk", false))) {
		r_err_code = -32001;
		r_err_msg = "denied: Refusing automatic write to high-risk path without explicit permission: " + rel;
		return Dictionary();
	}

	// Update open ScriptEditor buffer with UndoRedo if currently open.
	if (CodeEdit *editor = _find_open_script_code_edit(abs_path)) {
		const String prev = editor->get_text();
		if (EditorUndoRedoManager *ur = EditorUndoRedoManager::get_singleton()) {
			ur->create_action("ACP Write: " + rel);
			ur->add_do_method(editor, "set_text", content);
			ur->add_undo_method(editor, "set_text", prev);
			ur->commit_action();
		} else {
			editor->set_text(content);
		}
	}

	const String dir = abs_path.get_base_dir();
	Ref<DirAccess> da = DirAccess::create(DirAccess::ACCESS_FILESYSTEM);
	if (da.is_valid() && !da->dir_exists(dir)) {
		da->make_dir_recursive(dir);
	}
	Ref<FileAccess> f = FileAccess::open(abs_path, FileAccess::WRITE);
	if (f.is_null()) {
		r_err_code = -32000;
		r_err_msg = "Failed to write file: " + req_path;
		return Dictionary();
	}
	f->store_string(content);
	f->close();

	if (EditorFileSystem::get_singleton() && ProjectSettings::get_singleton()) {
		const String res_path = ProjectSettings::get_singleton()->localize_path(abs_path);
		if (res_path.begins_with("res://")) {
			EditorFileSystem::get_singleton()->update_file(res_path);
		}
	}
	return Dictionary();
}

void JustAACPClient::_poll_terminal_output(TerminalSession &r_term) {
	if (r_term.stdio.is_valid() && r_term.stdio->is_open()) {
		const uint64_t avail = r_term.stdio->get_length();
		if (avail > 0) {
			const int to_read = int(MIN(avail, uint64_t(65536)));
			PackedByteArray buf = r_term.stdio->get_buffer(to_read);
			String chunk;
			chunk = String::utf8(reinterpret_cast<const char *>(buf.ptr()), buf.size());
			r_term.output_buffer += chunk;
			if (r_term.output_buffer.length() > r_term.max_bytes) {
				r_term.output_buffer = r_term.output_buffer.substr(r_term.output_buffer.length() - r_term.max_bytes);
			}
		}
	}
	if (!r_term.exited && r_term.pid > 0 && OS::get_singleton()) {
		if (!OS::get_singleton()->is_process_running(r_term.pid)) {
			r_term.exited = true;
			r_term.exit_code = OS::get_singleton()->get_process_exit_code(r_term.pid);
		}
	}
}

Dictionary JustAACPClient::_handle_terminal_create(const Dictionary &p_params, int &r_err_code, String &r_err_msg) {
	const String command = String(p_params.get("command", "")).strip_edges();
	if (command.is_empty()) {
		r_err_code = -32602;
		r_err_msg = "validation: command is required.";
		return Dictionary();
	}
	// Reject implicit shell launchers when raw argv is expected.
	List<String> args;
	Array raw_args = p_params.get("args", Array());
	for (int i = 0; i < raw_args.size(); i++) {
		args.push_back(String(raw_args[i]));
	}
	Dictionary proc = OS::get_singleton()->execute_with_pipe(command, args, false);
	if (proc.is_empty() || !proc.has("pid")) {
		r_err_code = -32000;
		r_err_msg = "Failed to spawn terminal command: " + command;
		return Dictionary();
	}
	TerminalSession ts;
	ts.id = "term_" + itos(next_terminal_id++);
	ts.pid = int64_t(proc.get("pid", 0));
	ts.stdio = proc.get("stdio", Variant());
	ts.stderr_pipe = proc.get("stderr", Variant());
	ts.max_bytes = CLAMP(int(p_params.get("outputByteLimit", 1048576)), 4096, 4194304);
	terminals[ts.id] = ts;

	Dictionary res;
	res["terminalId"] = ts.id;
	return res;
}

Dictionary JustAACPClient::_handle_terminal_output(const Dictionary &p_params, int &r_err_code, String &r_err_msg) {
	const String tid = String(p_params.get("terminalId", ""));
	if (!terminals.has(tid)) {
		r_err_code = -32602;
		r_err_msg = "Unknown terminalId: " + tid;
		return Dictionary();
	}
	TerminalSession &ts = terminals[tid];
	_poll_terminal_output(ts);
	Dictionary res;
	res["output"] = ts.output_buffer;
	res["truncated"] = ts.output_buffer.length() >= ts.max_bytes;
	if (ts.exited) {
		Dictionary es;
		es["exitCode"] = ts.exit_code;
		res["exitStatus"] = es;
	}
	return res;
}

Dictionary JustAACPClient::_handle_terminal_wait(const Dictionary &p_params, int &r_err_code, String &r_err_msg) {
	const String tid = String(p_params.get("terminalId", ""));
	if (!terminals.has(tid)) {
		r_err_code = -32602;
		r_err_msg = "Unknown terminalId: " + tid;
		return Dictionary();
	}
	TerminalSession &ts = terminals[tid];
	const int timeout_ms = CLAMP(int(p_params.get("timeoutMs", 30000)), 100, 120000);
	const uint64_t deadline = OS::get_singleton()->get_ticks_msec() + uint64_t(timeout_ms);
	while (!ts.exited && OS::get_singleton()->get_ticks_msec() < deadline) {
		_poll_terminal_output(ts);
		if (!ts.exited) {
			OS::get_singleton()->delay_usec(10000);
		}
	}
	Dictionary res;
	res["exitCode"] = ts.exit_code;
	res["timedOut"] = !ts.exited;
	return res;
}

Dictionary JustAACPClient::_handle_terminal_kill(const Dictionary &p_params, int &r_err_code, String &r_err_msg) {
	const String tid = String(p_params.get("terminalId", ""));
	if (!terminals.has(tid)) {
		r_err_code = -32602;
		r_err_msg = "Unknown terminalId: " + tid;
		return Dictionary();
	}
	TerminalSession &ts = terminals[tid];
	if (ts.pid > 0 && OS::get_singleton()) {
		OS::get_singleton()->kill(ts.pid);
		ts.exited = true;
	}
	return Dictionary();
}

Dictionary JustAACPClient::_handle_terminal_release(const Dictionary &p_params, int &r_err_code, String &r_err_msg) {
	const String tid = String(p_params.get("terminalId", ""));
	if (!terminals.has(tid)) {
		return Dictionary();
	}
	TerminalSession &ts = terminals[tid];
	if (ts.pid > 0 && !ts.exited && OS::get_singleton()) {
		OS::get_singleton()->kill(ts.pid);
	}
	if (ts.stdio.is_valid()) {
		ts.stdio->close();
	}
	if (ts.stderr_pipe.is_valid()) {
		ts.stderr_pipe->close();
	}
	terminals.erase(tid);
	return Dictionary();
}

#endif
