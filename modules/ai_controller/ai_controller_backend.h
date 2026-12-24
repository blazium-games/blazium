/**************************************************************************/
/*  ai_controller_backend.h                                               */
/**************************************************************************/
/*                         This file is part of:                          */
/*                             BLAZIUM ENGINE                             */
/*                          https://blazium.app                           */
/**************************************************************************/

#pragma once

#include "core/object/gdvirtual.gen.h"
#include "core/object/ref_counted.h"
#include "core/variant/array.h"
#include "core/variant/callable.h"
#include "core/variant/dictionary.h"

class AIControllerServer;

// Base decision backend for AIControllerServer.
// Subclass in GDScript/C#/Luau via GDVIRTUAL overrides or attach a decision Callable.
// Synchronous backends return {"action": "<name>", "data": {...}} directly;
// asynchronous backends return an empty Dictionary and call server->dispatch_action(...) later.
class AIControllerBackend : public RefCounted {
	GDCLASS(AIControllerBackend, RefCounted);

	Callable decide_callable;
	Callable context_callable;
	Callable result_callable;

protected:
	static void _bind_methods();

	GDVIRTUAL4R(Dictionary, _decide_action, int64_t, Dictionary, Array, Dictionary);
	GDVIRTUAL3(_on_context, int64_t, String, bool);
	GDVIRTUAL4(_on_action_result, int64_t, String, bool, String);
	GDVIRTUAL2(_on_speech_state, int64_t, bool);
	GDVIRTUAL1(_cancel_peer_request, int64_t);

public:
	void set_decide_callable(const Callable &p_callable) { decide_callable = p_callable; }
	void set_context_callable(const Callable &p_callable) { context_callable = p_callable; }
	void set_result_callable(const Callable &p_callable) { result_callable = p_callable; }

	virtual Dictionary decide_action(AIControllerServer *p_server, int64_t p_peer_id, const Dictionary &p_game_state, const Array &p_actions, const Dictionary &p_force_info);
	virtual void on_context(int64_t p_peer_id, const String &p_message, bool p_silent);
	virtual void on_action_result(int64_t p_peer_id, const String &p_action_id, bool p_success, const String &p_message);
	virtual void on_speech_state(int64_t p_peer_id, bool p_active);
	virtual void cancel_peer_request(int64_t p_peer_id);

	AIControllerBackend() = default;
	virtual ~AIControllerBackend() = default;
};
