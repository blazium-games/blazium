/**************************************************************************/
/*  ai_controller_client.cpp                                              */
/**************************************************************************/
/*                         This file is part of:                          */
/*                             BLAZIUM ENGINE                             */
/*                          https://blazium.app                           */
/**************************************************************************/

#include "ai_controller_client.h"

#include "ai_controller_registry.h"
#include "ai_controller_server.h"

#include "core/config/project_settings.h"
#include "core/io/json.h"
#include "core/object/class_db.h"
#include "core/os/os.h"
#include "core/os/time.h"

#ifdef MODULE_AI_CONTEXT_ENABLED
#include "modules/ai_context/ai_vision_serializer.h"
#endif

void AIControllerClient::_bind_methods() {
	BIND_ENUM_CONSTANT(TRANSPORT_WEBSOCKET);
	BIND_ENUM_CONSTANT(TRANSPORT_DIRECT);

	ClassDB::bind_method(D_METHOD("set_game_name", "name"), &AIControllerClient::set_game_name);
	ClassDB::bind_method(D_METHOD("get_game_name"), &AIControllerClient::get_game_name);
	ClassDB::bind_method(D_METHOD("set_agent_id", "id"), &AIControllerClient::set_agent_id);
	ClassDB::bind_method(D_METHOD("get_agent_id"), &AIControllerClient::get_agent_id);
	ClassDB::bind_method(D_METHOD("set_ws_url", "url"), &AIControllerClient::set_ws_url);
	ClassDB::bind_method(D_METHOD("get_ws_url"), &AIControllerClient::get_ws_url);
	ClassDB::bind_method(D_METHOD("set_auth_token", "token"), &AIControllerClient::set_auth_token);
	ClassDB::bind_method(D_METHOD("get_auth_token"), &AIControllerClient::get_auth_token);
	ClassDB::bind_method(D_METHOD("set_strict_neuro_mode", "strict"), &AIControllerClient::set_strict_neuro_mode);
	ClassDB::bind_method(D_METHOD("is_strict_neuro_mode"), &AIControllerClient::is_strict_neuro_mode);
	ClassDB::bind_method(D_METHOD("set_auto_connect", "enabled"), &AIControllerClient::set_auto_connect);
	ClassDB::bind_method(D_METHOD("get_auto_connect"), &AIControllerClient::get_auto_connect);
	ClassDB::bind_method(D_METHOD("set_auto_reconnect", "enabled"), &AIControllerClient::set_auto_reconnect);
	ClassDB::bind_method(D_METHOD("get_auto_reconnect"), &AIControllerClient::get_auto_reconnect);
	ClassDB::bind_method(D_METHOD("set_reconnect_interval_sec", "sec"), &AIControllerClient::set_reconnect_interval_sec);
	ClassDB::bind_method(D_METHOD("get_reconnect_interval_sec"), &AIControllerClient::get_reconnect_interval_sec);
	ClassDB::bind_method(D_METHOD("set_dying_grace_period_sec", "sec"), &AIControllerClient::set_dying_grace_period_sec);
	ClassDB::bind_method(D_METHOD("get_dying_grace_period_sec"), &AIControllerClient::get_dying_grace_period_sec);
	ClassDB::bind_method(D_METHOD("get_transport_mode"), &AIControllerClient::get_transport_mode);

	ClassDB::bind_method(D_METHOD("connect_to_server", "url", "auth_token"), &AIControllerClient::connect_to_server, DEFVAL(String()), DEFVAL(String()));
	ClassDB::bind_method(D_METHOD("disconnect_from_server", "code", "reason"), &AIControllerClient::disconnect_from_server, DEFVAL(1000), DEFVAL(String()));
	ClassDB::bind_method(D_METHOD("is_connected_to_server"), &AIControllerClient::is_connected_to_server);

	ClassDB::bind_method(D_METHOD("attach_local_server", "server"), &AIControllerClient::attach_local_server);
	ClassDB::bind_method(D_METHOD("detach_local_server"), &AIControllerClient::detach_local_server);

	ClassDB::bind_method(D_METHOD("get_character_id"), &AIControllerClient::get_character_id);
	ClassDB::bind_method(D_METHOD("get_character_display_name"), &AIControllerClient::get_character_display_name);

	ClassDB::bind_method(D_METHOD("register_action", "action"), &AIControllerClient::register_action);
	ClassDB::bind_method(D_METHOD("register_actions", "actions"), &AIControllerClient::register_actions);
	ClassDB::bind_method(D_METHOD("unregister_action", "name"), &AIControllerClient::unregister_action);
	ClassDB::bind_method(D_METHOD("unregister_actions", "names"), &AIControllerClient::unregister_actions);
	ClassDB::bind_method(D_METHOD("get_registered_action_names"), &AIControllerClient::get_registered_action_names);
	ClassDB::bind_method(D_METHOD("get_registered_action_dicts"), &AIControllerClient::get_registered_action_dicts);

	ClassDB::bind_method(D_METHOD("create_action_window", "parent"), &AIControllerClient::create_action_window, DEFVAL(Variant()));
	ClassDB::bind_method(D_METHOD("has_active_forced_window"), &AIControllerClient::has_active_forced_window);

	ClassDB::bind_method(D_METHOD("send_context", "message", "silent"), &AIControllerClient::send_context, DEFVAL(false));
	ClassDB::bind_method(D_METHOD("notify_speech_started", "speaker", "text"), &AIControllerClient::notify_speech_started, DEFVAL(String()), DEFVAL(String()));
	ClassDB::bind_method(D_METHOD("notify_speech_ended"), &AIControllerClient::notify_speech_ended);
	ClassDB::bind_method(D_METHOD("notify_shutdown_ready"), &AIControllerClient::notify_shutdown_ready);
	ClassDB::bind_method(D_METHOD("force_actions", "state", "query", "action_names", "ephemeral_context", "priority"), &AIControllerClient::force_actions, DEFVAL(false), DEFVAL(AIControllerProtocol::PRIORITY_LOW));

	ClassDB::bind_method(D_METHOD("send_observation", "observation"), &AIControllerClient::send_observation);
	ClassDB::bind_method(D_METHOD("send_episodic_event", "event_type", "payload"), &AIControllerClient::send_episodic_event, DEFVAL(Dictionary()));
	ClassDB::bind_method(D_METHOD("send_vision_frame", "image", "metadata"), &AIControllerClient::send_vision_frame, DEFVAL(Dictionary()));

	ClassDB::bind_method(D_METHOD("invoke_action_locally", "name", "data", "id"), &AIControllerClient::invoke_action_locally, DEFVAL(Dictionary()), DEFVAL(String()));
	ClassDB::bind_method(D_METHOD("get_status_dict"), &AIControllerClient::get_status_dict);

	ADD_PROPERTY(PropertyInfo(Variant::STRING, "game_name"), "set_game_name", "get_game_name");
	ADD_PROPERTY(PropertyInfo(Variant::STRING, "agent_id"), "set_agent_id", "get_agent_id");
	ADD_PROPERTY(PropertyInfo(Variant::STRING, "ws_url"), "set_ws_url", "get_ws_url");
	ADD_PROPERTY(PropertyInfo(Variant::STRING, "auth_token"), "set_auth_token", "get_auth_token");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "strict_neuro_mode"), "set_strict_neuro_mode", "is_strict_neuro_mode");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "auto_connect"), "set_auto_connect", "get_auto_connect");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "auto_reconnect"), "set_auto_reconnect", "get_auto_reconnect");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "reconnect_interval_sec"), "set_reconnect_interval_sec", "get_reconnect_interval_sec");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "dying_grace_period_sec"), "set_dying_grace_period_sec", "get_dying_grace_period_sec");

	ADD_SIGNAL(MethodInfo("connected"));
	ADD_SIGNAL(MethodInfo("failed_to_connect", PropertyInfo(Variant::STRING, "reason")));
	ADD_SIGNAL(MethodInfo("disconnected", PropertyInfo(Variant::INT, "code"), PropertyInfo(Variant::STRING, "reason")));
	ADD_SIGNAL(MethodInfo("character_changed", PropertyInfo(Variant::STRING, "character_id"), PropertyInfo(Variant::STRING, "display_name")));
	ADD_SIGNAL(MethodInfo("action_received", PropertyInfo(Variant::STRING, "id"), PropertyInfo(Variant::STRING, "name"), PropertyInfo(Variant::DICTIONARY, "data")));
	ADD_SIGNAL(MethodInfo("action_completed", PropertyInfo(Variant::STRING, "id"), PropertyInfo(Variant::STRING, "name"), PropertyInfo(Variant::BOOL, "success"), PropertyInfo(Variant::STRING, "message")));
	ADD_SIGNAL(MethodInfo("shutdown_requested", PropertyInfo(Variant::BOOL, "wants_shutdown")));
}

