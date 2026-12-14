/**************************************************************************/
/*  ai_controller_server.cpp                                              */
/**************************************************************************/
/*                         This file is part of:                          */
/*                             BLAZIUM ENGINE                             */
/*                          https://blazium.app                           */
/**************************************************************************/

#include "ai_controller_server.h"

#include "ai_controller_client.h"
#include "ai_controller_registry.h"

#include "core/config/project_settings.h"
#include "core/io/json.h"
#include "core/object/class_db.h"

void AIControllerServer::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_character_id", "id"), &AIControllerServer::set_character_id);
	ClassDB::bind_method(D_METHOD("get_character_id"), &AIControllerServer::get_character_id);
	ClassDB::bind_method(D_METHOD("set_character_display_name", "name"), &AIControllerServer::set_character_display_name);
	ClassDB::bind_method(D_METHOD("get_character_display_name"), &AIControllerServer::get_character_display_name);
	ClassDB::bind_method(D_METHOD("set_bind_host", "host"), &AIControllerServer::set_bind_host);
	ClassDB::bind_method(D_METHOD("get_bind_host"), &AIControllerServer::get_bind_host);
	ClassDB::bind_method(D_METHOD("set_listen_port", "port"), &AIControllerServer::set_listen_port);
	ClassDB::bind_method(D_METHOD("get_listen_port"), &AIControllerServer::get_listen_port);
	ClassDB::bind_method(D_METHOD("set_auth_token", "token"), &AIControllerServer::set_auth_token);
	ClassDB::bind_method(D_METHOD("get_auth_token"), &AIControllerServer::get_auth_token);
	ClassDB::bind_method(D_METHOD("set_max_payload_bytes", "bytes"), &AIControllerServer::set_max_payload_bytes);
	ClassDB::bind_method(D_METHOD("get_max_payload_bytes"), &AIControllerServer::get_max_payload_bytes);
	ClassDB::bind_method(D_METHOD("set_max_force_retries", "retries"), &AIControllerServer::set_max_force_retries);
	ClassDB::bind_method(D_METHOD("get_max_force_retries"), &AIControllerServer::get_max_force_retries);
	ClassDB::bind_method(D_METHOD("set_force_retry_delay_sec", "sec"), &AIControllerServer::set_force_retry_delay_sec);
	ClassDB::bind_method(D_METHOD("get_force_retry_delay_sec"), &AIControllerServer::get_force_retry_delay_sec);
	ClassDB::bind_method(D_METHOD("set_backend", "backend"), &AIControllerServer::set_backend);
	ClassDB::bind_method(D_METHOD("get_backend"), &AIControllerServer::get_backend);

	ClassDB::bind_method(D_METHOD("start_listening", "port", "bind_host"), &AIControllerServer::start_listening, DEFVAL(-1), DEFVAL(String()));
	ClassDB::bind_method(D_METHOD("stop_listening"), &AIControllerServer::stop_listening);
	ClassDB::bind_method(D_METHOD("is_listening"), &AIControllerServer::is_listening);

	ClassDB::bind_method(D_METHOD("dispatch_action", "peer_id", "action_name", "data", "custom_id"), &AIControllerServer::dispatch_action, DEFVAL(Dictionary()), DEFVAL(String()));
	ClassDB::bind_method(D_METHOD("request_reregister_all", "peer_id"), &AIControllerServer::request_reregister_all);
	ClassDB::bind_method(D_METHOD("request_graceful_shutdown", "peer_id", "wants_shutdown"), &AIControllerServer::request_graceful_shutdown, DEFVAL(true));
	ClassDB::bind_method(D_METHOD("trigger_decision", "peer_id"), &AIControllerServer::trigger_decision);
	ClassDB::bind_method(D_METHOD("inject_external_context", "peer_id", "message", "silent"), &AIControllerServer::inject_external_context, DEFVAL(false));

	ClassDB::bind_method(D_METHOD("get_connected_peer_ids"), &AIControllerServer::get_connected_peer_ids);
	ClassDB::bind_method(D_METHOD("get_peer_actions", "peer_id"), &AIControllerServer::get_peer_actions);
	ClassDB::bind_method(D_METHOD("get_peer_state", "peer_id"), &AIControllerServer::get_peer_state);
	ClassDB::bind_method(D_METHOD("is_peer_speech_active", "peer_id"), &AIControllerServer::is_peer_speech_active);
	ClassDB::bind_method(D_METHOD("get_status_dict"), &AIControllerServer::get_status_dict);

	ADD_PROPERTY(PropertyInfo(Variant::STRING, "character_id"), "set_character_id", "get_character_id");
	ADD_PROPERTY(PropertyInfo(Variant::STRING, "character_display_name"), "set_character_display_name", "get_character_display_name");
	ADD_PROPERTY(PropertyInfo(Variant::STRING, "bind_host"), "set_bind_host", "get_bind_host");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "listen_port"), "set_listen_port", "get_listen_port");
	ADD_PROPERTY(PropertyInfo(Variant::STRING, "auth_token"), "set_auth_token", "get_auth_token");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "max_payload_bytes"), "set_max_payload_bytes", "get_max_payload_bytes");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "max_force_retries"), "set_max_force_retries", "get_max_force_retries");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "force_retry_delay_sec"), "set_force_retry_delay_sec", "get_force_retry_delay_sec");

	ADD_SIGNAL(MethodInfo("client_connected", PropertyInfo(Variant::INT, "peer_id"), PropertyInfo(Variant::STRING, "game")));
	ADD_SIGNAL(MethodInfo("client_disconnected", PropertyInfo(Variant::INT, "peer_id"), PropertyInfo(Variant::STRING, "game")));
	ADD_SIGNAL(MethodInfo("actions_updated", PropertyInfo(Variant::INT, "peer_id"), PropertyInfo(Variant::ARRAY, "actions")));
	ADD_SIGNAL(MethodInfo("context_received", PropertyInfo(Variant::INT, "peer_id"), PropertyInfo(Variant::STRING, "message"), PropertyInfo(Variant::BOOL, "silent")));
	ADD_SIGNAL(MethodInfo("force_requested", PropertyInfo(Variant::INT, "peer_id"), PropertyInfo(Variant::DICTIONARY, "force_info")));
	ADD_SIGNAL(MethodInfo("action_result_received", PropertyInfo(Variant::INT, "peer_id"), PropertyInfo(Variant::STRING, "id"), PropertyInfo(Variant::BOOL, "success"), PropertyInfo(Variant::STRING, "message")));
	ADD_SIGNAL(MethodInfo("speech_state_changed", PropertyInfo(Variant::INT, "peer_id"), PropertyInfo(Variant::BOOL, "active")));
	ADD_SIGNAL(MethodInfo("shutdown_ready_received", PropertyInfo(Variant::INT, "peer_id")));
	ADD_SIGNAL(MethodInfo("decision_requested", PropertyInfo(Variant::INT, "peer_id"), PropertyInfo(Variant::DICTIONARY, "game_state"), PropertyInfo(Variant::ARRAY, "actions"), PropertyInfo(Variant::DICTIONARY, "force_info")));
}

