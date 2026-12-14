/**************************************************************************/
/*  ai_controller_local_llm_backend.cpp                                   */
/**************************************************************************/
/*                         This file is part of:                          */
/*                             BLAZIUM ENGINE                             */
/*                          https://blazium.app                           */
/**************************************************************************/

#include "ai_controller_local_llm_backend.h"

#include "ai_controller_protocol.h"
#include "ai_controller_server.h"

#include "core/io/image.h"
#include "core/io/json.h"
#include "core/object/callable_mp.h"
#include "core/object/class_db.h"

void AIControllerLocalLLMBackend::_bind_methods() {
	ClassDB::bind_method(D_METHOD("attach_llm_session", "session"), &AIControllerLocalLLMBackend::attach_llm_session);
	ClassDB::bind_method(D_METHOD("detach_llm_session"), &AIControllerLocalLLMBackend::detach_llm_session);
	ClassDB::bind_method(D_METHOD("attach_ai_context", "context"), &AIControllerLocalLLMBackend::attach_ai_context);
	ClassDB::bind_method(D_METHOD("detach_ai_context"), &AIControllerLocalLLMBackend::detach_ai_context);
	ClassDB::bind_method(D_METHOD("set_use_gbnf_grammar", "enabled"), &AIControllerLocalLLMBackend::set_use_gbnf_grammar);
	ClassDB::bind_method(D_METHOD("get_use_gbnf_grammar"), &AIControllerLocalLLMBackend::get_use_gbnf_grammar);
	ClassDB::bind_method(D_METHOD("set_memory_namespace", "ns"), &AIControllerLocalLLMBackend::set_memory_namespace);
	ClassDB::bind_method(D_METHOD("get_memory_namespace"), &AIControllerLocalLLMBackend::get_memory_namespace);

	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "use_gbnf_grammar"), "set_use_gbnf_grammar", "get_use_gbnf_grammar");
	ADD_PROPERTY(PropertyInfo(Variant::STRING, "memory_namespace"), "set_memory_namespace", "get_memory_namespace");
}

void AIControllerLocalLLMBackend::_disconnect_llm() {
	if (llm_session_id.is_null()) {
		return;
	}
	Object *llm = ObjectDB::get_instance(llm_session_id);
	if (llm) {
		Callable c_done = callable_mp(this, &AIControllerLocalLLMBackend::_on_generation_completed);
		Callable c_fail = callable_mp(this, &AIControllerLocalLLMBackend::_on_generation_failed);
		Callable c_cancel = callable_mp(this, &AIControllerLocalLLMBackend::_on_generation_cancelled);
		if (llm->is_connected("generation_completed", c_done)) {
			llm->disconnect("generation_completed", c_done);
		}
		if (llm->is_connected("generation_failed", c_fail)) {
			llm->disconnect("generation_failed", c_fail);
		}
		if (llm->is_connected("generation_cancelled", c_cancel)) {
			llm->disconnect("generation_cancelled", c_cancel);
		}
	}
	llm_session_id = ObjectID();
}

void AIControllerLocalLLMBackend::attach_llm_session(Object *p_session) {
	_disconnect_llm();
	if (!p_session) {
		return;
	}
	llm_session_id = p_session->get_instance_id();
	if (p_session->has_signal("generation_completed")) {
		p_session->connect("generation_completed", callable_mp(this, &AIControllerLocalLLMBackend::_on_generation_completed));
	}
	if (p_session->has_signal("generation_failed")) {
		p_session->connect("generation_failed", callable_mp(this, &AIControllerLocalLLMBackend::_on_generation_failed));
	}
	if (p_session->has_signal("generation_cancelled")) {
		p_session->connect("generation_cancelled", callable_mp(this, &AIControllerLocalLLMBackend::_on_generation_cancelled));
	}
}

void AIControllerLocalLLMBackend::detach_llm_session() {
	_disconnect_llm();
}

void AIControllerLocalLLMBackend::attach_ai_context(Object *p_context) {
	ai_context_id = p_context ? p_context->get_instance_id() : ObjectID();
}