AIControllerServer *AIControllerClient::_get_local_server() const {
	if (local_server_id.is_null()) {
		return nullptr;
	}
	return Object::cast_to<AIControllerServer>(ObjectDB::get_instance(local_server_id));
}

String AIControllerClient::_resolve_ws_url() const {
	if (!ws_url.is_empty()) {
		return ws_url;
	}
	if (ProjectSettings::get_singleton() && ProjectSettings::get_singleton()->has_setting("ai_controller/connection/default_ws_url")) {
		String configured = GLOBAL_GET("ai_controller/connection/default_ws_url");
		if (!configured.is_empty()) {
			return configured;
		}
	}
	if (OS::get_singleton() && OS::get_singleton()->has_environment("NEURO_SDK_WS_URL")) {
		return OS::get_singleton()->get_environment("NEURO_SDK_WS_URL");
	}
	return String();
}

void AIControllerClient::_notification(int p_what) {
	switch (p_what) {
		case NOTIFICATION_ENTER_TREE: {
			if (AIControllerRegistry::get_singleton()) {
				AIControllerRegistry::get_singleton()->register_client(this);
			}
		} break;
		case NOTIFICATION_READY: {
			set_process(true);
			if (auto_connect && transport_mode == TRANSPORT_WEBSOCKET && !is_open) {
				String resolved = _resolve_ws_url();
				if (!resolved.is_empty()) {
					connect_to_server(resolved);
				}
			}
		} break;
		case NOTIFICATION_PROCESS: {
			double delta = get_process_delta_time();
			elapsed_time_sec += delta;
			_prune_dying_actions();
			if (transport_mode == TRANSPORT_WEBSOCKET) {
				_poll_websocket(delta);
			}
		} break;
		case NOTIFICATION_EXIT_TREE: {
			if (AIControllerRegistry::get_singleton()) {
				AIControllerRegistry::get_singleton()->unregister_client(this);
			}
		} break;
		case NOTIFICATION_PREDELETE: {
			detach_local_server();
			disconnect_from_server();
			if (AIControllerRegistry::get_singleton()) {
				AIControllerRegistry::get_singleton()->unregister_client(this);
			}
		} break;
	}
}

