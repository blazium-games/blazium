/**************************************************************************/
/*  remote_control_server.cpp                                             */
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

#include "remote_control_server.h"

#include "remote_control_registry.h"

#include "core/config/engine.h"
#include "core/config/project_settings.h"
#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "core/io/json.h"
#include "core/math/expression.h"
#include "core/object/class_db.h"
#include "core/os/mutex.h"
#include "core/os/os.h"
#include "core/os/time.h"
#include "core/string/print_string.h"
#include "modules/httpserver/http_server.h"
#include "modules/modules_enabled.gen.h"
#include "scene/main/node.h"
#include "scene/main/scene_tree.h"
#include "scene/main/window.h"

#if defined(MODULE_AUTOWORK_ENABLED)
#include "modules/autowork/autowork_main.h"
#endif

#if defined(MODULE_LUAU_MODULE_ENABLED)
#include "modules/luau_module/lua_state.h"
#endif

#ifdef TOOLS_ENABLED
#include "editor/editor_settings.h"
#endif

RemoteControlServer *RemoteControlServer::singleton = nullptr;

static const char *_EVAL_BLOCKED_PATTERNS[] = {
	"OS.execute",
	"OS.create_process",
	"OS.kill",
	"DirAccess",
	"FileAccess",
	"JavaScriptBridge",
	"ClassDB.instantiate",
	nullptr
};

static const char *_LUAU_EVAL_BLOCKED_PATTERNS[] = {
	"os.execute",
	"os.remove",
	"os.rename",
	"io.open",
	"io.popen",
	"loadfile",
	"dofile",
	"package.loadlib",
	nullptr
};

RemoteControlServer *RemoteControlServer::get_singleton() {
	return singleton;
}

void RemoteControlServer::_bind_methods() {
	ClassDB::bind_method(D_METHOD("start"), &RemoteControlServer::start);
	ClassDB::bind_method(D_METHOD("stop"), &RemoteControlServer::stop);
	ClassDB::bind_method(D_METHOD("is_started"), &RemoteControlServer::is_started);
	ClassDB::bind_method(D_METHOD("get_port"), &RemoteControlServer::get_port);
	ClassDB::bind_method(D_METHOD("get_status"), &RemoteControlServer::get_status);
	ClassDB::bind_method(D_METHOD("set_allow_eval", "allow"), &RemoteControlServer::set_allow_eval);
	ClassDB::bind_method(D_METHOD("get_allow_eval"), &RemoteControlServer::get_allow_eval);
	ClassDB::bind_method(D_METHOD("set_token", "token"), &RemoteControlServer::set_token);
	ClassDB::bind_method(D_METHOD("get_token"), &RemoteControlServer::get_token);
	ClassDB::bind_method(D_METHOD("set_remote_instance_id", "id"), &RemoteControlServer::set_remote_instance_id);
	ClassDB::bind_method(D_METHOD("get_remote_instance_id"), &RemoteControlServer::get_remote_instance_id);
	ClassDB::bind_method(D_METHOD("eval_expression", "expression", "language"), &RemoteControlServer::eval_expression, DEFVAL("gdscript"));
	ClassDB::bind_method(D_METHOD("_deferred_exec", "client_id", "command", "args"), &RemoteControlServer::_deferred_exec);
	ClassDB::bind_method(D_METHOD("_deferred_eval", "client_id", "expression", "language"), &RemoteControlServer::_deferred_eval);
	ClassDB::bind_method(D_METHOD("_deferred_run_autowork", "args"), &RemoteControlServer::_deferred_run_autowork);

	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "allow_eval"), "set_allow_eval", "get_allow_eval");
	ADD_PROPERTY(PropertyInfo(Variant::STRING, "token"), "set_token", "get_token");
	ADD_PROPERTY(PropertyInfo(Variant::STRING, "remote_instance_id"), "set_remote_instance_id", "get_remote_instance_id");
}

bool RemoteControlServer::should_enable_from_cmdline_or_settings() {
	if (OS::get_singleton() && OS::get_singleton()->get_cmdline_args().find("--enable-remote-control")) {
		return true;
	}
	if (ProjectSettings::get_singleton() && ProjectSettings::get_singleton()->has_setting("blazium/remote_control/server_enabled")) {
		return bool(GLOBAL_GET("blazium/remote_control/server_enabled"));
	}
	return false;
}

int RemoteControlServer::configured_port() {
	List<String> args = OS::get_singleton()->get_cmdline_args();
	for (const String &arg : args) {
		if (arg.begins_with("--remote-control-port=")) {
			return arg.get_slice("=", 1).to_int();
		}
	}
	if (ProjectSettings::get_singleton() && ProjectSettings::get_singleton()->has_setting("blazium/remote_control/server_port")) {
		return int(GLOBAL_GET("blazium/remote_control/server_port"));
	}
	return 6508;
}

String RemoteControlServer::configured_bind_address() {
	if (ProjectSettings::get_singleton() && ProjectSettings::get_singleton()->has_setting("blazium/remote_control/bind_address")) {
		return String(GLOBAL_GET("blazium/remote_control/bind_address"));
	}
	return "127.0.0.1";
}

