/**************************************************************************/
/*  test_ai_context.h                                                     */
/**************************************************************************/
/*                         This file is part of:                          */
/*                             BLAZIUM ENGINE                             */
/*                          https://blazium.app                           */
/**************************************************************************/

#pragma once

#include "core/core_bind.h"
#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "core/io/json.h"
#include "core/object/callable_mp.h"
#include "core/os/os.h"
#include "core/string/ustring.h"
#include "tests/test_macros.h"

#include "modules/ai_context/ai_agent_bridge.h"
#include "modules/ai_context/ai_context.h"
#include "modules/ai_context/ai_interaction_log.h"
#include "modules/ai_context/ai_memory_store.h"
#include "modules/ai_context/ai_vision_serializer.h"

namespace AIContextTestSupport {

inline String test_dir(const String &p_name) {
	String dir = OS::get_singleton()->get_user_data_dir().path_join("ai_context_tests").path_join(p_name);
	DirAccess::make_dir_recursive_absolute(dir);
	return dir;
}

inline Ref<Image> solid_image(int p_w, int p_h, const Color &p_color) {
	Ref<Image> img = Image::create_empty(p_w, p_h, false, Image::FORMAT_RGBA8);
	img->fill(p_color);
	return img;
}

// Constant 4-dimensional embedder used to exercise dimension mismatch handling. Input text is ignored.
inline PackedFloat32Array fixed_embedding_4(const String &p_text) {
	(void)p_text;
	PackedFloat32Array v;
	v.resize(4);
	v.fill(0.0f);
	v.set(0, 1.0f);
	return v;
}

inline String summarize_fn(const String &p_text) {
	return "SUMMARY of " + String::num_int64(p_text.count("\n")) + " lines";
}

inline String redact_fn(const String &p_text) {
	return p_text.replace("secret", "[REDACTED]");
}

inline Dictionary static_state_adapter() {
	Dictionary d;
	d["weather"] = "rain";
	return d;
}

} // namespace AIContextTestSupport

// ---------------------------------------------------------------- Vision

TEST_CASE("[Modules][AIContext] capture_image grayscale and resize") {
	Ref<AIVisionSerializer> vis;
	vis.instantiate();
	Ref<Image> src = AIContextTestSupport::solid_image(32, 16, Color(1, 0, 0, 1));
	Ref<Image> out = vis->capture_image(src, 8, 4, true);
	CHECK(out.is_valid());
	CHECK(out->get_width() == 8);
	CHECK(out->get_height() == 4);
	CHECK(out->get_format() == Image::FORMAT_L8);
}

TEST_CASE("[Modules][AIContext] capture_image ROI crops before resize") {
	Ref<AIVisionSerializer> vis;
	vis.instantiate();
	Ref<Image> src = AIContextTestSupport::solid_image(64, 64, Color(0, 0, 0, 1));
	Ref<Image> out = vis->capture_image(src, 0, 0, true, Rect2i(10, 10, 20, 12));
	CHECK(out.is_valid());
	CHECK(out->get_width() == 20);
	CHECK(out->get_height() == 12);
}

TEST_CASE("[Modules][AIContext] float tensor is normalized L8 data") {
	Ref<AIVisionSerializer> vis;
	vis.instantiate();
	Ref<Image> white = AIContextTestSupport::solid_image(4, 4, Color(1, 1, 1, 1));
	PackedFloat32Array t = vis->image_to_float_tensor(white, true);
	CHECK(t.size() == 16);
	CHECK(t[0] > 0.99f);
	PackedFloat32Array raw = vis->image_to_float_tensor(white, false);
	CHECK(raw[0] > 254.0f);
}

TEST_CASE("[Modules][AIContext] ASCII output has requested dimensions") {
	Ref<AIVisionSerializer> vis;
	vis.instantiate();
	Ref<Image> img = AIContextTestSupport::solid_image(40, 40, Color(1, 1, 1, 1));
	String ascii = vis->image_to_ascii(img, 12, 5);
	PackedStringArray rows = ascii.split("\n");
	CHECK(rows.size() == 5);
	CHECK(rows[0].length() == 12);
	CHECK(rows[0].contains("@"));
}