void AIControllerLocalLLMBackend::detach_ai_context() {
	ai_context_id = ObjectID();
}

Dictionary AIControllerLocalLLMBackend::_extract_decision_json(const String &p_text) {
	String trimmed = p_text.strip_edges();
	int start = trimmed.find("{");
	int end = trimmed.rfind("}");
	if (start < 0 || end <= start) {
		return Dictionary();
	}
	String slice = trimmed.substr(start, end - start + 1);
	Ref<JSON> json;
	json.instantiate();
	if (json->parse(slice) != OK) {
		return Dictionary();
	}
	Variant v = json->get_data();
	if (v.get_type() != Variant::DICTIONARY) {
		return Dictionary();
	}
	return Dictionary(v);
}

Dictionary AIControllerLocalLLMBackend::decide_action(AIControllerServer *p_server, int64_t p_peer_id, const Dictionary &p_game_state, const Array &p_actions, const Dictionary &p_force_info) {
	if (!p_server || llm_session_id.is_null() || p_actions.is_empty()) {
		return Dictionary();
	}

	Object *llm = ObjectDB::get_instance(llm_session_id);
	if (!llm || !llm->has_method("chat_async")) {
		return Dictionary();
	}

	// Cancel any in-flight request for this peer before launching a new one.
	cancel_peer_request(p_peer_id);

	PackedStringArray allowed_names;
	if (p_force_info.has("action_names") && p_force_info["action_names"].get_type() == Variant::ARRAY) {
		Array fn = p_force_info["action_names"];
		for (int i = 0; i < fn.size(); i++) {
			allowed_names.push_back(String(fn[i]));
		}
	}

	if (use_gbnf_grammar && llm->has_method("set_grammar")) {
		String gbnf = AIControllerProtocol::actions_to_gbnf(p_actions, allowed_names);
		llm->call("set_grammar", gbnf);
	}

	String user_prompt = "Choose one action and respond ONLY with JSON {\"action\": \"<name>\", \"data\": {...}}.\n";
	if (!p_force_info.is_empty()) {
		String query = p_force_info.get("query", "");
		String state = p_force_info.get("state", "");
		if (!state.is_empty()) {
			user_prompt += "State: " + state + "\n";
		}
		if (!query.is_empty()) {
			user_prompt += "Query: " + query + "\n";
		}
		if (p_force_info.has("last_error") && !String(p_force_info["last_error"]).is_empty()) {
			user_prompt += "Previous attempt failed: " + String(p_force_info["last_error"]) + "\n";
		}
	}
	user_prompt += "Available actions: " + JSON::stringify(p_actions);

	Array messages;
	Object *ctx = ai_context_id.is_null() ? nullptr : ObjectDB::get_instance(ai_context_id);
	if (ctx && ctx->has_method("build_chat_messages")) {
		Variant built = ctx->call("build_chat_messages", user_prompt, p_game_state, Ref<Image>(), 5, memory_namespace);
		if (built.get_type() == Variant::ARRAY) {
			messages = built;
		}
	}
	if (messages.is_empty()) {
		Dictionary sys;
		sys["role"] = "system";
		sys["content"] = "You are an AI game controller. Always reply with valid JSON {\"action\": \"<name>\", \"data\": {...}}.";
		messages.push_back(sys);

		Dictionary usr;
		usr["role"] = "user";
		usr["content"] = user_prompt;
		messages.push_back(usr);
	}

	Variant req_var = llm->call("chat_async", messages);
	int64_t req_id = req_var.get_type() == Variant::INT ? int64_t(req_var) : -1;
	if (req_id > 0) {
		PendingRequest pr;
		pr.server_id = p_server->get_instance_id();
		pr.peer_id = p_peer_id;
		pr.prompt_summary = user_prompt.substr(0, 256);
		pending_requests[req_id] = pr;
		peer_active_request[p_peer_id] = req_id;
	}

	// Async backend: decision will be dispatched when generation_completed fires.
	return Dictionary();
}

