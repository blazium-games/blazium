/**************************************************************************/
/*  ai_controller_local_llm_backend.h                                     */
/**************************************************************************/
/*                         This file is part of:                          */
/*                             BLAZIUM ENGINE                             */
/*                          https://blazium.app                           */
/**************************************************************************/

#pragma once

#include "ai_controller_backend.h"

#include "core/object/object_id.h"
#include "core/templates/hash_map.h"

// Server-side decision backend powered by LlamaCppSession + AIContext (duck-typed via ClassDB
// so modules/ai_controller compiles even when llama_cpp or ai_context are disabled).
// Uses JSON-Schema-to-GBNF grammar constraining with graceful JSON extraction fallback.
class AIControllerLocalLLMBackend : public AIControllerBackend {
	GDCLASS(AIControllerLocalLLMBackend, AIControllerBackend);

	struct PendingRequest {
		ObjectID server_id;
		int64_t peer_id = 0;
		String prompt_summary;
	};

	ObjectID llm_session_id;
	ObjectID ai_context_id;
	bool use_gbnf_grammar = true;
	String memory_namespace = "ai_controller";

	HashMap<int64_t, PendingRequest> pending_requests; // request_id -> PendingRequest
	HashMap<int64_t, int64_t> peer_active_request; // peer_id -> request_id

	void _disconnect_llm();
	void _on_generation_completed(int64_t p_request_id, const String &p_full_text, const Dictionary &p_stats);
	void _on_generation_failed(int64_t p_request_id, const String &p_error);
	void _on_generation_cancelled(int64_t p_request_id);

	static Dictionary _extract_decision_json(const String &p_text);

protected:
	static void _bind_methods();

public:
	void attach_llm_session(Object *p_session);
	void detach_llm_session();
	void attach_ai_context(Object *p_context);
	void detach_ai_context();

	void set_use_gbnf_grammar(bool p_enabled) { use_gbnf_grammar = p_enabled; }
	bool get_use_gbnf_grammar() const { return use_gbnf_grammar; }

	void set_memory_namespace(const String &p_ns) { memory_namespace = p_ns; }
	String get_memory_namespace() const { return memory_namespace; }

	virtual Dictionary decide_action(AIControllerServer *p_server, int64_t p_peer_id, const Dictionary &p_game_state, const Array &p_actions, const Dictionary &p_force_info) override;
	virtual void on_context(int64_t p_peer_id, const String &p_message, bool p_silent) override;
	virtual void on_action_result(int64_t p_peer_id, const String &p_action_id, bool p_success, const String &p_message) override;
	virtual void cancel_peer_request(int64_t p_peer_id) override;

	AIControllerLocalLLMBackend() = default;
	~AIControllerLocalLLMBackend();
};
