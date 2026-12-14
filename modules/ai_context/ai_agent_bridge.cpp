/**************************************************************************/
/*  ai_agent_bridge.cpp                                                   */
/**************************************************************************/
/*                         This file is part of:                          */
/*                             BLAZIUM ENGINE                             */
/*                          https://blazium.app                           */
/**************************************************************************/

#include "ai_agent_bridge.h"

#include "core/config/engine.h"
#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "core/object/object.h"

namespace {

bool is_sentence_terminator(char32_t p_c) {
	return p_c == '.' || p_c == '!' || p_c == '?';
}

bool is_space(char32_t p_c) {
	return p_c == ' ' || p_c == '\t' || p_c == '\n' || p_c == '\r';
}

} // namespace

void AIAgentBridge::_bind_methods() {
	ClassDB::bind_static_method("AIAgentBridge", D_METHOD("take_complete_sentences", "buffer"), &AIAgentBridge::take_complete_sentences);

	ClassDB::bind_method(D_METHOD("set_context", "context"), &AIAgentBridge::set_context);
	ClassDB::bind_method(D_METHOD("get_context"), &AIAgentBridge::get_context);

	ClassDB::bind_method(D_METHOD("attach_llm_session", "session"), &AIAgentBridge::attach_llm_session);
	ClassDB::bind_method(D_METHOD("detach_llm_session"), &AIAgentBridge::detach_llm_session);
	ClassDB::bind_method(D_METHOD("attach_embeddings", "embeddings", "model_id"), &AIAgentBridge::attach_embeddings, DEFVAL(""));
	ClassDB::bind_method(D_METHOD("attach_tokenizer_model", "model"), &AIAgentBridge::attach_tokenizer_model);
	ClassDB::bind_method(D_METHOD("attach_asr", "asr"), &AIAgentBridge::attach_asr);
	ClassDB::bind_method(D_METHOD("detach_asr"), &AIAgentBridge::detach_asr);
	ClassDB::bind_method(D_METHOD("attach_tts", "tts"), &AIAgentBridge::attach_tts);

	ClassDB::bind_method(D_METHOD("set_auto_respond_to_asr", "enabled"), &AIAgentBridge::set_auto_respond_to_asr);
	ClassDB::bind_method(D_METHOD("get_auto_respond_to_asr"), &AIAgentBridge::get_auto_respond_to_asr);
	ClassDB::bind_method(D_METHOD("set_auto_speak_stream", "enabled"), &AIAgentBridge::set_auto_speak_stream);
	ClassDB::bind_method(D_METHOD("get_auto_speak_stream"), &AIAgentBridge::get_auto_speak_stream);

	ClassDB::bind_method(D_METHOD("submit_user_text", "text", "game_state", "frame"), &AIAgentBridge::submit_user_text, DEFVAL(Dictionary()), DEFVAL(Ref<Image>()));
	ClassDB::bind_method(D_METHOD("interrupt"), &AIAgentBridge::interrupt);
	ClassDB::bind_method(D_METHOD("is_turn_active"), &AIAgentBridge::is_turn_active);
	ClassDB::bind_method(D_METHOD("get_runtime_capabilities"), &AIAgentBridge::get_runtime_capabilities);

	ADD_SIGNAL(MethodInfo("turn_started", PropertyInfo(Variant::INT, "request_id"), PropertyInfo(Variant::STRING, "user_text")));
	ADD_SIGNAL(MethodInfo("response_token", PropertyInfo(Variant::INT, "request_id"), PropertyInfo(Variant::STRING, "token_text")));
	ADD_SIGNAL(MethodInfo("sentence_dispatched", PropertyInfo(Variant::INT, "request_id"), PropertyInfo(Variant::STRING, "sentence")));
	ADD_SIGNAL(MethodInfo("turn_completed", PropertyInfo(Variant::INT, "request_id"), PropertyInfo(Variant::STRING, "user_text"), PropertyInfo(Variant::STRING, "assistant_text"), PropertyInfo(Variant::DICTIONARY, "stats")));
	ADD_SIGNAL(MethodInfo("turn_failed", PropertyInfo(Variant::INT, "request_id"), PropertyInfo(Variant::STRING, "error")));
	ADD_SIGNAL(MethodInfo("interrupted"));
}