TEST_CASE("[Modules][AIContext] base64 PNG round-trips through Marshalls") {
	Ref<AIVisionSerializer> vis;
	vis.instantiate();
	Ref<Image> img = AIContextTestSupport::solid_image(6, 6, Color(0, 1, 0, 1));
	String b64 = vis->image_to_base64_png(img);
	CHECK(!b64.is_empty());
	Vector<uint8_t> png = CoreBind::Marshalls::get_singleton()->base64_to_raw(b64);
	Ref<Image> decoded;
	decoded.instantiate();
	CHECK(decoded->load_png_from_buffer(png) == OK);
	CHECK(decoded->get_width() == 6);
	CHECK(decoded->get_height() == 6);
}

TEST_CASE("[Modules][AIContext] frame delta and keyframe gating") {
	Ref<AIVisionSerializer> vis;
	vis.instantiate();
	Ref<Image> black = AIContextTestSupport::solid_image(16, 16, Color(0, 0, 0, 1));
	Ref<Image> white = AIContextTestSupport::solid_image(16, 16, Color(1, 1, 1, 1));
	CHECK(vis->compute_frame_delta(black, black) == 0.0f);
	CHECK(vis->compute_frame_delta(black, white) > 0.95f);

	vis->reset_last_frame();
	CHECK(vis->should_update_frame(black));
	CHECK_FALSE(vis->should_update_frame(black));
	CHECK(vis->should_update_frame(white));
}

TEST_CASE("[Modules][AIContext] recursive state diff reports added changed removed") {
	Ref<AIVisionSerializer> vis;
	vis.instantiate();

	Dictionary prev;
	prev["hp"] = 10;
	prev["gold"] = 5;
	Dictionary prev_pos;
	prev_pos["x"] = 1;
	prev_pos["y"] = 2;
	prev["pos"] = prev_pos;

	Dictionary curr;
	curr["hp"] = 7;
	curr["mana"] = 3;
	Dictionary curr_pos;
	curr_pos["x"] = 4;
	curr_pos["y"] = 2;
	curr["pos"] = curr_pos;

	Dictionary diff = vis->diff_state(prev, curr);
	Dictionary added = diff["added"];
	Dictionary changed = diff["changed"];
	Array removed = diff["removed"];
	CHECK(added.has("mana"));
	CHECK(changed.has("hp"));
	CHECK(changed.has("pos/x"));
	CHECK_FALSE(changed.has("pos/y"));
	CHECK(removed.has("gold"));
}

TEST_CASE("[Modules][AIContext] markdown rendering is deterministic and sorted") {
	Ref<AIVisionSerializer> vis;
	vis.instantiate();
	Dictionary state;
	state["zeta"] = 1;
	state["alpha"] = "first";
	String md = vis->serialize_dict_to_markdown(state, "State");
	CHECK(md.begins_with("## State"));
	CHECK(md.find("alpha") < md.find("zeta"));
	CHECK(md.contains("- **alpha**: first"));
}

TEST_CASE("[Modules][AIContext] state adapters feed the state snapshot") {
	Ref<AIVisionSerializer> vis;
	vis.instantiate();
	CHECK(vis->get_adapter_names().is_empty());
	vis->register_adapter("world", callable_mp_static(&AIContextTestSupport::static_state_adapter));
	CHECK(vis->has_adapter("world"));
	String ctx = vis->build_state_context(Dictionary());
	CHECK(ctx.contains("weather"));
	CHECK(ctx.contains("rain"));
	vis->unregister_adapter("world");
	CHECK_FALSE(vis->has_adapter("world"));
}

// ---------------------------------------------------------------- Memory

TEST_CASE("[Modules][AIContext] memory recall ranks lexical match first") {
	Ref<AIMemoryStore> store;
	store.instantiate();
	store->add_memory("The blacksmith forged a silver sword for the captain");
	store->add_memory("The river flows north past the old mill");
	store->add_memory("Villagers gathered for the harvest festival");

	Array hits = store->query("silver sword", 2);
	CHECK(hits.size() >= 1);
	Dictionary top = hits[0];
	CHECK(String(top["text"]).contains("silver sword"));
}