void AIControllerClient::_poll_websocket(double p_delta) {
#ifdef MODULE_WEBSOCKET_ENABLED
	if (ws_peer.is_valid()) {
		ws_peer->poll();
		WebSocketPeer::State st = ws_peer->get_ready_state();

		if (st == WebSocketPeer::STATE_OPEN) {
			if (!is_open) {
				is_open = true;
				was_ever_connecting = false;
				reconnect_timer_sec = 0.0;
				_send_startup_and_sync();
				emit_signal("connected");
			}
			while (ws_peer->get_available_packet_count() > 0) {
				const uint8_t *pkt = nullptr;
				int pkt_len = 0;
				Error err = ws_peer->get_packet(&pkt, pkt_len);
				if (err != OK || !pkt || pkt_len <= 0) {
					continue;
				}
				String text = String::utf8(reinterpret_cast<const char *>(pkt), pkt_len);
				Dictionary parsed = AIControllerProtocol::parse_message(text);
				if (bool(parsed.get("ok", false))) {
					_handle_incoming_message(parsed);
				}
			}
		} else if (st == WebSocketPeer::STATE_CLOSED) {
			int code = ws_peer->get_close_code();
			String reason = ws_peer->get_close_reason();
			ws_peer.unref();
			if (is_open) {
				is_open = false;
				emit_signal("disconnected", code, reason);
			} else if (was_ever_connecting) {
				was_ever_connecting = false;
				emit_signal("failed_to_connect", reason.is_empty() ? String("WebSocket closed during handshake.") : reason);
			}
			reconnect_timer_sec = reconnect_interval_sec;
		}
	} else if (auto_reconnect && !is_open) {
		String url = _resolve_ws_url();
		if (!url.is_empty()) {
			reconnect_timer_sec -= p_delta;
			if (reconnect_timer_sec <= 0.0) {
				reconnect_timer_sec = reconnect_interval_sec;
				connect_to_server(url);
			}
		}
	}
#else
	(void)p_delta;
#endif
}