void AIControllerServer::_notification(int p_what) {
	switch (p_what) {
		case NOTIFICATION_ENTER_TREE: {
			set_process(true);
			if (AIControllerRegistry::get_singleton()) {
				AIControllerRegistry::get_singleton()->register_server(this);
			}
		} break;
		case NOTIFICATION_PROCESS: {
			double delta = get_process_delta_time();
			_poll_network(delta);
			_poll_force_retries(delta);
		} break;
		case NOTIFICATION_EXIT_TREE: {
			if (AIControllerRegistry::get_singleton()) {
				AIControllerRegistry::get_singleton()->unregister_server(this);
			}
		} break;
		case NOTIFICATION_PREDELETE: {
			stop_listening();
			if (AIControllerRegistry::get_singleton()) {
				AIControllerRegistry::get_singleton()->unregister_server(this);
			}
		} break;
	}
}

Error AIControllerServer::start_listening(int p_port, const String &p_bind_host) {
#if defined(WEB_ENABLED) || !defined(MODULE_WEBSOCKET_ENABLED)
	(void)p_port;
	(void)p_bind_host;
	return ERR_UNAVAILABLE;
#else
	if (p_port > 0) {
		listen_port = CLAMP(p_port, 1, 65535);
	}
	if (!p_bind_host.is_empty()) {
		bind_host = p_bind_host;
	}

	stop_listening();

	tcp_server.instantiate();
	IPAddress ip(bind_host);
	Error err = tcp_server->listen(static_cast<uint16_t>(listen_port), ip);
	if (err != OK) {
		tcp_server.unref();
		return err;
	}
	listening = true;
	return OK;
#endif
}

