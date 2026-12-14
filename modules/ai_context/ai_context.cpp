/**************************************************************************/
/*  ai_context.cpp                                                        */
/**************************************************************************/
/*                         This file is part of:                          */
/*                             BLAZIUM ENGINE                             */
/*                          https://blazium.app                           */
/**************************************************************************/

#include "ai_context.h"

#include "core/object/class_db.h"
#include "core/object/object.h"

static constexpr int AI_MESSAGE_OVERHEAD_TOKENS = 4;

static String memory_kind_name(int p_kind) {
	switch (p_kind) {
		case AIMemoryStore::MEMORY_KIND_FACT:
			return "fact";
		case AIMemoryStore::MEMORY_KIND_WORKING:
			return "working";
		default:
			return "episode";
	}
}

static Dictionary make_message(const String &p_role, const String &p_content) {
	Dictionary m;
	m["role"] = p_role;
	m["content"] = p_content;
	return m;
}

void AIContext::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_vision_serializer", "vision"), &AIContext::set_vision_serializer);
	ClassDB::bind_method(D_METHOD("get_vision_serializer"), &AIContext::get_vision_serializer);
	ClassDB::bind_method(D_METHOD("set_memory_store", "memory"), &AIContext::set_memory_store);
	ClassDB::bind_method(D_METHOD("get_memory_store"), &AIContext::get_memory_store);
	ClassDB::bind_method(D_METHOD("set_interaction_log", "log"), &AIContext::set_interaction_log);
	ClassDB::bind_method(D_METHOD("get_interaction_log"), &AIContext::get_interaction_log);

	ClassDB::bind_method(D_METHOD("set_system_prompt", "prompt"), &AIContext::set_system_prompt);
	ClassDB::bind_method(D_METHOD("get_system_prompt"), &AIContext::get_system_prompt);

	ClassDB::bind_method(D_METHOD("set_token_budget", "max_tokens"), &AIContext::set_token_budget);
	ClassDB::bind_method(D_METHOD("get_token_budget"), &AIContext::get_token_budget);
	ClassDB::bind_method(D_METHOD("set_chars_per_token", "ratio"), &AIContext::set_chars_per_token);
	ClassDB::bind_method(D_METHOD("get_chars_per_token"), &AIContext::get_chars_per_token);
	ClassDB::bind_method(D_METHOD("set_state_budget_ratio", "ratio"), &AIContext::set_state_budget_ratio);
	ClassDB::bind_method(D_METHOD("get_state_budget_ratio"), &AIContext::get_state_budget_ratio);
	ClassDB::bind_method(D_METHOD("set_memory_budget_ratio", "ratio"), &AIContext::set_memory_budget_ratio);
	ClassDB::bind_method(D_METHOD("get_memory_budget_ratio"), &AIContext::get_memory_budget_ratio);

	ClassDB::bind_method(D_METHOD("set_tokenizer_provider", "model"), &AIContext::set_tokenizer_provider);
	ClassDB::bind_method(D_METHOD("set_tokenizer_callable", "fn"), &AIContext::set_tokenizer_callable);
	ClassDB::bind_method(D_METHOD("count_tokens", "text"), &AIContext::count_tokens);

	ClassDB::bind_method(D_METHOD("add_history_message", "role", "content"), &AIContext::add_history_message);
	ClassDB::bind_method(D_METHOD("get_history"), &AIContext::get_history);
	ClassDB::bind_method(D_METHOD("clear_history"), &AIContext::clear_history);
	ClassDB::bind_method(D_METHOD("set_max_history_turns", "turns"), &AIContext::set_max_history_turns);
	ClassDB::bind_method(D_METHOD("get_max_history_turns"), &AIContext::get_max_history_turns);
	ClassDB::bind_method(D_METHOD("set_history_summarizer", "fn"), &AIContext::set_history_summarizer);
	ClassDB::bind_method(D_METHOD("get_history_summary"), &AIContext::get_history_summary);

	ClassDB::bind_method(D_METHOD("build_chat_messages", "user_input", "game_state", "frame", "memory_top_k", "namespace_id"), &AIContext::build_chat_messages, DEFVAL(Dictionary()), DEFVAL(Ref<Image>()), DEFVAL(5), DEFVAL("default"));
	ClassDB::bind_method(D_METHOD("build_prompt", "user_input", "game_state", "frame", "memory_top_k", "namespace_id"), &AIContext::build_prompt, DEFVAL(Dictionary()), DEFVAL(Ref<Image>()), DEFVAL(5), DEFVAL("default"));
	ClassDB::bind_method(D_METHOD("record_turn", "user_input", "assistant_reply", "metadata", "store_episode", "namespace_id"), &AIContext::record_turn, DEFVAL(Dictionary()), DEFVAL(true), DEFVAL("default"));

	ClassDB::bind_method(D_METHOD("get_last_context"), &AIContext::get_last_context);
	ClassDB::bind_method(D_METHOD("get_last_token_count"), &AIContext::get_last_token_count);
}