Error AIControllerClient::connect_to_server(const String &p_url, const String &p_auth_token) {
	detach_local_server();
	transport_mode = TRANSPORT_WEBSOCKET;

	if (!p_url.is_empty()) {
		ws_url = p_url;
	}
	if (!p_auth_token.is_empty()) {
		auth_token = p_auth_token;
	}

	String target = _resolve_ws_url();
	if (target.is_empty()) {
		emit_signal("failed_to_connect", "No WebSocket URL configured (set ws_url or NEURO_SDK_WS_URL).");
		return ERR_UNCONFIGURED;
	}

#ifdef MODULE_WEBSOCKET_ENABLED
	if (ws_peer.is_valid()) {
		ws_peer->close();
		ws_peer.unref();
	}
	is_open = false;

	ws_peer = Ref<WebSocketPeer>(WebSocketPeer::create());
	if (ws_peer.is_null()) {
		emit_signal("failed_to_connect", "WebSocketPeer unavailable on this build.");
		return ERR_UNAVAILABLE;
	}

	if (!auth_token.is_empty()) {
		PackedStringArray headers;
		headers.push_back("Authorization: Bearer " + auth_token);
		ws_peer->set_handshake_headers(headers);
	}

	Error err = ws_peer->connect_to_url(target);
	if (err != OK) {
		ws_peer.unref();
		emit_signal("failed_to_connect", vformat("connect_to_url failed with error %d.", err));
		return err;
	}
	was_ever_connecting = true;
	return OK;
#else
	emit_signal("failed_to_connect", "WebSocket module disabled.");
	return ERR_UNAVAILABLE;
#endif
}

void AIControllerClient::disconnect_from_server(int p_code, const String &p_reason) {
	bool was_open = is_open;
	is_open = false;
	was_ever_connecting = false;

	if (transport_mode == TRANSPORT_DIRECT) {
		detach_local_server();
	}
#ifdef MODULE_WEBSOCKET_ENABLED
	if (ws_peer.is_valid()) {
		ws_peer->close(p_code, p_reason);
		ws_peer.unref();
	}
#endif
	if (was_open) {
		emit_signal("disconnected", p_code, p_reason);
	}
}

Error AIControllerClient::attach_local_server(Object *p_server) {
	AIControllerServer *srv = Object::cast_to<AIControllerServer>(p_server);
	ERR_FAIL_NULL_V_MSG(srv, ERR_INVALID_PARAMETER, "AIControllerClient: expected an AIControllerServer instance.");

	if (is_open) {
		disconnect_from_server();
	}

	transport_mode = TRANSPORT_DIRECT;
	local_server_id = srv->get_instance_id();
	local_peer_id = srv->attach_direct_client(this);
	is_open = true;

	_send_startup_and_sync();
	emit_signal("connected");
	return OK;
}

void AIControllerClient::detach_local_server() {
	if (!local_server_id.is_null()) {
		AIControllerServer *srv = _get_local_server();
		if (srv && local_peer_id != 0) {
			srv->detach_direct_client(local_peer_id);
		}
		local_server_id = ObjectID();
		local_peer_id = 0;
		if (transport_mode == TRANSPORT_DIRECT && is_open) {
			is_open = false;
			emit_signal("disconnected", 1000, "detached");
		}
	}
}

void AIControllerClient::_receive_direct_message(const Dictionary &p_message) {
	Dictionary parsed;
	parsed["ok"] = true;
	parsed["command"] = String(p_message.get("command", ""));
	parsed["game"] = String(p_message.get("game", ""));
	parsed["data"] = p_message.get("data", Dictionary());
	parsed["raw"] = p_message;
	_handle_incoming_message(parsed);
}

void AIControllerClient::_send_protocol_message(const Dictionary &p_message) {
	if (!is_open) {
		return;
	}
	if (transport_mode == TRANSPORT_DIRECT) {
		AIControllerServer *srv = _get_local_server();
		if (srv && local_peer_id != 0) {
			srv->_receive_direct_message(local_peer_id, p_message);
		}
		return;
	}

#ifdef MODULE_WEBSOCKET_ENABLED
	if (ws_peer.is_valid() && ws_peer->get_ready_state() == WebSocketPeer::STATE_OPEN) {
		String payload = AIControllerProtocol::encode_message(p_message);
		CharString utf8 = payload.utf8();
		ws_peer->send(reinterpret_cast<const uint8_t *>(utf8.get_data()), utf8.length(), WebSocketPeer::WRITE_MODE_TEXT);
	}
#endif
}

void AIControllerClient::_send_startup_and_sync() {
	_send_protocol_message(AIControllerProtocol::build_startup(game_name));

	Array all_actions = get_registered_action_dicts();
	if (!all_actions.is_empty()) {
		_send_protocol_message(AIControllerProtocol::build_actions_register(game_name, all_actions));
	}

	AIActionWindow *forced = get_active_forced_window();
	if (forced) {
		forced->resend_force_if_active();
	}
}