String RemoteControlServer::configured_token() {
	List<String> args = OS::get_singleton()->get_cmdline_args();
	for (const String &arg : args) {
		if (arg.begins_with("--remote-control-token=")) {
			return arg.get_slice("=", 1);
		}
	}
	// Only for the process that was asked to serve: games started from the editor inherit the environment.
	if (args.find("--enable-remote-control")) {
		const String env_token = OS::get_singleton()->get_environment("BLAZIUM_REMOTE_CONTROL_TOKEN");
		if (!env_token.is_empty()) {
			return env_token;
		}
	}
	if (ProjectSettings::get_singleton() && ProjectSettings::get_singleton()->has_setting("blazium/remote_control/token")) {
		return String(GLOBAL_GET("blazium/remote_control/token"));
	}
	return String();
}

bool RemoteControlServer::configured_allow_eval() {
	if (ProjectSettings::get_singleton() && ProjectSettings::get_singleton()->has_setting("blazium/remote_control/allow_eval")) {
		return bool(GLOBAL_GET("blazium/remote_control/allow_eval"));
	}
	return false;
}

static bool token_matches(const String &p_got, const String &p_want) {
	const CharString got = p_got.utf8();
	const CharString want = p_want.utf8();
	const int got_len = got.length();
	const int want_len = want.length();
	const int n = got_len > want_len ? got_len : want_len;
	uint8_t diff = got_len == want_len ? 0 : 1;
	const char *got_data = got.get_data();
	const char *want_data = want.get_data();
	for (int i = 0; i < n; i++) {
		const uint8_t g = (i < got_len && got_data) ? (uint8_t)got_data[i] : 0;
		const uint8_t w = (i < want_len && want_data) ? (uint8_t)want_data[i] : 0;
		diff |= (uint8_t)(g ^ w);
	}
	return diff == 0;
}

// A host name that only names this computer. Takes "host", "host:port", "[::1]" and "[::1]:port".
// Matches MCPSessionManager::is_allowed_host_header to block DNS-rebinding Host headers.
bool RemoteControlServer::is_allowed_host_header(const String &p_host, int p_port) {
	const String authority = p_host.strip_edges().to_lower();
	if (authority.is_empty() || authority.contains("/") || authority.contains("?") || authority.contains("#") || authority.contains("@") || authority.contains(" ") || authority.contains("\t") || authority.contains("\r") || authority.contains("\n")) {
		return false;
	}

	String host;
	String port;
	if (authority.begins_with("[")) {
		const int close = authority.find("]");
		if (close < 0) {
			return false;
		}
		host = authority.substr(1, close - 1);
		const String rest = authority.substr(close + 1);
		if (!rest.is_empty()) {
			if (!rest.begins_with(":")) {
				return false;
			}
			port = rest.substr(1);
			if (port.is_empty()) {
				return false;
			}
		}
		if (host != "::1") {
			return false;
		}
	} else {
		const int colon = authority.find(":");
		if (colon >= 0) {
			host = authority.substr(0, colon);
			port = authority.substr(colon + 1);
			if (port.is_empty() || port.contains(":")) {
				return false;
			}
		} else {
			host = authority;
		}
		if (host != "127.0.0.1" && host != "localhost") {
			return false;
		}
	}

	if (port.is_empty()) {
		return p_port <= 0 || p_port == 80;
	}
	if (!port.is_valid_int()) {
		return false;
	}
	const int number = port.to_int();
	if (number <= 0 || number > 65535) {
		return false;
	}
	return p_port <= 0 || number == p_port;
}

bool RemoteControlServer::is_allowed_origin_string(const String &p_origin) {
	String rest = p_origin.strip_edges().to_lower();
	if (rest.begins_with("http://")) {
		rest = rest.substr(7);
	} else if (rest.begins_with("https://")) {
		rest = rest.substr(8);
	} else {
		return false;
	}
	return is_allowed_host_header(rest, 0);
}

// A page in a browser cannot reach this server: its Origin names another site, or a rebound
// name arrives in Host. Command line tools send neither. Only applies while bound to loopback.
static bool _request_is_local(const Ref<HTTPRequestContext> &p_context, const String &p_bind_address, int p_port) {
	const String bind = p_bind_address.strip_edges().to_lower();
	if (!(bind.is_empty() || bind == "127.0.0.1" || bind == "localhost" || bind == "::1" || bind == "[::1]")) {
		return true;
	}
	const String host = p_context->get_header("Host").strip_edges();
	if (!host.is_empty() && !RemoteControlServer::is_allowed_host_header(host, p_port)) {
		return false;
	}
	const String origin = p_context->get_header("Origin").strip_edges();
	if (!origin.is_empty() && !RemoteControlServer::is_allowed_origin_string(origin)) {
		return false;
	}
	return true;
}

bool RemoteControlServer::_authorized(const Ref<HTTPRequestContext> &p_context, Ref<HTTPResponse> p_response) const {
	String current_token;
	String current_bind;
	int current_port = 0;
	{
		MutexLock lock(server_state_mutex);
		current_token = token;
		current_bind = bind_address;
		current_port = active_port;
	}
	if (current_port <= 0 && HTTPServer::get_singleton()) {
		current_port = HTTPServer::get_singleton()->get_port();
	}
	if (!_request_is_local(p_context, current_bind, current_port)) {
		_json_error(p_response, 403, "Forbidden");
		return false;
	}
	if (current_token.is_empty()) {
		_json_error(p_response, 401, "Unauthorized");
		return false;
	}
	String auth = p_context->get_header("Authorization");
	String presented = auth.begins_with("Bearer ") ? auth.substr(7) : String();
	String alt = p_context->get_header("X-Remote-Control-Token");
	if (token_matches(presented, current_token) || token_matches(alt, current_token)) {
		return true;
	}
	_json_error(p_response, 401, "Unauthorized");
	return false;
}