void AIControllerServer::stop_listening() {
	listening = false;
	if (tcp_server.is_valid()) {
		tcp_server->stop();
		tcp_server.unref();
	}

	Vector<int64_t> ws_peers;
	for (const KeyValue<int64_t, ClientSession> &E : sessions) {
		if (!E.value.is_direct) {
			ws_peers.push_back(E.key);
		}
	}
	for (int i = 0; i < ws_peers.size(); i++) {
#ifdef MODULE_WEBSOCKET_ENABLED
		if (sessions[ws_peers[i]].ws_peer.is_valid()) {
			sessions[ws_peers[i]].ws_peer->close(1001, "server_stopped");
		}
#endif
		sessions.erase(ws_peers[i]);
	}
}

int64_t AIControllerServer::attach_direct_client(AIControllerClient *p_client) {
	ERR_FAIL_NULL_V(p_client, 0);
	int64_t pid = next_peer_id++;
	ClientSession sess;
	sess.peer_id = pid;
	sess.is_direct = true;
	sess.direct_client_id = p_client->get_instance_id();
	sess.handshake_done = true;
	sess.game_name = p_client->get_game_name();
	sessions[pid] = sess;

	emit_signal("client_connected", pid, sess.game_name);
	_send_to_session(sessions[pid], AIControllerProtocol::build_character_metadata(character_id, character_display_name));
	return pid;
}

void AIControllerServer::detach_direct_client(int64_t p_peer_id) {
	if (!sessions.has(p_peer_id)) {
		return;
	}
	String game = sessions[p_peer_id].game_name;
	if (backend.is_valid()) {
		backend->cancel_peer_request(p_peer_id);
	}
	sessions.erase(p_peer_id);
	emit_signal("client_disconnected", p_peer_id, game);
}

void AIControllerServer::_receive_direct_message(int64_t p_peer_id, const Dictionary &p_message) {
	if (!sessions.has(p_peer_id)) {
		return;
	}
	Dictionary parsed;
	parsed["ok"] = true;
	parsed["command"] = String(p_message.get("command", ""));
	parsed["game"] = String(p_message.get("game", ""));
	parsed["data"] = p_message.get("data", Dictionary());
	parsed["raw"] = p_message;
	_handle_client_message(p_peer_id, parsed);
}

void AIControllerServer::_send_to_session(ClientSession &p_session, const Dictionary &p_message) {
	if (p_session.is_direct) {
		AIControllerClient *cli = Object::cast_to<AIControllerClient>(ObjectDB::get_instance(p_session.direct_client_id));
		if (cli) {
			cli->_receive_direct_message(p_message);
		}
		return;
	}
#ifdef MODULE_WEBSOCKET_ENABLED
	if (p_session.ws_peer.is_valid() && p_session.ws_peer->get_ready_state() == WebSocketPeer::STATE_OPEN) {
		String payload = AIControllerProtocol::encode_message(p_message);
		CharString utf8 = payload.utf8();
		p_session.ws_peer->send(reinterpret_cast<const uint8_t *>(utf8.get_data()), utf8.length(), WebSocketPeer::WRITE_MODE_TEXT);
	}
#endif
}