void AIControllerClient::_handle_incoming_message(const Dictionary &p_parsed) {
	String command = p_parsed.get("command", "");
	Dictionary payload = p_parsed.get("data", Dictionary()).get_type() == Variant::DICTIONARY ? Dictionary(p_parsed["data"]) : Dictionary();

	if (command == "action") {
		_handle_action_invocation(payload);
	} else if (command == "actions/reregister_all") {
		Array all_actions = get_registered_action_dicts();
		if (!all_actions.is_empty()) {
			_send_protocol_message(AIControllerProtocol::build_actions_register(game_name, all_actions));
		}
		AIActionWindow *forced = get_active_forced_window();
		if (forced) {
			forced->resend_force_if_active();
		}
	} else if (command == "shutdown/graceful") {
		bool wants = bool(payload.get("wants_shutdown", false));
		emit_signal("shutdown_requested", wants);
	} else if (command == "character" || command == "startup/ack") {
		String cid = payload.get("character_id", "");
		String cname = payload.get("character_display_name", "");
		if (cid != character_id || cname != character_display_name) {
			character_id = cid;
			character_display_name = cname;
			emit_signal("character_changed", character_id, character_display_name);
		}
	}
}

void AIControllerClient::_prune_dying_actions() {
	if (dying_actions.is_empty()) {
		return;
	}
	Vector<String> expired;
	for (const KeyValue<String, DyingActionEntry> &E : dying_actions) {
		if (elapsed_time_sec >= E.value.expires_at_sec) {
			expired.push_back(E.key);
		}
	}
	for (int i = 0; i < expired.size(); i++) {
		dying_actions.erase(expired[i]);
	}
}

void AIControllerClient::_record_dying_action(const Ref<AIAction> &p_action) {
	if (p_action.is_null() || dying_grace_period_sec <= 0.0) {
		return;
	}
	DyingActionEntry entry;
	entry.action = p_action;
	entry.expires_at_sec = elapsed_time_sec + dying_grace_period_sec;
	dying_actions[p_action->get_action_name()] = entry;
}

Ref<AIAction> AIControllerClient::_resolve_action(const String &p_name, AIActionWindow *&r_window, bool &r_is_dying) {
	r_window = nullptr;
	r_is_dying = false;

	// Check active windows first (window actions can shadow permanent ones).
	for (int i = active_windows.size() - 1; i >= 0; i--) {
		AIActionWindow *win = Object::cast_to<AIActionWindow>(ObjectDB::get_instance(active_windows[i]));
		if (!win || win->is_ended()) {
			continue;
		}
		Ref<AIAction> found = win->find_action(p_name);
		if (found.is_valid()) {
			r_window = win;
			return found;
		}
	}

	if (permanent_actions.has(p_name)) {
		return permanent_actions[p_name];
	}

	_prune_dying_actions();
	if (dying_actions.has(p_name)) {
		r_is_dying = true;
		return dying_actions[p_name].action;
	}

	return Ref<AIAction>();
}

void AIControllerClient::_handle_action_invocation(const Dictionary &p_data) {
	String id = p_data.get("id", "");
	String name = p_data.get("name", "");

	Dictionary parsed_data = AIControllerProtocol::parse_action_data(p_data.get("data", Variant()));
	if (!bool(parsed_data.get("ok", false))) {
		String err_msg = parsed_data.get("error", "Malformed action data.");
		_send_protocol_message(AIControllerProtocol::build_action_result(game_name, id, false, err_msg));
		emit_signal("action_completed", id, name, false, err_msg);
		return;
	}

	Dictionary action_data = parsed_data["data"];
	emit_signal("action_received", id, name, action_data);

	AIActionWindow *owning_window = nullptr;
	bool is_dying = false;
	Ref<AIAction> action = _resolve_action(name, owning_window, is_dying);

	if (action.is_null()) {
		String msg = vformat("Action '%s' is not registered.", name);
		_send_protocol_message(AIControllerProtocol::build_action_result(game_name, id, false, msg));
		emit_signal("action_completed", id, name, false, msg);
		return;
	}

	if (is_dying) {
		String msg = vformat("Action '%s' has just expired and is no longer available.", name);
		_send_protocol_message(AIControllerProtocol::build_action_result(game_name, id, false, msg));
		emit_signal("action_completed", id, name, false, msg);
		return;
	}

	// Schema check before calling user validator.
	Dictionary schema = action->get_action_schema();
	if (!schema.is_empty()) {
		Dictionary schema_check = AIControllerProtocol::validate_value_against_schema(action_data, schema);
		if (!bool(schema_check.get("valid", true))) {
			String msg = schema_check.get("error", "Action data failed JSON schema validation.");
			_send_protocol_message(AIControllerProtocol::build_action_result(game_name, id, false, msg));
			emit_signal("action_completed", id, name, false, msg);
			return;
		}
	}

	// Phase 1: Validate.
	Dictionary state;
	Ref<AIActionResult> res = action->validate_action(action_data, state);
	if (res.is_null()) {
		res = AIActionResult::failure("Action validation returned null.");
	}

	bool ok = res->is_success();
	String msg = res->get_message();

	// Send action/result IMMEDIATELY after validation (before execution) so the agent is never blocked.
	_send_protocol_message(AIControllerProtocol::build_action_result(game_name, id, ok, msg));

	if (ok) {
		// End owning window & unregister siblings BEFORE executing to prevent double-triggers.
		if (owning_window) {
			owning_window->notify_action_succeeded(name, msg);
		}
		// Phase 2: Execute.
		action->execute_action(state);
	}

	emit_signal("action_completed", id, name, ok, msg);
}