void AIContext::set_vision_serializer(const Ref<AIVisionSerializer> &p_vision) {
	vision = p_vision;
}

Ref<AIVisionSerializer> AIContext::get_vision_serializer() const {
	return vision;
}

void AIContext::set_memory_store(const Ref<AIMemoryStore> &p_memory) {
	memory = p_memory;
}

Ref<AIMemoryStore> AIContext::get_memory_store() const {
	return memory;
}

void AIContext::set_interaction_log(const Ref<AIInteractionLog> &p_log) {
	log = p_log;
}

Ref<AIInteractionLog> AIContext::get_interaction_log() const {
	return log;
}

void AIContext::set_system_prompt(const String &p_prompt) {
	system_prompt = p_prompt;
}

String AIContext::get_system_prompt() const {
	return system_prompt;
}

void AIContext::set_token_budget(int p_max_tokens) {
	token_budget = MAX(1, p_max_tokens);
}

int AIContext::get_token_budget() const {
	return token_budget;
}

void AIContext::set_chars_per_token(float p_ratio) {
	chars_per_token = MAX(0.5f, p_ratio);
}

float AIContext::get_chars_per_token() const {
	return chars_per_token;
}

void AIContext::set_state_budget_ratio(float p_ratio) {
	state_budget_ratio = CLAMP(p_ratio, 0.0f, 1.0f);
}

float AIContext::get_state_budget_ratio() const {
	return state_budget_ratio;
}

void AIContext::set_memory_budget_ratio(float p_ratio) {
	memory_budget_ratio = CLAMP(p_ratio, 0.0f, 1.0f);
}

float AIContext::get_memory_budget_ratio() const {
	return memory_budget_ratio;
}

void AIContext::set_tokenizer_provider(Object *p_model) {
	tokenizer_id = p_model ? p_model->get_instance_id() : ObjectID();
}

void AIContext::set_tokenizer_callable(const Callable &p_fn) {
	tokenizer_callable = p_fn;
}

int AIContext::_count_tokens_fallback(const String &p_text) const {
	if (p_text.is_empty()) {
		return 0;
	}
	return (int)Math::ceil((float)p_text.length() / chars_per_token);
}

int AIContext::count_tokens(const String &p_text) const {
	if (p_text.is_empty()) {
		return 0;
	}
	if (tokenizer_id.is_valid()) {
		Object *model = ObjectDB::get_instance(tokenizer_id);
		if (model && model->has_method("tokenize")) {
			Variant r = model->call("tokenize", p_text, false, false);
			switch (r.get_type()) {
				case Variant::PACKED_INT32_ARRAY:
					return ((PackedInt32Array)r).size();
				case Variant::PACKED_INT64_ARRAY:
					return ((PackedInt64Array)r).size();
				case Variant::ARRAY:
					return ((Array)r).size();
				default:
					break;
			}
		}
	}
	if (tokenizer_callable.is_valid()) {
		Variant r = tokenizer_callable.call(p_text);
		if (r.get_type() == Variant::INT || r.get_type() == Variant::FLOAT) {
			return MAX(0, (int)(double)r);
		}
	}
	return _count_tokens_fallback(p_text);
}

