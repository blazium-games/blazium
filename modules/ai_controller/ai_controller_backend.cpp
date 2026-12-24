/**************************************************************************/
/*  ai_controller_backend.cpp                                             */
/**************************************************************************/
/*                         This file is part of:                          */
/*                             BLAZIUM ENGINE                             */
/*                          https://blazium.app                           */
/**************************************************************************/

#include "ai_controller_backend.h"

#include "core/object/class_db.h"

void AIControllerBackend::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_decide_callable", "callable"), &AIControllerBackend::set_decide_callable);
	ClassDB::bind_method(D_METHOD("set_context_callable", "callable"), &AIControllerBackend::set_context_callable);
	ClassDB::bind_method(D_METHOD("set_result_callable", "callable"), &AIControllerBackend::set_result_callable);

	GDVIRTUAL_BIND(_decide_action, "peer_id", "game_state", "actions", "force_info");
	GDVIRTUAL_BIND(_on_context, "peer_id", "message", "silent");
	GDVIRTUAL_BIND(_on_action_result, "peer_id", "action_id", "success", "message");
	GDVIRTUAL_BIND(_on_speech_state, "peer_id", "active");
	GDVIRTUAL_BIND(_cancel_peer_request, "peer_id");
}

Dictionary AIControllerBackend::decide_action(AIControllerServer *p_server, int64_t p_peer_id, const Dictionary &p_game_state, const Array &p_actions, const Dictionary &p_force_info) {
	(void)p_server;
	Dictionary ret;
	if (GDVIRTUAL_CALL(_decide_action, p_peer_id, p_game_state, p_actions, p_force_info, ret)) {
		return ret;
	}
	if (decide_callable.is_valid()) {
		Variant args[4] = { p_peer_id, p_game_state, p_actions, p_force_info };
		const Variant *argptrs[4] = { &args[0], &args[1], &args[2], &args[3] };
		Variant res;
		Callable::CallError ce;
		decide_callable.callp(argptrs, 4, res, ce);
		if (ce.error == Callable::CallError::CALL_OK && res.get_type() == Variant::DICTIONARY) {
			return Dictionary(res);
		}
	}
	return Dictionary();
}

void AIControllerBackend::on_context(int64_t p_peer_id, const String &p_message, bool p_silent) {
	if (GDVIRTUAL_CALL(_on_context, p_peer_id, p_message, p_silent)) {
		return;
	}
	if (context_callable.is_valid()) {
		Variant args[3] = { p_peer_id, p_message, p_silent };
		const Variant *argptrs[3] = { &args[0], &args[1], &args[2] };
		Variant res;
		Callable::CallError ce;
		context_callable.callp(argptrs, 3, res, ce);
	}
}

void AIControllerBackend::on_action_result(int64_t p_peer_id, const String &p_action_id, bool p_success, const String &p_message) {
	if (GDVIRTUAL_CALL(_on_action_result, p_peer_id, p_action_id, p_success, p_message)) {
		return;
	}
	if (result_callable.is_valid()) {
		Variant args[4] = { p_peer_id, p_action_id, p_success, p_message };
		const Variant *argptrs[4] = { &args[0], &args[1], &args[2], &args[3] };
		Variant res;
		Callable::CallError ce;
		result_callable.callp(argptrs, 4, res, ce);
	}
}

void AIControllerBackend::on_speech_state(int64_t p_peer_id, bool p_active) {
	GDVIRTUAL_CALL(_on_speech_state, p_peer_id, p_active);
}

void AIControllerBackend::cancel_peer_request(int64_t p_peer_id) {
	GDVIRTUAL_CALL(_cancel_peer_request, p_peer_id);
}