Error AIControllerClient::register_action(const Ref<AIAction> &p_action) {
	ERR_FAIL_COND_V_MSG(p_action.is_null(), ERR_INVALID_PARAMETER, "AIControllerClient: action is null.");
	String name = p_action->get_action_name();
	ERR_FAIL_COND_V_MSG(name.is_empty(), ERR_INVALID_PARAMETER, "AIControllerClient: action name cannot be empty.");

	if (!AIControllerProtocol::validate_action_name(name)) {
		WARN_PRINT(vformat("AIControllerClient: action name '%s' does not match strict Neuro pattern ^[a-z0-9_-]+$.", name));
	}
	if (strict_neuro_mode) {
		Dictionary check = AIControllerProtocol::validate_action_schema(p_action->get_action_schema(), true);
		if (!bool(check.get("valid", true))) {
			WARN_PRINT(vformat("AIControllerClient: action '%s' schema has strict Neuro warnings: %s", name, JSON::stringify(check["errors"])));
		}
	}

	dying_actions.erase(name);
	permanent_actions[name] = p_action;

	Array arr;
	arr.push_back(p_action->to_protocol_dict());
	_send_protocol_message(AIControllerProtocol::build_actions_register(game_name, arr));
	return OK;
}

Error AIControllerClient::register_actions(const Array &p_actions) {
	Array proto_arr;
	for (int i = 0; i < p_actions.size(); i++) {
		Ref<AIAction> act = p_actions[i];
		ERR_FAIL_COND_V_MSG(act.is_null(), ERR_INVALID_PARAMETER, "AIControllerClient: null action in register_actions().");
		String name = act->get_action_name();
		ERR_FAIL_COND_V_MSG(name.is_empty(), ERR_INVALID_PARAMETER, "AIControllerClient: empty action name in register_actions().");
		dying_actions.erase(name);
		permanent_actions[name] = act;
		proto_arr.push_back(act->to_protocol_dict());
	}
	if (!proto_arr.is_empty()) {
		_send_protocol_message(AIControllerProtocol::build_actions_register(game_name, proto_arr));
	}
	return OK;
}

void AIControllerClient::unregister_action(const String &p_name) {
	if (permanent_actions.has(p_name)) {
		_record_dying_action(permanent_actions[p_name]);
		permanent_actions.erase(p_name);
	}
	PackedStringArray names;
	names.push_back(p_name);
	_send_protocol_message(AIControllerProtocol::build_actions_unregister(game_name, names));
}

void AIControllerClient::unregister_actions(const PackedStringArray &p_names) {
	for (int i = 0; i < p_names.size(); i++) {
		if (permanent_actions.has(p_names[i])) {
			_record_dying_action(permanent_actions[p_names[i]]);
			permanent_actions.erase(p_names[i]);
		}
	}
	if (!p_names.is_empty()) {
		_send_protocol_message(AIControllerProtocol::build_actions_unregister(game_name, p_names));
	}
}

PackedStringArray AIControllerClient::get_registered_action_names() const {
	PackedStringArray out;
	HashSet<String> seen;

	for (const KeyValue<String, Ref<AIAction>> &E : permanent_actions) {
		if (!seen.has(E.key)) {
			seen.insert(E.key);
			out.push_back(E.key);
		}
	}
	for (int i = 0; i < active_windows.size(); i++) {
		AIActionWindow *win = Object::cast_to<AIActionWindow>(ObjectDB::get_instance(active_windows[i]));
		if (!win || win->is_ended()) {
			continue;
		}
		PackedStringArray wnames = win->get_action_names();
		for (int j = 0; j < wnames.size(); j++) {
			if (!seen.has(wnames[j])) {
				seen.insert(wnames[j]);
				out.push_back(wnames[j]);
			}
		}
	}
	return out;
}