void AIAgentBridge::_notification(int p_what) {
	if (p_what == NOTIFICATION_EXIT_TREE) {
		_disconnect_llm();
		_disconnect_asr();
		interrupt();
	}
}

// Splits every complete sentence out of the buffer. A terminator counts only when followed by whitespace or a
// newline, so "3.14" stays intact while streaming. The remainder is kept for the next token or the final flush.
Dictionary AIAgentBridge::take_complete_sentences(const String &p_buffer) {
	PackedStringArray sentences;
	const int len = p_buffer.length();
	int start = 0;
	for (int i = 0; i < len; i++) {
		const char32_t c = p_buffer[i];
		bool boundary = c == '\n';
		if (!boundary && is_sentence_terminator(c) && i + 1 < len && is_space(p_buffer[i + 1])) {
			boundary = true;
		}
		if (boundary) {
			const String sentence = p_buffer.substr(start, i - start + 1).strip_edges();
			if (!sentence.is_empty()) {
				sentences.push_back(sentence);
			}
			start = i + 1;
		}
	}
	Dictionary out;
	out["sentences"] = sentences;
	out["remainder"] = p_buffer.substr(start).strip_edges(true, false);
	return out;
}

void AIAgentBridge::set_context(const Ref<AIContext> &p_context) {
	context = p_context;
}

Ref<AIContext> AIAgentBridge::get_context() const {
	return context;
}

void AIAgentBridge::_disconnect_llm() {
	Object *llm = ObjectDB::get_instance(llm_id);
	if (!llm) {
		llm_id = ObjectID();
		return;
	}
	const Callable tok = callable_mp(this, &AIAgentBridge::_on_token);
	const Callable done = callable_mp(this, &AIAgentBridge::_on_generation_completed);
	const Callable failed = callable_mp(this, &AIAgentBridge::_on_generation_failed);
	const Callable cancelled = callable_mp(this, &AIAgentBridge::_on_generation_cancelled);
	if (llm->is_connected("token_generated", tok)) {
		llm->disconnect("token_generated", tok);
	}
	if (llm->is_connected("generation_completed", done)) {
		llm->disconnect("generation_completed", done);
	}
	if (llm->is_connected("generation_failed", failed)) {
		llm->disconnect("generation_failed", failed);
	}
	if (llm->is_connected("generation_cancelled", cancelled)) {
		llm->disconnect("generation_cancelled", cancelled);
	}
	llm_id = ObjectID();
}

void AIAgentBridge::_disconnect_asr() {
	Object *asr = ObjectDB::get_instance(asr_id);
	if (!asr) {
		asr_id = ObjectID();
		return;
	}
	const Callable done = callable_mp(this, &AIAgentBridge::_on_asr_completed);
	const Callable failed = callable_mp(this, &AIAgentBridge::_on_asr_failed);
	if (asr->is_connected("transcription_completed", done)) {
		asr->disconnect("transcription_completed", done);
	}
	if (asr->is_connected("transcription_failed", failed)) {
		asr->disconnect("transcription_failed", failed);
	}
	asr_id = ObjectID();
}

void AIAgentBridge::attach_llm_session(Object *p_session) {
	_disconnect_llm();
	if (!p_session) {
		return;
	}
	llm_id = p_session->get_instance_id();
	p_session->connect("token_generated", callable_mp(this, &AIAgentBridge::_on_token));
	p_session->connect("generation_completed", callable_mp(this, &AIAgentBridge::_on_generation_completed));
	p_session->connect("generation_failed", callable_mp(this, &AIAgentBridge::_on_generation_failed));
	p_session->connect("generation_cancelled", callable_mp(this, &AIAgentBridge::_on_generation_cancelled));
}

void AIAgentBridge::detach_llm_session() {
	_disconnect_llm();
}