void RemoteControlServer::_json_error(Ref<HTTPResponse> p_response, int p_status, const String &p_message) const {
	Dictionary err;
	err["ok"] = false;
	err["error"] = p_message;
	p_response->set_status(p_status);
	p_response->set_json(err);
}

Dictionary RemoteControlServer::_build_status() const {
	bool is_started = false;
	int port = 0;
	String address;
	bool eval_allowed = false;
	bool token_required = false;
	String instance_id;
	{
		MutexLock lock(server_state_mutex);
		is_started = started;
		port = active_port;
		address = bind_address;
		eval_allowed = allow_eval;
		token_required = !token.is_empty();
		instance_id = remote_instance_id;
	}
	Dictionary status;
	status["ok"] = true;
	status["module"] = "remote_control";
	status["started"] = is_started;
	status["port"] = port > 0 ? port : (HTTPServer::get_singleton() ? HTTPServer::get_singleton()->get_port() : configured_port());
	status["bind_address"] = address;
	status["pid"] = OS::get_singleton()->get_process_id();
	status["project_path"] = ProjectSettings::get_singleton()->get_resource_path();
	status["project_name"] = ProjectSettings::get_singleton()->get_setting("application/config/name", "");
	status["engine_version"] = Engine::get_singleton()->get_version_info();
	status["allow_eval"] = eval_allowed;
	status["luau_eval_available"] = _luau_eval_available();
	status["token_required"] = token_required;
	status["instance_id"] = instance_id;
#ifdef TOOLS_ENABLED
	status["mode"] = "editor";
#else
	status["mode"] = "runtime";
#endif
	status["timestamp"] = Time::get_singleton()->get_unix_time_from_system();
	return status;
}

bool RemoteControlServer::_is_valid_instance_id(const String &p_id) {
	if (p_id.length() != 6) {
		return false;
	}
	static const char *alphabet = "23456789ABCDEFGHJKLMNPQRSTUVWXYZ";
	for (int i = 0; i < p_id.length(); i++) {
		const char32_t c = p_id[i];
		bool ok = false;
		for (const char *p = alphabet; *p; p++) {
			if (c == (char32_t)*p) {
				ok = true;
				break;
			}
		}
		if (!ok) {
			return false;
		}
	}
	return true;
}

void RemoteControlServer::_handle_health(Ref<HTTPRequestContext> p_context, Ref<HTTPResponse> p_response) {
	if (!_authorized(p_context, p_response)) {
		return;
	}
	Dictionary body;
	body["ok"] = true;
	body["status"] = "ok";
	{
		MutexLock lock(server_state_mutex);
		body["instance_id"] = remote_instance_id;
	}
	p_response->set_json(body);
}

void RemoteControlServer::_handle_status(Ref<HTTPRequestContext> p_context, Ref<HTTPResponse> p_response) {
	if (!_authorized(p_context, p_response)) {
		return;
	}
	p_response->set_json(_build_status());
}

void RemoteControlServer::_handle_instance(Ref<HTTPRequestContext> p_context, Ref<HTTPResponse> p_response) {
	if (!_authorized(p_context, p_response)) {
		return;
	}
	JSON json;
	Error err = json.parse(p_context->get_body());
	if (err != OK) {
		_json_error(p_response, 400, "Invalid JSON body");
		return;
	}
	Dictionary body = json.get_data();
	String id = String(body.get("instance_id", "")).strip_edges().to_upper();
	if (!_is_valid_instance_id(id)) {
		_json_error(p_response, 400, "instance_id must be 6 chars from 23456789ABCDEFGHJKLMNPQRSTUVWXYZ");
		return;
	}
	{
		MutexLock lock(server_state_mutex);
		remote_instance_id = id;
	}
	Dictionary ret;
	ret["ok"] = true;
	ret["instance_id"] = id;
	p_response->set_json(ret);
}

void RemoteControlServer::_handle_commands(Ref<HTTPRequestContext> p_context, Ref<HTTPResponse> p_response) {
	if (!_authorized(p_context, p_response)) {
		return;
	}
	Dictionary body;
	body["ok"] = true;
	if (RemoteControlRegistry::get_singleton()) {
		body["commands"] = RemoteControlRegistry::get_singleton()->list_commands();
	} else {
		body["commands"] = Array();
	}
	p_response->set_json(body);
}

void RemoteControlServer::_deferred_exec(int p_client_id, String p_command, Dictionary p_args) {
	Dictionary result;
	if (!RemoteControlRegistry::get_singleton()) {
		result["ok"] = false;
		result["error"] = "RemoteControlRegistry not available";
	} else {
		result = RemoteControlRegistry::get_singleton()->execute(p_command, p_args);
	}
	Ref<HTTPResponse> response;
	response.instantiate();
	response->set_status(bool(result.get("ok", false)) ? 200 : 400);
	response->set_json(result);
	if (HTTPServer::get_singleton()) {
		HTTPServer::get_singleton()->complete_response(p_client_id, response);
	}
}

void RemoteControlServer::_deferred_eval(int p_client_id, String p_expression, String p_language) {
	Dictionary result = eval_expression(p_expression, p_language);
	int status = 400;
	if (bool(result.get("ok", false))) {
		status = 200;
	} else if (String(result.get("error", "")).contains("not available")) {
		status = 503;
	}
	Ref<HTTPResponse> response;
	response.instantiate();
	response->set_status(status);
	response->set_json(result);
	if (HTTPServer::get_singleton()) {
		HTTPServer::get_singleton()->complete_response(p_client_id, response);
	}
}