Array AIControllerClient::get_registered_action_dicts() const {
	Array out;
	HashMap<String, Dictionary> merged;

	for (const KeyValue<String, Ref<AIAction>> &E : permanent_actions) {
		merged[E.key] = E.value->to_protocol_dict();
	}
	for (int i = 0; i < active_windows.size(); i++) {
		AIActionWindow *win = Object::cast_to<AIActionWindow>(ObjectDB::get_instance(active_windows[i]));
		if (!win || win->is_ended()) {
			continue;
		}
		Array acts = win->get_actions();
		for (int j = 0; j < acts.size(); j++) {
			Ref<AIAction> act = acts[j];
			if (act.is_valid()) {
				merged[act->get_action_name()] = act->to_protocol_dict();
			}
		}
	}
	for (const KeyValue<String, Dictionary> &E : merged) {
		out.push_back(E.value);
	}
	return out;
}

AIActionWindow *AIControllerClient::create_action_window(Node *p_parent) {
	AIActionWindow *win = memnew(AIActionWindow);
	win->bind_client(this);
	Node *target_parent = p_parent ? p_parent : this;
	target_parent->add_child(win);
	return win;
}

bool AIControllerClient::has_active_forced_window() const {
	return get_active_forced_window() != nullptr;
}

AIActionWindow *AIControllerClient::get_active_forced_window() const {
	if (active_forced_window_id.is_null()) {
		return nullptr;
	}
	AIActionWindow *win = Object::cast_to<AIActionWindow>(ObjectDB::get_instance(active_forced_window_id));
	if (!win || win->is_ended()) {
		return nullptr;
	}
	return win;
}

void AIControllerClient::_on_window_registered(AIActionWindow *p_window) {
	if (!p_window) {
		return;
	}
	ObjectID wid = p_window->get_instance_id();
	if (!active_windows.has(wid)) {
		active_windows.push_back(wid);
	}
	Array acts = p_window->get_actions();
	Array proto_arr;
	for (int i = 0; i < acts.size(); i++) {
		Ref<AIAction> act = acts[i];
		if (act.is_valid()) {
			dying_actions.erase(act->get_action_name());
			proto_arr.push_back(act->to_protocol_dict());
		}
	}
	if (!proto_arr.is_empty()) {
		_send_protocol_message(AIControllerProtocol::build_actions_register(game_name, proto_arr));
	}
}

void AIControllerClient::_on_window_forced(AIActionWindow *p_window, const String &p_state, const String &p_query, bool p_ephemeral_context, const PackedStringArray &p_action_names, AIControllerProtocol::ForcePriority p_priority) {
	if (!p_window) {
		return;
	}
	active_forced_window_id = p_window->get_instance_id();
	_send_protocol_message(AIControllerProtocol::build_actions_force(game_name, p_state, p_query, p_ephemeral_context, p_action_names, p_priority));
}

void AIControllerClient::_on_window_ended(AIActionWindow *p_window) {
	if (!p_window) {
		return;
	}
	ObjectID wid = p_window->get_instance_id();
	active_windows.erase(wid);
	if (active_forced_window_id == wid) {
		active_forced_window_id = ObjectID();
	}

	Array acts = p_window->get_actions();
	PackedStringArray to_unreg;
	for (int i = 0; i < acts.size(); i++) {
		Ref<AIAction> act = acts[i];
		if (act.is_valid()) {
			String name = act->get_action_name();
			if (!permanent_actions.has(name)) {
				_record_dying_action(act);
				to_unreg.push_back(name);
			}
		}
	}
	if (!to_unreg.is_empty()) {
		_send_protocol_message(AIControllerProtocol::build_actions_unregister(game_name, to_unreg));
	}
}

void AIControllerClient::send_context(const String &p_message, bool p_silent) {
	_send_protocol_message(AIControllerProtocol::build_context(game_name, p_message, p_silent));
}

void AIControllerClient::notify_speech_started(const String &p_speaker, const String &p_text) {
	_send_protocol_message(AIControllerProtocol::build_speech_started(game_name, p_speaker, p_text));
}

void AIControllerClient::notify_speech_ended() {
	_send_protocol_message(AIControllerProtocol::build_speech_ended(game_name));
}

void AIControllerClient::notify_shutdown_ready() {
	_send_protocol_message(AIControllerProtocol::build_shutdown_ready(game_name));
}