void AIControllerServer::_poll_network(double p_delta) {
	(void)p_delta;
#if !defined(WEB_ENABLED) && defined(MODULE_WEBSOCKET_ENABLED)
	if (listening && tcp_server.is_valid()) {
		while (tcp_server->is_connection_available()) {
			Ref<StreamPeerTCP> tcp = tcp_server->take_connection();
			if (tcp.is_null()) {
				break;
			}
			Ref<WebSocketPeer> ws = Ref<WebSocketPeer>(WebSocketPeer::create());
			if (ws.is_null()) {
				break;
			}
			ws->set_inbound_buffer_size(max_payload_bytes);
			if (ws->accept_stream(tcp) != OK) {
				continue;
			}
			int64_t pid = next_peer_id++;
			ClientSession sess;
			sess.peer_id = pid;
			sess.is_direct = false;
			sess.ws_peer = ws;
			sess.handshake_done = false;
			sessions[pid] = sess;
		}
	}

	Vector<int64_t> closed_peers;
	for (KeyValue<int64_t, ClientSession> &E : sessions) {
		ClientSession &sess = E.value;
		if (sess.is_direct || sess.ws_peer.is_null()) {
			continue;
		}
		sess.ws_peer->poll();
		WebSocketPeer::State st = sess.ws_peer->get_ready_state();
		if (st == WebSocketPeer::STATE_OPEN) {
			if (!sess.handshake_done) {
				sess.handshake_done = true;
				emit_signal("client_connected", sess.peer_id, sess.game_name);
				_send_to_session(sess, AIControllerProtocol::build_character_metadata(character_id, character_display_name));
			}
			while (sess.ws_peer->get_available_packet_count() > 0) {
				const uint8_t *pkt = nullptr;
				int pkt_len = 0;
				Error err = sess.ws_peer->get_packet(&pkt, pkt_len);
				if (err != OK || !pkt || pkt_len <= 0 || pkt_len > max_payload_bytes) {
					continue;
				}
				String text = String::utf8(reinterpret_cast<const char *>(pkt), pkt_len);
				Dictionary parsed = AIControllerProtocol::parse_message(text);
				if (bool(parsed.get("ok", false))) {
					_handle_client_message(sess.peer_id, parsed);
				}
			}
		} else if (st == WebSocketPeer::STATE_CLOSED) {
			closed_peers.push_back(sess.peer_id);
		}
	}

	for (int i = 0; i < closed_peers.size(); i++) {
		int64_t pid = closed_peers[i];
		String game = sessions[pid].game_name;
		if (backend.is_valid()) {
			backend->cancel_peer_request(pid);
		}
		sessions.erase(pid);
		emit_signal("client_disconnected", pid, game);
	}
#endif
}

void AIControllerServer::_poll_force_retries(double p_delta) {
	Vector<int64_t> ready_peers;
	for (KeyValue<int64_t, ClientSession> &E : sessions) {
		ActiveForce &f = E.value.force;
		if (f.active && f.waiting_for_retry) {
			f.retry_timer_sec -= p_delta;
			if (f.retry_timer_sec <= 0.0) {
				f.waiting_for_retry = false;
				ready_peers.push_back(E.key);
			}
		}
	}
	for (int i = 0; i < ready_peers.size(); i++) {
		int64_t pid = ready_peers[i];
		if (!sessions.has(pid)) {
			continue;
		}
		const ActiveForce &f = sessions[pid].force;
		Dictionary fi;
		fi["state"] = f.state;
		fi["query"] = f.query;
		fi["ephemeral_context"] = f.ephemeral_context;
		fi["priority"] = AIControllerProtocol::priority_to_string(f.priority);
		Array names;
		for (int j = 0; j < f.action_names.size(); j++) {
			names.push_back(f.action_names[j]);
		}
		fi["action_names"] = names;
		fi["last_error"] = f.last_error;
		fi["retry_attempt"] = f.retries_used;
		_trigger_backend_decision(pid, fi);
	}
}