void AIAgentBridge::attach_embeddings(Object *p_embeddings, const String &p_model_id) {
	ERR_FAIL_COND(context.is_null() || context->get_memory_store().is_null());
	if (p_embeddings) {
		context->get_memory_store()->set_embedding_provider(p_embeddings, p_model_id);
	} else {
		context->get_memory_store()->clear_embedding_provider();
	}
}

void AIAgentBridge::attach_tokenizer_model(Object *p_model) {
	ERR_FAIL_COND(context.is_null());
	tokenizer_id = p_model ? p_model->get_instance_id() : ObjectID();
	context->set_tokenizer_provider(p_model);
}

void AIAgentBridge::attach_asr(Object *p_asr) {
	_disconnect_asr();
	if (!p_asr) {
		return;
	}
	asr_id = p_asr->get_instance_id();
	p_asr->connect("transcription_completed", callable_mp(this, &AIAgentBridge::_on_asr_completed));
	p_asr->connect("transcription_failed", callable_mp(this, &AIAgentBridge::_on_asr_failed));
}

void AIAgentBridge::detach_asr() {
	_disconnect_asr();
}

void AIAgentBridge::attach_tts(Object *p_tts) {
	tts_id = p_tts ? p_tts->get_instance_id() : ObjectID();
}

void AIAgentBridge::set_auto_respond_to_asr(bool p_enabled) {
	auto_respond_to_asr = p_enabled;
}

bool AIAgentBridge::get_auto_respond_to_asr() const {
	return auto_respond_to_asr;
}

void AIAgentBridge::set_auto_speak_stream(bool p_enabled) {
	auto_speak_stream = p_enabled;
}

bool AIAgentBridge::get_auto_speak_stream() const {
	return auto_speak_stream;
}

void AIAgentBridge::_reset_turn() {
	turn_active = false;
	active_request_id = -1;
	pending_user_text = String();
	pending_assistant_text = String();
	sentence_buffer = String();
}

void AIAgentBridge::_speak_sentence(const String &p_sentence) {
	Object *tts = ObjectDB::get_instance(tts_id);
	if (!tts || p_sentence.strip_edges().is_empty() || !tts->has_method("speak_streaming")) {
		return;
	}
	tts->call("speak_streaming", p_sentence);
	emit_signal("sentence_dispatched", active_request_id, p_sentence);
}

int64_t AIAgentBridge::submit_user_text(const String &p_text, const Dictionary &p_game_state, const Ref<Image> &p_frame) {
	ERR_FAIL_COND_V(context.is_null(), -1);
	const String text = p_text.strip_edges();
	if (text.is_empty()) {
		return -1;
	}

	Object *llm = ObjectDB::get_instance(llm_id);
	if (!llm) {
		emit_signal("turn_failed", (int64_t)-1, String("No LLM session is attached."));
		return -1;
	}

	// A new user turn barges in on whatever is still generating or speaking.
	if (turn_active) {
		interrupt();
	}

	Array messages = context->build_chat_messages(text, p_game_state, p_frame);
	pending_user_text = text;

	if (llm->has_method("chat_async")) {
		const int64_t rid = (int64_t)llm->call("chat_async", messages);
		if (rid < 0) {
			_reset_turn();
			emit_signal("turn_failed", (int64_t)-1, String("LLM rejected the chat request."));
			return -1;
		}
		turn_active = true;
		active_request_id = rid;
		emit_signal("turn_started", rid, text);
		return rid;
	}

	if (llm->has_method("chat")) {
		// Synchronous fallback for backends without chat_async. Emits the same completion signals.
		const String reply = String(llm->call("chat", messages));
		context->record_turn(text, reply, Dictionary(), true);
		emit_signal("turn_completed", (int64_t)-1, text, reply, Dictionary());
		return -1;
	}

	emit_signal("turn_failed", (int64_t)-1, String("Attached LLM supports neither chat_async nor chat."));
	return -1;
}

void AIAgentBridge::_on_token(int64_t p_request_id, const String &p_token_text) {
	if (!turn_active || p_request_id != active_request_id) {
		return;
	}
	pending_assistant_text += p_token_text;
	emit_signal("response_token", p_request_id, p_token_text);

	if (!auto_speak_stream) {
		return;
	}
	sentence_buffer += p_token_text;
	Dictionary split = take_complete_sentences(sentence_buffer);
	sentence_buffer = String(split["remainder"]);
	PackedStringArray sentences = split["sentences"];
	for (const String &s : sentences) {
		_speak_sentence(s);
	}
}