void AIControllerClient::force_actions(const String &p_state, const String &p_query, const PackedStringArray &p_action_names, bool p_ephemeral_context, AIControllerProtocol::ForcePriority p_priority) {
	_send_protocol_message(AIControllerProtocol::build_actions_force(game_name, p_state, p_query, p_ephemeral_context, p_action_names, p_priority));
}

void AIControllerClient::send_observation(const Dictionary &p_observation) {
	if (strict_neuro_mode) {
		send_context(JSON::stringify(p_observation), true);
		return;
	}
	_send_protocol_message(AIControllerProtocol::build_observation(game_name, p_observation, agent_id));
}

void AIControllerClient::send_episodic_event(const String &p_event_type, const Dictionary &p_payload) {
	if (strict_neuro_mode) {
		send_context(vformat("[%s] %s", p_event_type, JSON::stringify(p_payload)), false);
		return;
	}
	_send_protocol_message(AIControllerProtocol::build_episodic_event(game_name, p_event_type, p_payload, agent_id));
}

void AIControllerClient::send_vision_frame(const Ref<Image> &p_image, const Dictionary &p_metadata) {
	Dictionary summary = p_metadata.duplicate();
	if (p_image.is_valid()) {
		summary["width"] = p_image->get_width();
		summary["height"] = p_image->get_height();
#ifdef MODULE_AI_CONTEXT_ENABLED
		Ref<AIVisionSerializer> vis;
		vis.instantiate();
		summary["ascii"] = vis->image_to_ascii(p_image, 48, 24);
#endif
	}
	if (strict_neuro_mode) {
		String desc = summary.has("ascii") ? String(summary["ascii"]) : JSON::stringify(summary);
		send_context(desc, true);
		return;
	}
	_send_protocol_message(AIControllerProtocol::build_vision_frame(game_name, summary, agent_id));
}

Dictionary AIControllerClient::invoke_action_locally(const String &p_name, const Dictionary &p_data, const String &p_id) {
	String call_id = p_id.is_empty() ? ("local_" + itos(Time::get_singleton()->get_ticks_usec())) : p_id;

	AIActionWindow *owning_window = nullptr;
	bool is_dying = false;
	Ref<AIAction> action = _resolve_action(p_name, owning_window, is_dying);

	Dictionary out;
	out["id"] = call_id;
	out["name"] = p_name;

	if (action.is_null() || is_dying) {
		out["success"] = false;
		out["message"] = is_dying ? vformat("Action '%s' has expired.", p_name) : vformat("Action '%s' is not registered.", p_name);
		return out;
	}

	Dictionary schema = action->get_action_schema();
	if (!schema.is_empty()) {
		Dictionary check = AIControllerProtocol::validate_value_against_schema(p_data, schema);
		if (!bool(check.get("valid", true))) {
			out["success"] = false;
			out["message"] = check.get("error", "Schema validation failed.");
			return out;
		}
	}

	Dictionary state;
	Ref<AIActionResult> res = action->validate_action(p_data, state);
	if (res.is_null()) {
		res = AIActionResult::failure("Validation returned null.");
	}

	out["success"] = res->is_success();
	out["message"] = res->get_message();

	if (res->is_success()) {
		if (owning_window) {
			owning_window->notify_action_succeeded(p_name, res->get_message());
		}
		action->execute_action(state);
	}
	return out;
}

Dictionary AIControllerClient::get_status_dict() const {
	Dictionary d;
	d["game_name"] = game_name;
	d["agent_id"] = agent_id;
	d["connected"] = is_open;
	d["transport"] = transport_mode == TRANSPORT_DIRECT ? "direct" : "websocket";
	d["strict_neuro_mode"] = strict_neuro_mode;
	d["character_id"] = character_id;
	d["character_display_name"] = character_display_name;
	d["registered_actions"] = get_registered_action_names();
	d["active_window_count"] = active_windows.size();
	d["has_forced_window"] = has_active_forced_window();
	return d;
}

AIControllerClient::AIControllerClient() {
	set_process_mode(PROCESS_MODE_ALWAYS);
	if (ProjectSettings::get_singleton()) {
		if (ProjectSettings::get_singleton()->has_setting("ai_controller/connection/reconnect_interval_sec")) {
			reconnect_interval_sec = double(GLOBAL_GET("ai_controller/connection/reconnect_interval_sec"));
		}
		if (ProjectSettings::get_singleton()->has_setting("ai_controller/actions/dying_grace_period_sec")) {
			dying_grace_period_sec = double(GLOBAL_GET("ai_controller/actions/dying_grace_period_sec"));
		}
	}
}

AIControllerClient::~AIControllerClient() {
	detach_local_server();
	disconnect_from_server();
}