Array AIControllerServer::_session_actions_array(const ClientSession &p_session) const {
	Array out;
	for (const KeyValue<String, Dictionary> &E : p_session.registered_actions) {
		out.push_back(E.value);
	}
	return out;
}

Dictionary AIControllerServer::_session_state_dict(const ClientSession &p_session) const {
	Dictionary d;
	d["peer_id"] = p_session.peer_id;
	d["game"] = p_session.game_name;
	d["is_direct"] = p_session.is_direct;
	d["speech_active"] = p_session.speech_active;
	d["action_count"] = p_session.registered_actions.size();
	d["context_history"] = p_session.context_history;
	if (!p_session.last_observation.is_empty()) {
		d["last_observation"] = p_session.last_observation;
	}
	return d;
}

void AIControllerServer::_handle_client_message(int64_t p_peer_id, const Dictionary &p_parsed) {
	if (!sessions.has(p_peer_id)) {
		return;
	}
	ClientSession &sess = sessions[p_peer_id];
	String cmd = p_parsed.get("command", "");
	String game = p_parsed.get("game", "");
	if (!game.is_empty()) {
		sess.game_name = game;
	}
	Dictionary payload = p_parsed.get("data", Dictionary()).get_type() == Variant::DICTIONARY ? Dictionary(p_parsed["data"]) : Dictionary();

	if (cmd == "startup") {
		sess.registered_actions.clear();
		sess.force = ActiveForce();
		_send_to_session(sess, AIControllerProtocol::build_character_metadata(character_id, character_display_name));
	} else if (cmd == "context") {
		String msg = payload.get("message", "");
		bool silent = bool(payload.get("silent", false));
		Dictionary entry;
		entry["message"] = msg;
		entry["silent"] = silent;
		sess.context_history.push_back(entry);
		if (sess.context_history.size() > 64) {
			sess.context_history.remove_at(0);
		}
		if (backend.is_valid()) {
			backend->on_context(p_peer_id, msg, silent);
		}
		emit_signal("context_received", p_peer_id, msg, silent);
	} else if (cmd == "context/observation" || cmd == "context/event" || cmd == "context/vision") {
		sess.last_observation = payload;
		String summary = JSON::stringify(payload);
		if (backend.is_valid()) {
			backend->on_context(p_peer_id, summary, true);
		}
		emit_signal("context_received", p_peer_id, summary, true);
	} else if (cmd == "actions/register") {
		Array actions = payload.get("actions", Array());
		for (int i = 0; i < actions.size(); i++) {
			if (actions[i].get_type() == Variant::DICTIONARY) {
				Dictionary act = actions[i];
				String name = act.get("name", "");
				if (!name.is_empty()) {
					sess.registered_actions[name] = act;
				}
			}
		}
		emit_signal("actions_updated", p_peer_id, _session_actions_array(sess));
	} else if (cmd == "actions/unregister") {
		Array names = payload.get("action_names", Array());
		for (int i = 0; i < names.size(); i++) {
			sess.registered_actions.erase(String(names[i]));
		}
		emit_signal("actions_updated", p_peer_id, _session_actions_array(sess));
	} else if (cmd == "actions/force") {
		ActiveForce &f = sess.force;
		f.active = true;
		f.state = payload.get("state", "");
		f.query = payload.get("query", "");
		f.ephemeral_context = bool(payload.get("ephemeral_context", false));
		f.priority = AIControllerProtocol::string_to_priority(payload.get("priority", "low"));
		f.action_names.clear();
		Array an = payload.get("action_names", Array());
		for (int i = 0; i < an.size(); i++) {
			f.action_names.push_back(String(an[i]));
		}
		f.retries_used = 0;
		f.waiting_for_retry = false;
		f.last_error = "";

		emit_signal("force_requested", p_peer_id, payload);

		// Suppress non-critical forces while speech is active; critical forces preempt immediately.
		if (!sess.speech_active || f.priority == AIControllerProtocol::PRIORITY_CRITICAL) {
			_trigger_backend_decision(p_peer_id, payload);
		}
	} else if (cmd == "action/result") {
		String id = payload.get("id", "");
		bool ok = bool(payload.get("success", false));
		String msg = payload.get("message", "");

		if (backend.is_valid()) {
			backend->on_action_result(p_peer_id, id, ok, msg);
		}
		emit_signal("action_result_received", p_peer_id, id, ok, msg);

		if (sess.force.active && (sess.force.pending_action_id.is_empty() || sess.force.pending_action_id == id)) {
			if (ok) {
				sess.force = ActiveForce();
			} else if (sess.force.retries_used < max_force_retries) {
				sess.force.retries_used++;
				sess.force.last_error = msg;
				if (force_retry_delay_sec <= 0.0) {
					Dictionary fi;
					fi["state"] = sess.force.state;
					fi["query"] = sess.force.query;
					fi["ephemeral_context"] = sess.force.ephemeral_context;
					fi["priority"] = AIControllerProtocol::priority_to_string(sess.force.priority);
					Array names;
					for (int j = 0; j < sess.force.action_names.size(); j++) {
						names.push_back(sess.force.action_names[j]);
					}
					fi["action_names"] = names;
					fi["last_error"] = msg;
					fi["retry_attempt"] = sess.force.retries_used;
					_trigger_backend_decision(p_peer_id, fi);
				} else {
					sess.force.waiting_for_retry = true;
					sess.force.retry_timer_sec = force_retry_delay_sec;
				}
			} else {
				sess.force = ActiveForce();
			}
		}
	} else if (cmd == "speech/started") {
		sess.speech_active = true;
		if (backend.is_valid()) {
			backend->on_speech_state(p_peer_id, true);
		}
		emit_signal("speech_state_changed", p_peer_id, true);
	} else if (cmd == "speech/ended") {
		sess.speech_active = false;
		if (backend.is_valid()) {
			backend->on_speech_state(p_peer_id, false);
		}
		emit_signal("speech_state_changed", p_peer_id, false);

		// Resume any force that was deferred during speech.
		if (sess.force.active && sess.force.pending_action_id.is_empty() && !sess.force.waiting_for_retry) {
			Dictionary fi;
			fi["state"] = sess.force.state;
			fi["query"] = sess.force.query;
			fi["ephemeral_context"] = sess.force.ephemeral_context;
			fi["priority"] = AIControllerProtocol::priority_to_string(sess.force.priority);
			Array names;
			for (int j = 0; j < sess.force.action_names.size(); j++) {
				names.push_back(sess.force.action_names[j]);
			}
			fi["action_names"] = names;
			_trigger_backend_decision(p_peer_id, fi);
		}
	} else if (cmd == "shutdown/ready") {
		emit_signal("shutdown_ready_received", p_peer_id);
	}
}