void AIAgentBridge::_on_generation_completed(int64_t p_request_id, const String &p_full_text, const Dictionary &p_stats) {
	if (!turn_active || p_request_id != active_request_id) {
		return;
	}
	const String user_text = pending_user_text;
	const String reply = p_full_text.is_empty() ? pending_assistant_text : p_full_text;

	if (auto_speak_stream) {
		_speak_sentence(sentence_buffer.strip_edges());
	}
	_reset_turn();

	if (context.is_valid()) {
		context->record_turn(user_text, reply, p_stats, true);
	}
	emit_signal("turn_completed", p_request_id, user_text, reply, p_stats);
}

void AIAgentBridge::_on_generation_failed(int64_t p_request_id, const String &p_error) {
	if (!turn_active || p_request_id != active_request_id) {
		return;
	}
	_reset_turn();
	emit_signal("turn_failed", p_request_id, p_error);
}

void AIAgentBridge::_on_generation_cancelled(int64_t p_request_id) {
	if (!turn_active || p_request_id != active_request_id) {
		return;
	}
	_reset_turn();
}

void AIAgentBridge::_on_asr_completed(int64_t p_request_id, const Dictionary &p_result) {
	(void)p_request_id;
	if (!auto_respond_to_asr) {
		return;
	}
	const String text = String(p_result.get("text", "")).strip_edges();
	if (!text.is_empty()) {
		submit_user_text(text);
	}
}

void AIAgentBridge::_on_asr_failed(int64_t p_request_id, const String &p_error) {
	(void)p_request_id;
	(void)p_error;
}

void AIAgentBridge::interrupt() {
	Object *llm = ObjectDB::get_instance(llm_id);
	if (llm && llm->has_method("cancel_generation")) {
		llm->call("cancel_generation");
	}
	Object *tts = ObjectDB::get_instance(tts_id);
	if (tts && tts->has_method("cancel_generation")) {
		tts->call("cancel_generation");
	}
	_reset_turn();
	emit_signal("interrupted");
}

bool AIAgentBridge::is_turn_active() const {
	return turn_active;
}

Dictionary AIAgentBridge::get_runtime_capabilities() const {
	Dictionary d;
	Engine *engine = Engine::get_singleton();
	d["llama_cpp_singleton"] = engine->has_singleton("LlamaCpp");
	d["sherpa_onnx_singleton"] = engine->has_singleton("SherpaOnnx");
	d["sqlite3_available"] = AIMemoryStore::is_sqlite3_available();

	Object *llm = ObjectDB::get_instance(llm_id);
	d["llm_attached"] = llm != nullptr;
	d["llm_ready"] = llm && llm->has_method("is_ready") ? (bool)llm->call("is_ready") : false;

	Object *asr = ObjectDB::get_instance(asr_id);
	d["asr_attached"] = asr != nullptr;
	d["asr_ready"] = asr && asr->has_method("is_offline_loaded") ? ((bool)asr->call("is_offline_loaded") || (bool)asr->call("is_online_loaded")) : false;

	Object *tts = ObjectDB::get_instance(tts_id);
	d["tts_attached"] = tts != nullptr;
	d["tts_ready"] = tts && tts->has_method("is_model_loaded") ? (bool)tts->call("is_model_loaded") : false;

	Object *tok = ObjectDB::get_instance(tokenizer_id);
	d["tokenizer_attached"] = tok != nullptr;

	const bool has_memory = context.is_valid() && context->get_memory_store().is_valid();
	d["memory_attached"] = has_memory;
	d["embeddings_attached"] = has_memory && context->get_memory_store()->has_embedding_provider();

	d["turn_active"] = turn_active;
	return d;
}

AIAgentBridge::AIAgentBridge() {
	context.instantiate();
}

AIAgentBridge::~AIAgentBridge() {
}
