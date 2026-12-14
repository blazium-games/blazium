/**************************************************************************/
/*  ai_agent_bridge.h                                                     */
/**************************************************************************/
/*                         This file is part of:                          */
/*                             BLAZIUM ENGINE                             */
/*                          https://blazium.app                           */
/**************************************************************************/

#pragma once

#include "ai_context.h"

#include "core/object/object_id.h"
#include "scene/main/node.h"

// Scene-tree orchestrator that connects AIContext with an LLM session (LlamaCppSession), embeddings
// (LlamaCppEmbeddings), a tokenizer model (LlamaCppModel), ASR (SherpaOnnxASR) and TTS (SherpaOnnxTTS).
// Everything is duck-typed through ClassDB methods and signals, so the bridge compiles without those modules
// and works with GDScript, C#, Luau or GDExtension objects that expose the same surface.
class AIAgentBridge : public Node {
	GDCLASS(AIAgentBridge, Node);

	Ref<AIContext> context;

	ObjectID llm_id;
	ObjectID asr_id;
	ObjectID tts_id;
	ObjectID tokenizer_id;

	bool auto_respond_to_asr = false;
	bool auto_speak_stream = true;

	bool turn_active = false;
	int64_t active_request_id = -1;
	String pending_user_text;
	String pending_assistant_text;
	String sentence_buffer;

	void _disconnect_llm();
	void _disconnect_asr();

	void _on_token(int64_t p_request_id, const String &p_token_text);
	void _on_generation_completed(int64_t p_request_id, const String &p_full_text, const Dictionary &p_stats);
	void _on_generation_failed(int64_t p_request_id, const String &p_error);
	void _on_generation_cancelled(int64_t p_request_id);
	void _on_asr_completed(int64_t p_request_id, const Dictionary &p_result);
	void _on_asr_failed(int64_t p_request_id, const String &p_error);

	void _speak_sentence(const String &p_sentence);
	void _reset_turn();

protected:
	static void _bind_methods();
	void _notification(int p_what);

public:
	static Dictionary take_complete_sentences(const String &p_buffer);

	void set_context(const Ref<AIContext> &p_context);
	Ref<AIContext> get_context() const;

	void attach_llm_session(Object *p_session);
	void detach_llm_session();
	void attach_embeddings(Object *p_embeddings, const String &p_model_id = "");
	void attach_tokenizer_model(Object *p_model);
	void attach_asr(Object *p_asr);
	void detach_asr();
	void attach_tts(Object *p_tts);

	void set_auto_respond_to_asr(bool p_enabled);
	bool get_auto_respond_to_asr() const;
	void set_auto_speak_stream(bool p_enabled);
	bool get_auto_speak_stream() const;

	int64_t submit_user_text(const String &p_text, const Dictionary &p_game_state = Dictionary(), const Ref<Image> &p_frame = Ref<Image>());
	void interrupt();
	bool is_turn_active() const;
	Dictionary get_runtime_capabilities() const;

	AIAgentBridge();
	~AIAgentBridge();
};