void AIControllerServer::_trigger_backend_decision(int64_t p_peer_id, const Dictionary &p_force_info) {
	if (!sessions.has(p_peer_id)) {
		return;
	}
	ClientSession &sess = sessions[p_peer_id];
	Array actions = _session_actions_array(sess);
	Dictionary state = _session_state_dict(sess);

	if (backend.is_valid()) {
		Dictionary decision = backend->decide_action(this, p_peer_id, state, actions, p_force_info);
		if (!decision.is_empty() && decision.has("action")) {
			String act_name = decision["action"];
			Dictionary act_data = decision.get("data", Dictionary()).get_type() == Variant::DICTIONARY ? Dictionary(decision["data"]) : Dictionary();
			if (!act_name.is_empty()) {
				(void)dispatch_action(p_peer_id, act_name, act_data);
			}
		}
	} else {
		emit_signal("decision_requested", p_peer_id, state, actions, p_force_info);
	}
}

String AIControllerServer::dispatch_action(int64_t p_peer_id, const String &p_action_name, const Dictionary &p_data, const String &p_custom_id) {
	if (!sessions.has(p_peer_id)) {
		return String();
	}
	ClientSession &sess = sessions[p_peer_id];
	String id = p_custom_id.is_empty() ? ("act_" + itos(next_action_id++)) : p_custom_id;
	if (sess.force.active) {
		sess.force.pending_action_id = id;
	}
	Dictionary msg = AIControllerProtocol::build_action_invoke(id, p_action_name, p_data, encode_action_data_as_json_string);
	_send_to_session(sess, msg);
	return id;
}