void AIControllerLocalLLMBackend::on_context(int64_t p_peer_id, const String &p_message, bool p_silent) {
	(void)p_peer_id;
	Object *ctx = ai_context_id.is_null() ? nullptr : ObjectDB::get_instance(ai_context_id);
	if (ctx && ctx->has_method("add_history_message")) {
		ctx->call("add_history_message", p_silent ? "system" : "user", p_message);
	}
}

void AIControllerLocalLLMBackend::on_action_result(int64_t p_peer_id, const String &p_action_id, bool p_success, const String &p_message) {
	Object *ctx = ai_context_id.is_null() ? nullptr : ObjectDB::get_instance(ai_context_id);
	if (ctx && ctx->has_method("record_turn")) {
		Dictionary meta;
		meta["peer_id"] = p_peer_id;
		meta["action_id"] = p_action_id;
		meta["success"] = p_success;
		ctx->call("record_turn", "action_result:" + p_action_id, p_message, meta, true, memory_namespace);
	}
}

void AIControllerLocalLLMBackend::cancel_peer_request(int64_t p_peer_id) {
	if (!peer_active_request.has(p_peer_id)) {
		return;
	}
	int64_t req_id = peer_active_request[p_peer_id];
	peer_active_request.erase(p_peer_id);
	pending_requests.erase(req_id);

	if (!llm_session_id.is_null()) {
		Object *llm = ObjectDB::get_instance(llm_session_id);
		if (llm && llm->has_method("cancel_generation")) {
			llm->call("cancel_generation");
		}
	}
}

void AIControllerLocalLLMBackend::_on_generation_completed(int64_t p_request_id, const String &p_full_text, const Dictionary &p_stats) {
	(void)p_stats;
	if (!pending_requests.has(p_request_id)) {
		return;
	}
	PendingRequest pr = pending_requests[p_request_id];
	pending_requests.erase(p_request_id);
	if (peer_active_request.has(pr.peer_id) && peer_active_request[pr.peer_id] == p_request_id) {
		peer_active_request.erase(pr.peer_id);
	}

	Dictionary decision = _extract_decision_json(p_full_text);
	String action_name = decision.get("action", "");
	Dictionary action_data = decision.get("data", Dictionary()).get_type() == Variant::DICTIONARY ? Dictionary(decision["data"]) : Dictionary();

	AIControllerServer *srv = Object::cast_to<AIControllerServer>(ObjectDB::get_instance(pr.server_id));
	if (srv && !action_name.is_empty()) {
		(void)srv->dispatch_action(pr.peer_id, action_name, action_data);
	}

	Object *ctx = ai_context_id.is_null() ? nullptr : ObjectDB::get_instance(ai_context_id);
	if (ctx && ctx->has_method("record_turn")) {
		Dictionary meta;
		meta["peer_id"] = pr.peer_id;
		meta["action"] = action_name;
		ctx->call("record_turn", pr.prompt_summary, p_full_text, meta, true, memory_namespace);
	}
}

void AIControllerLocalLLMBackend::_on_generation_failed(int64_t p_request_id, const String &p_error) {
	(void)p_error;
	if (!pending_requests.has(p_request_id)) {
		return;
	}
	PendingRequest pr = pending_requests[p_request_id];
	pending_requests.erase(p_request_id);
	if (peer_active_request.has(pr.peer_id) && peer_active_request[pr.peer_id] == p_request_id) {
		peer_active_request.erase(pr.peer_id);
	}
}

void AIControllerLocalLLMBackend::_on_generation_cancelled(int64_t p_request_id) {
	if (!pending_requests.has(p_request_id)) {
		return;
	}
	PendingRequest pr = pending_requests[p_request_id];
	pending_requests.erase(p_request_id);
	if (peer_active_request.has(pr.peer_id) && peer_active_request[pr.peer_id] == p_request_id) {
		peer_active_request.erase(pr.peer_id);
	}
}

AIControllerLocalLLMBackend::~AIControllerLocalLLMBackend() {
	_disconnect_llm();
}