TEST_CASE("[Modules][AIContext] namespaces isolate memories") {
	Ref<AIMemoryStore> store;
	store.instantiate();
	store->add_memory("Secret ledger location is under the bridge", AIMemoryStore::MEMORY_KIND_FACT, PackedStringArray(), 0.5f, "npc_a");
	CHECK(store->query("ledger location", 5, AIMemoryStore::MEMORY_KIND_ANY, PackedStringArray(), "npc_b").is_empty());
	CHECK(store->query("ledger location", 5, AIMemoryStore::MEMORY_KIND_ANY, PackedStringArray(), "npc_a").size() == 1);
	CHECK(store->get_count("npc_a") == 1);
	CHECK(store->get_count("npc_b") == 0);
}

TEST_CASE("[Modules][AIContext] upsert_fact replaces in place") {
	Ref<AIMemoryStore> store;
	store.instantiate();
	int64_t a = store->upsert_fact("player_name", "Alice");
	int64_t b = store->upsert_fact("player_name", "Alicia");
	CHECK(a == b);
	CHECK(store->get_count() == 1);
	Dictionary e = store->get_entry(a);
	CHECK(String(e["text"]) == "Alicia");
}

TEST_CASE("[Modules][AIContext] dedup threshold reinforces instead of duplicating") {
	Ref<AIMemoryStore> store;
	store.instantiate();
	store->set_dedup_threshold(0.99f);
	int64_t a = store->add_memory("the gate is locked tonight");
	int64_t b = store->add_memory("the gate is locked tonight");
	CHECK(a == b);
	CHECK(store->get_count() == 1);
	store->set_dedup_threshold(0.0f);
}

TEST_CASE("[Modules][AIContext] pinned memories survive eviction") {
	Ref<AIMemoryStore> store;
	store.instantiate();
	int64_t pinned = store->add_memory("core identity fact", AIMemoryStore::MEMORY_KIND_FACT, PackedStringArray(), 0.1f, "default", true);
	for (int i = 0; i < 5; i++) {
		store->add_memory("filler note number " + String::num_int64(i), AIMemoryStore::MEMORY_KIND_EPISODE, PackedStringArray(), 0.9f);
	}
	int removed = store->evict_to_limit(2);
	CHECK(removed == 4);
	CHECK(store->get_count() == 2);
	CHECK(!store->get_entry(pinned).is_empty());
}

TEST_CASE("[Modules][AIContext] query punctuation never breaks retrieval") {
	Ref<AIMemoryStore> store;
	store.instantiate();
	store->add_memory("quoted \"phrase\" with (parens) and AND operators");
	Array hits = store->query("!!! \"phrase\" (parens) AND -operators* ???", 3);
	CHECK(hits.size() == 1);
}

TEST_CASE("[Modules][AIContext] summarize_episodes folds old episodes") {
	Ref<AIMemoryStore> store;
	store.instantiate();
	store->add_memory("episode one happened", AIMemoryStore::MEMORY_KIND_EPISODE);
	store->add_memory("episode two happened", AIMemoryStore::MEMORY_KIND_EPISODE);
	store->add_memory("episode three happened", AIMemoryStore::MEMORY_KIND_EPISODE);
	int64_t summary = store->summarize_episodes(3, callable_mp_static(&AIContextTestSupport::summarize_fn));
	CHECK(summary >= 0);
	CHECK(store->get_count() == 1);
	Dictionary e = store->get_entry(summary);
	CHECK(String(e["text"]).begins_with("SUMMARY"));
}

TEST_CASE("[Modules][AIContext] embedding callable drives dimension and mismatch detection") {
	Ref<AIMemoryStore> store;
	store.instantiate();
	store->add_memory("initial memory written with fallback embedder");
	CHECK(store->get_embedding_dimension() == 128);

	store->set_embedding_callable(callable_mp_static(&AIContextTestSupport::fixed_embedding_4), "test-4d");
	CHECK(store->get_embedding_model_id() == "test-4d");
	CHECK(store->get_embedding_dimension() == 4);
	CHECK(store->has_dimension_mismatch());
	CHECK(store->reindex_embeddings() == 1);
	CHECK_FALSE(store->has_dimension_mismatch());
}

TEST_CASE("[Modules][AIContext] file backend save and load round-trip") {
	const String dir = AIContextTestSupport::test_dir("file_roundtrip");
	const String path = dir.path_join("memory");
	Ref<AIMemoryStore> store;
	store.instantiate();
	store->upsert_fact("home", "The inn is at the crossroads", PackedStringArray({ "place" }), 0.9f, "npc_b", true);
	store->add_memory("A storm rolled in over the hills");
	CHECK(store->save(path) == OK);

	Ref<AIMemoryStore> loaded;
	loaded.instantiate();
	CHECK(loaded->load(path) == OK);
	CHECK(loaded->get_count() == 2);
	CHECK(loaded->get_count("npc_b") == 1);
	Array pinned = loaded->get_pinned("npc_b");
	CHECK(pinned.size() == 1);
	Array hits = loaded->query("storm hills", 1);
	CHECK(hits.size() == 1);
}