void RemoteControlServer::_handle_exec(Ref<HTTPRequestContext> p_context, Ref<HTTPResponse> p_response) {
	if (!_authorized(p_context, p_response)) {
		return;
	}
	if (!RemoteControlRegistry::get_singleton()) {
		_json_error(p_response, 500, "RemoteControlRegistry not available");
		return;
	}

	JSON json;
	Error err = json.parse(p_context->get_body());
	if (err != OK) {
		_json_error(p_response, 400, "Invalid JSON body");
		return;
	}
	Dictionary body = json.get_data();
	String command = body.get("command", "");
	Dictionary args = body.get("args", Dictionary());
	if (command.is_empty()) {
		_json_error(p_response, 400, "Missing 'command'");
		return;
	}

	const int client_id = p_context->get_client_id();
	p_response->hold();
	call_deferred(SNAME("_deferred_exec"), client_id, command, args);
}

void RemoteControlServer::_handle_eval(Ref<HTTPRequestContext> p_context, Ref<HTTPResponse> p_response) {
	if (!_authorized(p_context, p_response)) {
		return;
	}
	bool eval_allowed = false;
	{
		MutexLock lock(server_state_mutex);
		eval_allowed = allow_eval;
	}
	if (!eval_allowed) {
		_json_error(p_response, 403, "Eval is disabled. Enable blazium/remote_control/allow_eval.");
		return;
	}

	JSON json;
	Error err = json.parse(p_context->get_body());
	if (err != OK) {
		_json_error(p_response, 400, "Invalid JSON body");
		return;
	}
	Dictionary body = json.get_data();
	String expression = body.get("expression", body.get("expr", ""));
	String language = body.get("language", body.get("lang", "gdscript"));

	const int client_id = p_context->get_client_id();
	p_response->hold();
	call_deferred(SNAME("_deferred_eval"), client_id, expression, language);
}

void RemoteControlServer::_handle_cors(Ref<HTTPRequestContext> p_context, Ref<HTTPResponse> p_response) {
	String current_bind;
	int current_port = 0;
	{
		MutexLock lock(server_state_mutex);
		current_bind = bind_address;
		current_port = active_port;
	}
	if (current_port <= 0 && HTTPServer::get_singleton()) {
		current_port = HTTPServer::get_singleton()->get_port();
	}
	if (!_request_is_local(p_context, current_bind, current_port)) {
		_json_error(p_response, 403, "Forbidden");
		return;
	}
	p_response->set_status(204);
	p_response->set_body("");
}

void RemoteControlServer::_handle_logs(Ref<HTTPRequestContext> p_context, Ref<HTTPResponse> p_response) {
	if (!_authorized(p_context, p_response)) {
		return;
	}
	const uint64_t since = (uint64_t)p_context->get_query_param("since", "0").to_int();
	const uint64_t cursor = (uint64_t)p_context->get_query_param("cursor", "0").to_int();
	int limit = p_context->get_query_param("limit", "200").to_int();
	const bool errors_only = p_context->get_query_param("errors_only", "0") == "1" || p_context->get_query_param("errors_only", "") == "true";
	p_response->set_json(get_logs_page(since, cursor, limit, errors_only));
}

String RemoteControlServer::_normalize_language(const String &p_language) {
	const String lang = p_language.strip_edges().to_lower();
	if (lang.is_empty() || lang == "gdscript" || lang == "gd") {
		return "gdscript";
	}
	if (lang == "luau" || lang == "lua") {
		return "luau";
	}
	return String();
}

bool RemoteControlServer::_luau_eval_available() {
#if defined(MODULE_LUAU_MODULE_ENABLED)
	return ClassDB::class_exists("LuaState");
#else
	return false;
#endif
}

Dictionary RemoteControlServer::_eval_gdscript(const String &p_expression) const {
	Dictionary ret;
	ret["language"] = "gdscript";
	if (p_expression.is_empty()) {
		ret["ok"] = false;
		ret["error"] = "Missing expression";
		return ret;
	}
	String lower = p_expression.to_lower();
	for (int i = 0; _EVAL_BLOCKED_PATTERNS[i]; i++) {
		if (lower.contains(String(_EVAL_BLOCKED_PATTERNS[i]).to_lower())) {
			ret["ok"] = false;
			ret["error"] = vformat("Expression contains disallowed pattern: %s", _EVAL_BLOCKED_PATTERNS[i]);
			return ret;
		}
	}

	SceneTree *tree = Object::cast_to<SceneTree>(OS::get_singleton()->get_main_loop());
	Node *context = nullptr;
	if (tree && tree->get_root()) {
		context = tree->get_root();
	}

	Expression expr;
	Error err = expr.parse(p_expression);
	if (err != OK) {
		ret["ok"] = false;
		ret["error"] = "Parse error: " + expr.get_error_text();
		return ret;
	}
	Variant result_v = expr.execute(Array(), context);
	if (expr.has_execute_failed()) {
		ret["ok"] = false;
		ret["error"] = "Execution error: " + expr.get_error_text();
		return ret;
	}
	ret["ok"] = true;
	ret["type"] = "eval_result";
	ret["result"] = result_v;
	ret["result_string"] = String(result_v);
	return ret;
}