// Binary search on code points. Godot strings are UTF-32, so a cut never splits a multi-byte character.
String AIContext::_fit_text(const String &p_text, int p_max_tokens) const {
	if (p_max_tokens <= 0) {
		return String();
	}
	if (count_tokens(p_text) <= p_max_tokens) {
		return p_text;
	}
	int lo = 0;
	int hi = p_text.length();
	while (lo < hi) {
		const int mid = (lo + hi + 1) / 2;
		if (count_tokens(p_text.substr(0, mid)) <= p_max_tokens) {
			lo = mid;
		} else {
			hi = mid - 1;
		}
	}
	return p_text.substr(0, lo).strip_edges(false, true);
}

void AIContext::add_history_message(const String &p_role, const String &p_content) {
	history.push_back(make_message(p_role, p_content));
}

Array AIContext::get_history() const {
	return history.duplicate();
}

void AIContext::clear_history() {
	history.clear();
	history_summary = String();
}

void AIContext::set_max_history_turns(int p_turns) {
	max_history_turns = MAX(0, p_turns);
}

int AIContext::get_max_history_turns() const {
	return max_history_turns;
}

void AIContext::set_history_summarizer(const Callable &p_fn) {
	history_summarizer = p_fn;
}

String AIContext::get_history_summary() const {
	return history_summary;
}

Array AIContext::build_chat_messages(const String &p_user_input, const Dictionary &p_game_state, const Ref<Image> &p_frame, int p_memory_top_k, const String &p_namespace_id) {
	// 1. Guaranteed: system prompt and user input.
	const String user = p_user_input;
	int used = count_tokens(system_prompt) + count_tokens(user);

	// 2. Game state and screen summary, capped by state_budget_ratio.
	String state_block;
	if (vision.is_valid()) {
		const bool has_state = !p_game_state.is_empty() || !vision->get_adapter_names().is_empty();
		String screen;
		if (p_frame.is_valid() && !p_frame->is_empty()) {
			screen = vision->image_to_ascii(p_frame, 32, 16);
		}
		if (has_state) {
			state_block = vision->build_state_context(p_game_state);
		}
		if (!screen.is_empty()) {
			state_block += "\nScreen (ASCII luminance, 32x16):\n" + screen + "\n";
		}
	}
	state_block = _fit_text(state_block.strip_edges(), (int)(token_budget * state_budget_ratio));
	used += count_tokens(state_block);

	// 3. Pinned and retrieved memories, one whole line at a time, capped by memory_budget_ratio.
	String memory_block;
	if (memory.is_valid()) {
		const int memory_budget = (int)(token_budget * memory_budget_ratio);
		Array sources = memory->get_pinned(p_namespace_id);
		if (p_memory_top_k > 0) {
			sources.append_array(memory->query(user, p_memory_top_k, AIMemoryStore::MEMORY_KIND_ANY, PackedStringArray(), p_namespace_id));
		}
		PackedInt64Array seen;
		for (int i = 0; i < sources.size(); i++) {
			Dictionary d = sources[i];
			const int64_t id = (int64_t)(double)d.get("id", 0);
			if (seen.has(id)) {
				continue;
			}
			seen.push_back(id);
			const String line = "- [" + memory_kind_name((int)(double)d.get("kind", 1)) + "] " + String(d.get("text", "")).replace("\n", " ") + "\n";
			if (count_tokens(memory_block + line) > memory_budget) {
				break;
			}
			memory_block += line;
		}
	}
	memory_block = memory_block.strip_edges();
	used += count_tokens(memory_block);

	// 4. Rolling history: summary first, then newest turns that still fit.
	int remaining = token_budget - used;
	String summary_block;
	if (!history_summary.is_empty() && remaining > 0) {
		summary_block = _fit_text("Earlier conversation summary:\n" + history_summary, remaining / 3);
		remaining -= count_tokens(summary_block);
	}

	Array selected;
	for (int i = history.size() - 1; i >= 0; i--) {
		Dictionary m = history[i];
		const int cost = count_tokens(String(m.get("content", ""))) + AI_MESSAGE_OVERHEAD_TOKENS;
		if (cost > remaining) {
			break;
		}
		remaining -= cost;
		selected.push_front(m);
	}

	// One merged system message keeps compatibility with chat templates that reject multiple or late system turns.
	String system_content = system_prompt.strip_edges();
	const String state_part = state_block.is_empty() ? String() : "Game state:\n" + state_block;
	const String memory_part = memory_block.is_empty() ? String() : "Relevant memories:\n" + memory_block;
	const String parts[] = { summary_block, state_part, memory_part };
	for (const String &part : parts) {
		if (!part.is_empty()) {
			system_content += (system_content.is_empty() ? String() : String("\n\n")) + part;
		}
	}

	Array messages;
	if (!system_content.is_empty()) {
		messages.push_back(make_message("system", system_content));
	}
	int history_tokens = 0;
	for (int i = 0; i < selected.size(); i++) {
		messages.push_back(selected[i]);
		history_tokens += count_tokens(String(((Dictionary)selected[i]).get("content", ""))) + AI_MESSAGE_OVERHEAD_TOKENS;
	}
	messages.push_back(make_message("user", user));

	last_context = state_block + (memory_block.is_empty() ? String() : "\n" + memory_block);
	last_token_count = used + history_tokens;
	return messages;
}