TEST_CASE("[Modules][AIContext] JSON export and import preserve records") {
	Ref<AIMemoryStore> a;
	a.instantiate();
	a->upsert_fact("color", "The door is blue", PackedStringArray(), 0.7f, "default");
	a->add_memory("A raven landed on the roof");
	String json = a->export_json();

	Ref<AIMemoryStore> b;
	b.instantiate();
	CHECK(b->import_json(json) == 2);
	CHECK(b->get_count() == 2);
}

TEST_CASE("[Modules][AIContext] SQLite backend round-trip and FTS search") {
	if (!AIMemoryStore::is_sqlite3_available()) {
		WARN_PRINT("SQLite3 not compiled in; skipping AIMemoryStore SQLite test.");
		return;
	}
	const String path = AIContextTestSupport::test_dir("sqlite_roundtrip").path_join("memory.db");
	Ref<AIMemoryStore> store;
	store.instantiate();
	CHECK(store->set_storage_backend(AIMemoryStore::STORAGE_BACKEND_SQLITE3) == OK);
	store->add_memory("the caravan carries silver ingots east");
	store->add_memory("nothing relevant here");
	CHECK(store->save(path) == OK);

	Ref<AIMemoryStore> loaded;
	loaded.instantiate();
	CHECK(loaded->set_storage_backend(AIMemoryStore::STORAGE_BACKEND_SQLITE3) == OK);
	CHECK(loaded->load(path) == OK);
	CHECK(loaded->get_count() == 2);

	Array fts = loaded->search_text_fts("silver!!! (ingots) \"east\"", 3);
	CHECK(fts.size() == 1);
}

// ---------------------------------------------------------------- Context

TEST_CASE("[Modules][AIContext] chat messages keep system and user under tiny budget") {
	Ref<AIContext> ctx;
	ctx.instantiate();
	ctx->set_system_prompt("You are a tavern keeper.");
	ctx->set_token_budget(20);
	ctx->add_history_message("user", "Long old message that should be dropped first when the budget is tight");
	ctx->add_history_message("assistant", "Another long reply that probably will not fit in the remaining budget");

	Array messages = ctx->build_chat_messages("What is on the menu?");
	CHECK(messages.size() >= 2);
	Dictionary first = messages[0];
	Dictionary last = messages[messages.size() - 1];
	CHECK(String(first["role"]) == "system");
	CHECK(String(last["role"]) == "user");
	CHECK(String(last["content"]) == "What is on the menu?");
}

TEST_CASE("[Modules][AIContext] record_turn trims history and stores an episode") {
	Ref<AIContext> ctx;
	ctx.instantiate();
	ctx->set_max_history_turns(2);
	for (int i = 0; i < 4; i++) {
		ctx->record_turn("question " + String::num_int64(i), "answer " + String::num_int64(i));
	}
	Array history = ctx->get_history();
	CHECK(history.size() == 4);
	Dictionary first = history[0];
	CHECK(String(first["content"]) == "question 2");
	CHECK(ctx->get_memory_store()->get_count() == 4);
}

TEST_CASE("[Modules][AIContext] build_prompt renders roles and ends with assistant cue") {
	Ref<AIContext> ctx;
	ctx.instantiate();
	ctx->set_system_prompt("Be brief.");
	String prompt = ctx->build_prompt("hello");
	CHECK(prompt.begins_with("system: Be brief."));
	CHECK(prompt.contains("user: hello"));
	CHECK(prompt.ends_with("assistant: "));
}

TEST_CASE("[Modules][AIContext] history summarizer folds dropped turns") {
	Ref<AIContext> ctx;
	ctx.instantiate();
	ctx->set_max_history_turns(1);
	ctx->set_history_summarizer(callable_mp_static(&AIContextTestSupport::summarize_fn));
	ctx->record_turn("first question", "first answer", Dictionary(), false);
	ctx->record_turn("second question", "second answer", Dictionary(), false);
	CHECK(ctx->get_history_summary().begins_with("SUMMARY"));
}