Dictionary RemoteControlServer::_eval_luau(const String &p_expression) const {
	Dictionary ret;
	ret["language"] = "luau";
	if (p_expression.is_empty()) {
		ret["ok"] = false;
		ret["error"] = "Missing expression";
		return ret;
	}
#if !defined(MODULE_LUAU_MODULE_ENABLED)
	ret["ok"] = false;
	ret["error"] = "Luau module not available";
	return ret;
#else
	if (!_luau_eval_available()) {
		ret["ok"] = false;
		ret["error"] = "Luau module not available";
		return ret;
	}

	String lower = p_expression.to_lower();
	for (int i = 0; _LUAU_EVAL_BLOCKED_PATTERNS[i]; i++) {
		if (lower.contains(String(_LUAU_EVAL_BLOCKED_PATTERNS[i]).to_lower())) {
			ret["ok"] = false;
			ret["error"] = vformat("Expression contains disallowed pattern: %s", _LUAU_EVAL_BLOCKED_PATTERNS[i]);
			return ret;
		}
	}

	Ref<luau_module::LuaState> state;
	state.instantiate();
	state->open_libs(luau_module::LuaState::LIB_ALL);

	state->sandbox();

	const int top_before = state->get_top();
	const String trimmed = p_expression.strip_edges();
	const String lower_trim = trimmed.to_lower();
	const bool looks_like_statement = trimmed.contains(";") || trimmed.contains("\n") ||
			lower_trim.begins_with("local ") || lower_trim.begins_with("return ") ||
			lower_trim.begins_with("function ") || lower_trim.begins_with("if ") ||
			lower_trim.begins_with("for ") || lower_trim.begins_with("while ") ||
			lower_trim.begins_with("repeat ") || lower_trim.begins_with("do ");

	luau_module::LuaState::Status status = luau_module::LuaState::STATUS_ERRSYNTAX;
	bool used_return_wrap = false;
	if (!looks_like_statement) {
		used_return_wrap = true;
		status = state->do_string(vformat("return %s", p_expression), "@RemoteControlEval");
		if (status != luau_module::LuaState::STATUS_OK) {
			state->set_top(top_before);
			used_return_wrap = false;
		}
	}
	if (status != luau_module::LuaState::STATUS_OK) {
		status = state->do_string(p_expression, "@RemoteControlEval");
	}

	if (status == luau_module::LuaState::STATUS_OK) {
		const int results = state->get_top() - top_before;
		Variant result_v;
		if (results >= 1) {
			result_v = state->to_variant(-1);
		}
		state->set_top(top_before);
		ret["ok"] = true;
		ret["type"] = "eval_result";
		ret["result"] = result_v;
		ret["result_string"] = String(result_v);
		ret["return_wrapped"] = used_return_wrap;
		return ret;
	}

	String err_msg = "Luau execution failed";
	if (state->get_top() > top_before && state->is_string(-1)) {
		err_msg = state->to_string_inplace(-1);
	}
	state->set_top(top_before);
	ret["ok"] = false;
	ret["error"] = err_msg;
	return ret;
#endif
}

Dictionary RemoteControlServer::eval_expression(const String &p_expression, const String &p_language) const {
	const String language = _normalize_language(p_language);
	if (language.is_empty()) {
		Dictionary ret;
		ret["ok"] = false;
		ret["error"] = "Unsupported language (use gdscript or luau)";
		ret["language"] = p_language;
		return ret;
	}
	if (language == "luau") {
		return _eval_luau(p_expression);
	}
	return _eval_gdscript(p_expression);
}

void RemoteControlServer::_register_routes() {
	HTTPServer *http = HTTPServer::get_singleton();
	ERR_FAIL_NULL(http);

	http->register_route("GET", "/v1/health", callable_mp(this, &RemoteControlServer::_handle_health));
	http->register_route("GET", "/v1/status", callable_mp(this, &RemoteControlServer::_handle_status));
	http->register_route("POST", "/v1/instance", callable_mp(this, &RemoteControlServer::_handle_instance));
	http->register_route("GET", "/v1/commands", callable_mp(this, &RemoteControlServer::_handle_commands));
	http->register_route("POST", "/v1/exec", callable_mp(this, &RemoteControlServer::_handle_exec));
	http->register_route("POST", "/v1/eval", callable_mp(this, &RemoteControlServer::_handle_eval));
	http->register_route("GET", "/v1/logs", callable_mp(this, &RemoteControlServer::_handle_logs));
	http->register_route("OPTIONS", "/v1/health", callable_mp(this, &RemoteControlServer::_handle_cors));
	http->register_route("OPTIONS", "/v1/status", callable_mp(this, &RemoteControlServer::_handle_cors));
	http->register_route("OPTIONS", "/v1/instance", callable_mp(this, &RemoteControlServer::_handle_cors));
	http->register_route("OPTIONS", "/v1/commands", callable_mp(this, &RemoteControlServer::_handle_cors));
	http->register_route("OPTIONS", "/v1/exec", callable_mp(this, &RemoteControlServer::_handle_cors));
	http->register_route("OPTIONS", "/v1/eval", callable_mp(this, &RemoteControlServer::_handle_cors));
	http->register_route("OPTIONS", "/v1/logs", callable_mp(this, &RemoteControlServer::_handle_cors));
}