String AIContext::build_prompt(const String &p_user_input, const Dictionary &p_game_state, const Ref<Image> &p_frame, int p_memory_top_k, const String &p_namespace_id) {
	Array messages = build_chat_messages(p_user_input, p_game_state, p_frame, p_memory_top_k, p_namespace_id);
	String out;
	for (int i = 0; i < messages.size(); i++) {
		Dictionary m = messages[i];
		out += String(m.get("role", "user")) + ": " + String(m.get("content", "")) + "\n";
	}
	out += "assistant: ";
	return out;
}

void AIContext::record_turn(const String &p_user_input, const String &p_assistant_reply, const Dictionary &p_metadata, bool p_store_episode, const String &p_namespace_id) {
	if (!p_user_input.is_empty()) {
		add_history_message("user", p_user_input);
	}
	add_history_message("assistant", p_assistant_reply);

	// Trim the oldest messages. Dropped text is folded into the summary when a summarizer is set.
	String dropped;
	const int max_messages = max_history_turns * 2;
	while (history.size() > max_messages) {
		Dictionary oldest = history.pop_front();
		dropped += String(oldest.get("role", "user")) + ": " + String(oldest.get("content", "")) + "\n";
	}
	if (!dropped.is_empty() && history_summarizer.is_valid()) {
		String input = history_summary.is_empty() ? String() : "Previous summary:\n" + history_summary + "\n";
		input += "Messages to fold in:\n" + dropped;
		Variant r = history_summarizer.call(input);
		if (r.get_type() == Variant::STRING) {
			history_summary = r;
		}
	}

	if (log.is_valid() && log->is_open()) {
		(void)log->log_interaction(system_prompt, last_context, p_user_input, p_assistant_reply, p_metadata);
	}

	if (p_store_episode && memory.is_valid() && !p_user_input.is_empty()) {
		memory->add_memory("User: " + p_user_input + "\nAssistant: " + p_assistant_reply, AIMemoryStore::MEMORY_KIND_EPISODE, PackedStringArray({ "turn" }), 0.4f, p_namespace_id);
	}
}

String AIContext::get_last_context() const {
	return last_context;
}

int AIContext::get_last_token_count() const {
	return last_token_count;
}

AIContext::AIContext() {
	vision.instantiate();
	memory.instantiate();
}

AIContext::~AIContext() {
}