// ---------------------------------------------------------------- Interaction log

TEST_CASE("[Modules][AIContext] ChatML log writes one JSON record per interaction") {
	const String path = AIContextTestSupport::test_dir("chatml").path_join("log.jsonl");
	(void)DirAccess::remove_absolute(path);
	Ref<AIInteractionLog> log;
	log.instantiate();
	CHECK(log->open(path, AIInteractionLog::LOG_FORMAT_CHATML_JSONL, false) == OK);
	String id = log->log_interaction("sys", "ctx", "hi", "hello there");
	CHECK(!id.is_empty());
	log->close();

	Ref<FileAccess> f = FileAccess::open(path, FileAccess::READ);
	REQUIRE(f.is_valid());
	Dictionary rec = JSON::parse_string(f->get_line());
	f.unref();
	CHECK(String(rec["id"]) == id);
	Array messages = rec["messages"];
	CHECK(messages.size() == 4);
}

TEST_CASE("[Modules][AIContext] preference and feedback records use the redactor") {
	const String path = AIContextTestSupport::test_dir("prefs").path_join("curation.jsonl");
	(void)DirAccess::remove_absolute(path);
	Ref<AIInteractionLog> log;
	log.instantiate();
	log->set_redactor(callable_mp_static(&AIContextTestSupport::redact_fn));
	CHECK(log->open(path, AIInteractionLog::LOG_FORMAT_ALPACA_JSONL, false) == OK);
	String pref_id = log->log_preference("tell a secret", "a fair tale", "leaked secret");
	CHECK(!pref_id.is_empty());
	CHECK(log->log_feedback(pref_id, 5, "", "fine") == OK);
	CHECK(log->get_entries_written() == 2);
	log->close();

	Ref<FileAccess> f = FileAccess::open(path, FileAccess::READ);
	REQUIRE(f.is_valid());
	String first = f->get_line();
	CHECK(first.contains("[REDACTED]"));
	CHECK_FALSE(first.contains("leaked secret"));
}

TEST_CASE("[Modules][AIContext] log rotates when the size limit is reached") {
	const String dir = AIContextTestSupport::test_dir("rotation");
	const String path = dir.path_join("rot.jsonl");
	(void)DirAccess::remove_absolute(path);
	(void)DirAccess::remove_absolute(dir.path_join("rot_001.jsonl"));
	Ref<AIInteractionLog> log;
	log.instantiate();
	log->set_max_file_bytes(200);
	CHECK(log->open(path, AIInteractionLog::LOG_FORMAT_CHATML_JSONL, false) == OK);
	for (int i = 0; i < 6; i++) {
		(void)log->log_interaction("sys", "", "question number " + String::num_int64(i), "a fairly long answer to force rotation");
	}
	log->close();
	CHECK(FileAccess::exists(dir.path_join("rot_001.jsonl")));
}

// ---------------------------------------------------------------- Agent bridge

TEST_CASE("[Modules][AIContext] sentence splitting keeps decimals and remainder") {
	Dictionary r = AIAgentBridge::take_complete_sentences("Hello there. How are you? Fine");
	PackedStringArray sentences = r["sentences"];
	CHECK(sentences.size() == 2);
	CHECK(sentences[0] == "Hello there.");
	CHECK(sentences[1] == "How are you?");
	CHECK(String(r["remainder"]) == "Fine");

	Dictionary d = AIAgentBridge::take_complete_sentences("3.14 is pi. ");
	PackedStringArray s2 = d["sentences"];
	CHECK(s2.size() == 1);
	CHECK(s2[0] == "3.14 is pi.");
}

TEST_CASE("[Modules][AIContext] bridge reports capabilities without attachments") {
	// AIAgentBridge is a Node, so it is not RefCounted and must be freed manually.
	AIAgentBridge *bridge = memnew(AIAgentBridge);
	Dictionary caps = bridge->get_runtime_capabilities();
	CHECK(caps.has("llm_attached"));
	CHECK_FALSE((bool)caps["llm_attached"]);
	CHECK_FALSE((bool)caps["turn_active"]);
	CHECK(bridge->submit_user_text("hello") == -1);
	bridge->interrupt();
	CHECK_FALSE(bridge->is_turn_active());
	memdelete(bridge);
}