void RemoteControlServer::_unregister_routes() {
	HTTPServer *http = HTTPServer::get_singleton();
	if (!http) {
		return;
	}
	http->unregister_route("GET", "/v1/health");
	http->unregister_route("GET", "/v1/status");
	http->unregister_route("POST", "/v1/instance");
	http->unregister_route("GET", "/v1/commands");
	http->unregister_route("POST", "/v1/exec");
	http->unregister_route("POST", "/v1/eval");
	http->unregister_route("GET", "/v1/logs");
	http->unregister_route("OPTIONS", "/v1/health");
	http->unregister_route("OPTIONS", "/v1/status");
	http->unregister_route("OPTIONS", "/v1/instance");
	http->unregister_route("OPTIONS", "/v1/commands");
	http->unregister_route("OPTIONS", "/v1/exec");
	http->unregister_route("OPTIONS", "/v1/eval");
	http->unregister_route("OPTIONS", "/v1/logs");
}

Error RemoteControlServer::start() {
	{
		MutexLock lock(server_state_mutex);
		if (started) {
			return OK;
		}
	}

	HTTPServer *http = HTTPServer::get_singleton();
	ERR_FAIL_NULL_V_MSG(http, ERR_UNAVAILABLE, "HTTPServer module singleton is not available.");

	const String cfg_token = configured_token();
	if (cfg_token.is_empty()) {
		ERR_PRINT("RemoteControl: refusing to start without a token");
		return ERR_UNAUTHORIZED;
	}
	const bool cfg_allow_eval = configured_allow_eval();
	const String cfg_bind = configured_bind_address();
	const int port = configured_port();

	bool did_own_listen = false;
	int listen_port = 0;
	if (!http->is_listening()) {
		Error err = http->listen(port, cfg_bind, false);
		if (err != OK) {
			ERR_PRINT(vformat("RemoteControl: failed to listen on %s:%d (error %d)", cfg_bind, port, err));
			return err;
		}
		did_own_listen = true;
		listen_port = port;
	} else {
		listen_port = http->get_port();
	}

	http->set_cors_enabled(true);
	_register_routes();

	if (RemoteControlRegistry::get_singleton()) {
		RemoteControlRegistry::get_singleton()->register_builtins();
	}

	{
		MutexLock lock(server_state_mutex);
		token = cfg_token;
		allow_eval = cfg_allow_eval;
		bind_address = cfg_bind;
		owns_listen = did_own_listen;
		active_port = listen_port;
		started = true;
	}
	print_line(vformat("RemoteControl: listening on %s:%d (routes /v1/*)", cfg_bind, listen_port));
	return OK;
}

void RemoteControlServer::stop() {
	bool should_stop_listen = false;
	{
		MutexLock lock(server_state_mutex);
		if (!started) {
			return;
		}
		should_stop_listen = owns_listen;
		owns_listen = false;
		started = false;
		active_port = 0;
	}
	_unregister_routes();
	HTTPServer *http = HTTPServer::get_singleton();
	if (http && should_stop_listen && http->is_listening()) {
		http->stop();
	}
	print_line("RemoteControl: stopped");
}

bool RemoteControlServer::is_started() const {
	MutexLock lock(server_state_mutex);
	return started;
}

int RemoteControlServer::get_port() const {
	MutexLock lock(server_state_mutex);
	return active_port;
}

Dictionary RemoteControlServer::get_status() const {
	return _build_status();
}

void RemoteControlServer::set_allow_eval(bool p_allow) {
	MutexLock lock(server_state_mutex);
	allow_eval = p_allow;
}

bool RemoteControlServer::get_allow_eval() const {
	MutexLock lock(server_state_mutex);
	return allow_eval;
}

void RemoteControlServer::set_token(const String &p_token) {
	MutexLock lock(server_state_mutex);
	token = p_token;
}

String RemoteControlServer::get_token() const {
	MutexLock lock(server_state_mutex);
	return token;
}

void RemoteControlServer::set_remote_instance_id(const String &p_id) {
	const String id = p_id.strip_edges().to_upper();
	ERR_FAIL_COND_MSG(!_is_valid_instance_id(id) && !id.is_empty(), "Invalid remote_control instance_id");
	MutexLock lock(server_state_mutex);
	remote_instance_id = id;
}

String RemoteControlServer::get_remote_instance_id() const {
	MutexLock lock(server_state_mutex);
	return remote_instance_id;
}

void RemoteControlServer::_print_handler_callback(void *p_user_data, const String &p_string, bool p_error, bool p_rich) {
	RemoteControlServer *server = static_cast<RemoteControlServer *>(p_user_data);
	if (!server) {
		return;
	}
	(void)p_rich;
	String level = "info";
	String text = p_string.strip_escapes();
	if (p_error) {
		level = "error";
		if (!text.begins_with("[ERROR]")) {
			text = "[ERROR] " + text;
		}
	} else if (text.contains("[WARNING]") || text.begins_with("WARNING:")) {
		level = "warning";
	}
	server->_append_log_line(text, level);
}

String RemoteControlServer::_entry_text_unlocked(const LogEntry &p_entry) const {
	if (p_entry.ref_id == 0) {
		return p_entry.text;
	}
	for (uint32_t i = 0; i < log_entries.size(); i++) {
		if (log_entries[i].id == p_entry.ref_id) {
			return log_entries[i].text;
		}
	}
	return String();
}