void AIControllerServer::request_reregister_all(int64_t p_peer_id) {
	if (!sessions.has(p_peer_id)) {
		return;
	}
	_send_to_session(sessions[p_peer_id], AIControllerProtocol::build_reregister_all());
}

void AIControllerServer::request_graceful_shutdown(int64_t p_peer_id, bool p_wants_shutdown) {
	if (!sessions.has(p_peer_id)) {
		return;
	}
	_send_to_session(sessions[p_peer_id], AIControllerProtocol::build_shutdown_graceful(p_wants_shutdown));
}

void AIControllerServer::trigger_decision(int64_t p_peer_id) {
	if (!sessions.has(p_peer_id)) {
		return;
	}
	if (sessions[p_peer_id].speech_active) {
		return;
	}
	_trigger_backend_decision(p_peer_id, Dictionary());
}

void AIControllerServer::inject_external_context(int64_t p_peer_id, const String &p_message, bool p_silent) {
	if (!sessions.has(p_peer_id)) {
		return;
	}
	Dictionary entry;
	entry["message"] = p_message;
	entry["silent"] = p_silent;
	sessions[p_peer_id].context_history.push_back(entry);
	if (backend.is_valid()) {
		backend->on_context(p_peer_id, p_message, p_silent);
	}
	emit_signal("context_received", p_peer_id, p_message, p_silent);
}

PackedInt64Array AIControllerServer::get_connected_peer_ids() const {
	PackedInt64Array out;
	for (const KeyValue<int64_t, ClientSession> &E : sessions) {
		out.push_back(E.key);
	}
	return out;
}

Array AIControllerServer::get_peer_actions(int64_t p_peer_id) const {
	if (!sessions.has(p_peer_id)) {
		return Array();
	}
	return _session_actions_array(sessions[p_peer_id]);
}

Dictionary AIControllerServer::get_peer_state(int64_t p_peer_id) const {
	if (!sessions.has(p_peer_id)) {
		return Dictionary();
	}
	return _session_state_dict(sessions[p_peer_id]);
}

bool AIControllerServer::is_peer_speech_active(int64_t p_peer_id) const {
	if (!sessions.has(p_peer_id)) {
		return false;
	}
	return sessions[p_peer_id].speech_active;
}

Dictionary AIControllerServer::get_status_dict() const {
	Dictionary d;
	d["listening"] = listening;
	d["bind_host"] = bind_host;
	d["listen_port"] = listen_port;
	d["character_id"] = character_id;
	d["character_display_name"] = character_display_name;
	d["connected_peers"] = get_connected_peer_ids().size();
	d["has_backend"] = backend.is_valid();
	return d;
}

AIControllerServer::AIControllerServer() {
	set_process_mode(PROCESS_MODE_ALWAYS);
	if (ProjectSettings::get_singleton()) {
		if (ProjectSettings::get_singleton()->has_setting("ai_controller/server/default_bind_host")) {
			bind_host = GLOBAL_GET("ai_controller/server/default_bind_host");
		}
		if (ProjectSettings::get_singleton()->has_setting("ai_controller/server/default_port")) {
			listen_port = int(GLOBAL_GET("ai_controller/server/default_port"));
		}
		if (ProjectSettings::get_singleton()->has_setting("ai_controller/server/max_force_retries")) {
			max_force_retries = int(GLOBAL_GET("ai_controller/server/max_force_retries"));
		}
	}
}

AIControllerServer::~AIControllerServer() {
	stop_listening();
}
