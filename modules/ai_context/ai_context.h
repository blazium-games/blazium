/**************************************************************************/
/*  ai_context.h                                                          */
/**************************************************************************/
/*                         This file is part of:                          */
/*                             BLAZIUM ENGINE                             */
/*                          https://blazium.app                           */
/**************************************************************************/

#pragma once

#include "ai_interaction_log.h"
#include "ai_memory_store.h"
#include "ai_vision_serializer.h"

#include "core/object/object_id.h"
#include "core/object/ref_counted.h"
#include "core/variant/callable.h"

// Deterministic prompt and chat-message assembler. Under a strict token budget it packs, in priority order:
// system prompt and user input (always kept), game state and screen summary (capped by state_budget_ratio),
// pinned plus retrieved memories (capped by memory_budget_ratio), then as much recent history as still fits.
class AIContext : public RefCounted {
	GDCLASS(AIContext, RefCounted);

	Ref<AIVisionSerializer> vision;
	Ref<AIMemoryStore> memory;
	Ref<AIInteractionLog> log;

	String system_prompt;
	int token_budget = 2048;
	float chars_per_token = 4.0f;
	float state_budget_ratio = 0.30f;
	float memory_budget_ratio = 0.25f;

	ObjectID tokenizer_id;
	Callable tokenizer_callable;

	Array history;
	String history_summary;
	int max_history_turns = 8;
	Callable history_summarizer;

	String last_context;
	int last_token_count = 0;

	int _count_tokens_fallback(const String &p_text) const;
	String _fit_text(const String &p_text, int p_max_tokens) const;

protected:
	static void _bind_methods();

public:
	void set_vision_serializer(const Ref<AIVisionSerializer> &p_vision);
	Ref<AIVisionSerializer> get_vision_serializer() const;
	void set_memory_store(const Ref<AIMemoryStore> &p_memory);
	Ref<AIMemoryStore> get_memory_store() const;
	void set_interaction_log(const Ref<AIInteractionLog> &p_log);
	Ref<AIInteractionLog> get_interaction_log() const;

	void set_system_prompt(const String &p_prompt);
	String get_system_prompt() const;

	void set_token_budget(int p_max_tokens);
	int get_token_budget() const;
	void set_chars_per_token(float p_ratio);
	float get_chars_per_token() const;
	void set_state_budget_ratio(float p_ratio);
	float get_state_budget_ratio() const;
	void set_memory_budget_ratio(float p_ratio);
	float get_memory_budget_ratio() const;

	void set_tokenizer_provider(Object *p_model);
	void set_tokenizer_callable(const Callable &p_fn);
	int count_tokens(const String &p_text) const;

	void add_history_message(const String &p_role, const String &p_content);
	Array get_history() const;
	void clear_history();
	void set_max_history_turns(int p_turns);
	int get_max_history_turns() const;
	void set_history_summarizer(const Callable &p_fn);
	String get_history_summary() const;

	Array build_chat_messages(const String &p_user_input, const Dictionary &p_game_state = Dictionary(), const Ref<Image> &p_frame = Ref<Image>(), int p_memory_top_k = 5, const String &p_namespace_id = "default");
	String build_prompt(const String &p_user_input, const Dictionary &p_game_state = Dictionary(), const Ref<Image> &p_frame = Ref<Image>(), int p_memory_top_k = 5, const String &p_namespace_id = "default");
	void record_turn(const String &p_user_input, const String &p_assistant_reply, const Dictionary &p_metadata = Dictionary(), bool p_store_episode = true, const String &p_namespace_id = "default");

	String get_last_context() const;
	int get_last_token_count() const;

	AIContext();
	~AIContext();
};