void RemoteControlServer::_append_log_line(const String &p_text, const String &p_level) {
	MutexLock lock(log_mutex);
	const double now = Time::get_singleton()->get_unix_time_from_system();

	if (!log_entries.is_empty()) {
		const LogEntry &prev = log_entries[log_entries.size() - 1];
		const String prev_text = _entry_text_unlocked(prev);
		if (prev_text == p_text) {
			if (prev.ref_id != 0) {
				log_entries[log_entries.size() - 1].repeat += 1;
				return;
			}
			LogEntry ref;
			ref.id = next_log_id++;
			ref.ref_id = prev.id;
			ref.repeat = 1;
			ref.level = p_level;
			ref.time = now;
			log_entries.push_back(ref);
			while ((int)log_entries.size() > LOG_MAX_RETAINED) {
				log_entries.remove_at(0);
			}
			return;
		}
	}

	LogEntry entry;
	entry.id = next_log_id++;
	entry.ref_id = 0;
	entry.repeat = 0;
	entry.text = p_text;
	entry.level = p_level;
	entry.time = now;
	log_entries.push_back(entry);
	while ((int)log_entries.size() > LOG_MAX_RETAINED) {
		log_entries.remove_at(0);
	}
}

Dictionary RemoteControlServer::_log_entry_to_dict(const LogEntry &p_entry) const {
	Dictionary d;
	d["id"] = (int64_t)p_entry.id;
	d["level"] = p_entry.level;
	d["time"] = p_entry.time;
	if (p_entry.ref_id != 0) {
		d["ref"] = (int64_t)p_entry.ref_id;
		d["repeat"] = p_entry.repeat;
	} else {
		d["text"] = p_entry.text;
	}
	return d;
}

Dictionary RemoteControlServer::get_logs_page(uint64_t p_since, uint64_t p_cursor, int p_limit, bool p_errors_only) const {
	int limit = CLAMP(p_limit <= 0 ? 200 : p_limit, 1, LOG_PAGE_MAX);
	MutexLock lock(log_mutex);

	Array entries;
	uint64_t oldest_id = 0;
	uint64_t newest_id = 0;
	if (!log_entries.is_empty()) {
		oldest_id = log_entries[0].id;
		newest_id = log_entries[log_entries.size() - 1].id;
	}

	uint64_t next_cursor = 0;
	bool truncated = false;
	for (uint32_t i = 0; i < log_entries.size(); i++) {
		const LogEntry &e = log_entries[i];
		if (p_since > 0 && e.id <= p_since) {
			continue;
		}
		if (p_cursor > 0 && e.id < p_cursor) {
			continue;
		}
		if (p_errors_only && e.level != "error" && e.level != "warning") {
			continue;
		}
		if (entries.size() >= limit) {
			truncated = true;
			next_cursor = e.id;
			break;
		}
		entries.push_back(_log_entry_to_dict(e));
	}

	Dictionary ret;
	ret["ok"] = true;
	ret["entries"] = entries;
	ret["since_applied"] = (int64_t)p_since;
	ret["oldest_id"] = (int64_t)oldest_id;
	ret["newest_id"] = (int64_t)newest_id;
	ret["retained"] = (int)log_entries.size();
	ret["max_retained"] = LOG_MAX_RETAINED;
	ret["truncated"] = truncated;
	if (truncated) {
		ret["next_cursor"] = (int64_t)next_cursor;
	}
	return ret;
}

void RemoteControlServer::clear_logs() {
	MutexLock lock(log_mutex);
	log_entries.clear();
}

void RemoteControlServer::record_error_break(const String &p_source, int p_line, const String &p_message) {
	MutexLock lock(error_breaks_mutex);
	Dictionary d;
	d["time"] = Time::get_singleton()->get_unix_time_from_system();
	d["source"] = p_source;
	d["line"] = p_line;
	d["message"] = p_message;
	error_breaks.push_back(d);
	while ((int)error_breaks.size() > ERROR_BREAKS_MAX) {
		error_breaks.remove_at(0);
	}
}

Array RemoteControlServer::get_error_breaks() const {
	MutexLock lock(error_breaks_mutex);
	Array out;
	for (uint32_t i = 0; i < error_breaks.size(); i++) {
		out.push_back(error_breaks[i]);
	}
	return out;
}

void RemoteControlServer::clear_error_breaks() {
	MutexLock lock(error_breaks_mutex);
	error_breaks.clear();
}

bool RemoteControlServer::is_autowork_running() const {
	MutexLock lock(autowork_mutex);
	return autowork_job_running;
}

Dictionary RemoteControlServer::get_autowork_status() const {
	MutexLock lock(autowork_mutex);
	Dictionary ret = autowork_job_status;
	ret["ok"] = true;
	ret["job_id"] = autowork_job_id;
	ret["state"] = autowork_job_state;
	ret["results_path"] = autowork_results_path;
	return ret;
}

Dictionary RemoteControlServer::get_autowork_results() const {
	MutexLock lock(autowork_mutex);
	Dictionary ret;
	ret["ok"] = true;
	ret["job_id"] = autowork_job_id;
	ret["state"] = autowork_job_state;
	ret["results"] = autowork_job_results;
	ret["results_path"] = autowork_results_path;
	return ret;
}

Dictionary RemoteControlServer::start_autowork_job(const Dictionary &p_args) {
#if !defined(MODULE_AUTOWORK_ENABLED)
	Dictionary err;
	err["ok"] = false;
	err["error"] = "Autowork module not available";
	return err;
#else
	String job_id;
	{
		MutexLock lock(autowork_mutex);
		if (autowork_job_running) {
			Dictionary err;
			err["ok"] = false;
			err["error"] = "autowork already running";
			err["job_id"] = autowork_job_id;
			err["state"] = autowork_job_state;
			return err;
		}

		job_id = vformat("aw-%d", (int64_t)Time::get_singleton()->get_unix_time_from_system());
		autowork_job_id = job_id;
		autowork_job_state = "running";
		autowork_job_running = true;
		autowork_job_results = Dictionary();
		autowork_job_status = Dictionary();
		autowork_job_status["pass_count"] = 0;
		autowork_job_status["fail_count"] = 0;
		autowork_job_status["assert_count"] = 0;
		autowork_job_status["test_count"] = 0;
		autowork_job_status["pending_count"] = 0;
	}

	call_deferred(SNAME("_deferred_run_autowork"), p_args);

	Dictionary ret;
	ret["ok"] = true;
	ret["job_id"] = job_id;
	ret["state"] = "running";
	return ret;
#endif
}

void RemoteControlServer::_deferred_run_autowork(Dictionary p_args) {
#if !defined(MODULE_AUTOWORK_ENABLED)
	(void)p_args;
	MutexLock lock(autowork_mutex);
	autowork_job_running = false;
	autowork_job_state = "failed";
	autowork_job_status["error"] = "Autowork module not available";
#else
	SceneTree *tree = Object::cast_to<SceneTree>(OS::get_singleton()->get_main_loop());
	if (tree && tree->get_root()) {
		for (int i = 0; i < tree->get_root()->get_child_count(); i++) {
			Node *child = tree->get_root()->get_child(i);
			if (child && child->is_class("Autowork")) {
				MutexLock lock(autowork_mutex);
				autowork_job_running = false;
				autowork_job_state = "failed";
				autowork_job_status["error"] = "autowork already running";
				return;
			}
		}
	}

	Autowork *aw = memnew(Autowork);
	String dir = p_args.get("dir", "");
	String file = p_args.get("file", "");
	String test_name = p_args.get("test_name", "");
	String select = p_args.get("select", "");
	String prefix = p_args.get("prefix", "");
	String suffix = p_args.get("suffix", "");
	const bool include_subdirs = bool(p_args.get("include_subdirs", false));
	if (aw->get_test_collector().is_valid()) {
		aw->get_test_collector()->set_include_subdirectories(include_subdirs);
	}

	if (!file.is_empty()) {
		aw->add_script(file);
	} else if (!dir.is_empty()) {
		aw->add_directory(dir, prefix, suffix);
	} else if (DirAccess::exists("res://test")) {
		aw->add_directory("res://test", prefix, suffix);
	} else {
		aw->add_directory("res://", prefix, suffix);
	}
	if (aw->get_test_collector().is_valid() && !select.is_empty()) {
		aw->get_test_collector()->script_pattern = select;
	}
	if (!test_name.is_empty()) {
		aw->set_test(test_name);
	}

	if (tree && tree->get_root()) {
		aw->set_name("RemoteControl_AutoworkInstance");
		tree->get_root()->add_child(aw);
	}

	aw->set_yield_frames(true);
	aw->connect("tests_finished", callable_mp(this, &RemoteControlServer::_finish_remote_autowork).bind(aw));
	aw->run_tests();
#endif
}

void RemoteControlServer::_finish_remote_autowork(Object *p_runner) {
#if !defined(MODULE_AUTOWORK_ENABLED)
	(void)p_runner;
#else
	Autowork *aw = Object::cast_to<Autowork>(p_runner);
	if (!aw) {
		MutexLock lock(autowork_mutex);
		autowork_job_running = false;
		autowork_job_state = "failed";
		return;
	}
	String results_path;
	{
		MutexLock lock(autowork_mutex);
		results_path = autowork_results_path;
	}
	Dictionary payload;
	payload["pass_count"] = aw->get_pass_count();
	payload["fail_count"] = aw->get_fail_count();
	payload["assert_count"] = aw->get_assert_count();
	payload["test_count"] = aw->get_test_count();
	payload["pending_count"] = aw->get_pending_count();
	payload["orphan_count"] = aw->get_orphan_count();
	payload["skipped_count"] = aw->get_skipped_count();

	Array failures;
	if (aw->get_logger().is_valid()) {
		const Vector<AutoworkTestMethodResult> &test_results = aw->get_logger()->get_test_results();
		for (int i = 0; i < test_results.size(); i++) {
			const AutoworkTestMethodResult &tr = test_results[i];
			if (tr.fails > 0 || tr.fail_messages.size() > 0) {
				Dictionary f;
				f["script"] = tr.script_name;
				f["method"] = tr.method_name;
				Array messages;
				for (int j = 0; j < tr.fail_messages.size(); j++) {
					messages.push_back(tr.fail_messages[j]);
				}
				f["messages"] = messages;
				failures.push_back(f);
			}
		}
		aw->get_logger()->export_json(results_path);
	}
	payload["failures"] = failures;

	{
		MutexLock lock(autowork_mutex);
		autowork_job_status = payload;
		autowork_job_results = payload;
		autowork_job_state = "done";
		autowork_job_running = false;
	}

	if (aw->get_parent()) {
		aw->get_parent()->remove_child(aw);
	}
	aw->queue_free();
#endif
}

RemoteControlServer::RemoteControlServer() {
	singleton = this;
	print_handler.printfunc = _print_handler_callback;
	print_handler.userdata = this;
	add_print_handler(&print_handler);
}

RemoteControlServer::~RemoteControlServer() {
	remove_print_handler(&print_handler);
	stop();
	if (singleton == this) {
		singleton = nullptr;
	}
}
