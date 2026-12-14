/**************************************************************************/
/*  justamcp_ai_context_tools.cpp                                         */
/**************************************************************************/
/*                         This file is part of:                          */
/*                             BLAZIUM ENGINE                             */
/*                          https://blazium.app                           */
/**************************************************************************/
/* Copyright (c) 2024-present Blazium Engine contributors.                */
/*                                                                        */
/* Permission is hereby granted, free of charge, to any person obtaining  */
/* a copy of this software and associated documentation files (the        */
/* "Software"), to deal in the Software without restriction, including    */
/* without limitation the rights to use, copy, modify, merge, publish,    */
/* distribute, sublicense, and/or sell copies of the Software, and to     */
/* permit persons to whom the Software is furnished to do so, subject to  */
/* the following conditions:                                              */
/*                                                                        */
/* The above copyright notice and this permission notice shall be         */
/* included in all copies or substantial portions of the Software.        */
/*                                                                        */
/* THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND,        */
/* EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF     */
/* MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. */
/* IN NO EVENT SHALL THE AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY   */
/* CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER IN AN ACTION OF CONTRACT,   */
/* TORT OR OTHERWISE, ARISING FROM, OUT OF OR IN CONNECTION WITH THE      */
/* SOFTWARE OR THE USE OR OTHER DEALINGS IN THE SOFTWARE.                 */
/**************************************************************************/

#ifdef TOOLS_ENABLED

#include "justamcp_ai_context_tools.h"

#include "justamcp_tool_schema_builder.h"

#include "core/config/engine.h"
#include "core/io/image.h"
#include "core/io/resource_loader.h"
#include "core/object/class_db.h"
#include "editor/editor_node.h"
#include "scene/main/node.h"
#include "scene/main/scene_tree.h"
#include "scene/main/viewport.h"
#include "scene/main/window.h"

#ifdef MODULE_AI_CONTEXT_ENABLED
#include "modules/ai_context/ai_context.h"
#endif

void JustAMCPAIContextTools::_bind_methods() {
	ClassDB::bind_method(D_METHOD("provide_tool_schemas", "register_only", "ignore_settings", "include_disabled_tools"), &JustAMCPAIContextTools::provide_tool_schemas, DEFVAL(false), DEFVAL(false), DEFVAL(false));
	ClassDB::bind_method(D_METHOD("execute_tool", "tool_name", "arguments"), &JustAMCPAIContextTools::execute_tool);
}

Dictionary JustAMCPAIContextTools::_make_error(const String &p_message) const {
	Dictionary result;
	result["ok"] = false;
	result["error"] = p_message;
	return result;
}

String JustAMCPAIContextTools::_normalize_tool_name(const String &p_tool_name) const {
	if (p_tool_name.begins_with("blazium_")) {
		return p_tool_name.substr(8);
	}
	return p_tool_name;
}

Array JustAMCPAIContextTools::provide_tool_schemas(bool p_register_only, bool p_ignore_settings, bool p_include_disabled_tools) {
	return get_tool_schemas(p_register_only, p_ignore_settings, p_include_disabled_tools);
}

Array JustAMCPAIContextTools::get_tool_schemas(bool p_register_only, bool p_ignore_settings, bool p_include_disabled_tools) {
	Array tools;
#ifndef MODULE_AI_CONTEXT_ENABLED
	(void)p_register_only;
	(void)p_ignore_settings;
	(void)p_include_disabled_tools;
	return tools;
#else
	const String current_category = "ai_context_tools";
	const bool is_core = false;

	auto add_schema = [&](const String &p_name, const String &p_desc, const Vector<String> &p_props, const Vector<String> &p_req) {
		const String full_name = "blazium_" + p_name;
		if (p_register_only) {
			JustAMCPToolSchemaBuilder::register_tool_settings(current_category, full_name, is_core);
			return;
		}
		bool cat_enabled = true;
		bool tool_enabled = true;
		if (!JustAMCPToolSchemaBuilder::resolve_tool_enabled(current_category, full_name, p_ignore_settings, p_include_disabled_tools, cat_enabled, tool_enabled)) {
			return;
		}
		tools.push_back(JustAMCPToolSchemaBuilder::build_tool_schema(full_name, p_desc, current_category, cat_enabled && tool_enabled, p_props, p_req));
	};

	add_schema("ai_context_capabilities", "Reports available AI runtimes (LlamaCpp, SherpaOnnx, SQLite3) and editor AIMemoryStore status.",
			Vector<String>{}, Vector<String>{});
	add_schema("ai_context_serialize_node", "Serializes a scene node subtree via AIVisionSerializer into a structured Dictionary and optional Markdown.",
			Vector<String>{ "node_path", "string", "max_depth", "integer", "property_whitelist", "array", "markdown", "boolean", "title", "string" }, Vector<String>{});
	add_schema("ai_context_diff_state", "Computes a structural diff (added/changed/removed) between two state dictionaries via AIVisionSerializer.",
			Vector<String>{ "previous", "object", "current", "object" }, Vector<String>{ "previous", "current" });
	add_schema("ai_context_capture_ascii", "Captures the active viewport or an image path to ASCII art and/or base64 PNG via AIVisionSerializer.",
			Vector<String>{ "image_path", "string", "cols", "integer", "rows", "integer", "include_base64", "boolean" }, Vector<String>{});
	add_schema("ai_context_memory_add", "Adds a memory entry to the editor AIMemoryStore.",
			Vector<String>{ "text", "string", "kind", "integer", "tags", "array", "importance", "number", "namespace_id", "string", "pinned", "boolean" }, Vector<String>{ "text" });
	add_schema("ai_context_memory_upsert_fact", "Creates or updates a keyed fact in the editor AIMemoryStore.",
			Vector<String>{ "fact_key", "string", "text", "string", "tags", "array", "importance", "number", "namespace_id", "string", "pinned", "boolean" }, Vector<String>{ "fact_key", "text" });
	add_schema("ai_context_memory_query", "Queries the editor AIMemoryStore with hybrid vector + BM25 + recency + importance ranking.",
			Vector<String>{ "query", "string", "top_k", "integer", "kind_filter", "integer", "required_tags", "array", "namespace_id", "string" }, Vector<String>{ "query" });
	add_schema("ai_context_memory_fts", "Runs SQLite3 FTS5 full-text search on the editor AIMemoryStore.",
			Vector<String>{ "query", "string", "top_k", "integer", "namespace_id", "string" }, Vector<String>{ "query" });
	add_schema("ai_context_memory_save", "Saves the editor AIMemoryStore to disk (File or SQLite3 backend).",
			Vector<String>{ "path", "string", "backend", "integer" }, Vector<String>{ "path" });
	add_schema("ai_context_memory_load", "Loads the editor AIMemoryStore from disk (File or SQLite3 backend).",
			Vector<String>{ "path", "string", "backend", "integer" }, Vector<String>{ "path" });
	add_schema("ai_context_memory_clear", "Clears memories in a namespace (or all namespaces when empty).",
			Vector<String>{ "namespace_id", "string" }, Vector<String>{});
	add_schema("ai_context_build_prompt", "Builds token-budgeted chat messages and a flat prompt preview via AIContext.",
			Vector<String>{ "user_input", "string", "system_prompt", "string", "token_budget", "integer", "game_state", "object", "memory_top_k", "integer", "namespace_id", "string" }, Vector<String>{ "user_input" });

	return tools;
#endif
}

Dictionary JustAMCPAIContextTools::execute_tool(const String &p_tool_name, const Dictionary &p_args) {
#ifndef MODULE_AI_CONTEXT_ENABLED
	(void)p_tool_name;
	(void)p_args;
	return _make_error("ai_context module is not enabled in this build.");
#else
	const String name = _normalize_tool_name(p_tool_name);

	if (name == "ai_context_capabilities") {
		Dictionary result;
		result["ok"] = true;
		result["ai_context_enabled"] = true;
		result["sqlite3_available"] = AIMemoryStore::is_sqlite3_available();
		result["llama_cpp_singleton"] = Engine::get_singleton() && Engine::get_singleton()->has_singleton("LlamaCpp");
		result["sherpa_onnx_singleton"] = Engine::get_singleton() && Engine::get_singleton()->has_singleton("SherpaOnnx");
		result["editor_memory_count"] = shared_memory.is_valid() ? shared_memory->get_count() : 0;
		return result;
	}

	if (name == "ai_context_serialize_node") {
		Node *target = nullptr;
		const String node_path = p_args.get("node_path", "");
		if (EditorNode::get_singleton() && EditorNode::get_singleton()->get_edited_scene()) {
			Node *root = EditorNode::get_singleton()->get_edited_scene();
			target = node_path.is_empty() ? root : root->get_node_or_null(NodePath(node_path));
		}
		if (!target && SceneTree::get_singleton() && SceneTree::get_singleton()->get_root()) {
			Window *root = SceneTree::get_singleton()->get_root();
			target = node_path.is_empty() ? (Node *)root : root->get_node_or_null(NodePath(node_path));
		}
		if (!target) {
			return _make_error(vformat("Node not found: '%s'.", node_path));
		}
		PackedStringArray whitelist;
		Array wl_arr = p_args.get("property_whitelist", Array());
		for (int i = 0; i < wl_arr.size(); i++) {
			whitelist.push_back(String(wl_arr[i]));
		}
		const int max_depth = p_args.get("max_depth", 3);
		Dictionary state = shared_vision->serialize_node_state(target, max_depth, whitelist);
		Dictionary result;
		result["ok"] = true;
		result["state"] = state;
		if (bool(p_args.get("markdown", true))) {
			result["markdown"] = shared_vision->serialize_dict_to_markdown(state, p_args.get("title", "Node State"));
		}
		return result;
	}

	if (name == "ai_context_diff_state") {
		Dictionary prev = p_args.get("previous", Dictionary());
		Dictionary curr = p_args.get("current", Dictionary());
		Dictionary result;
		result["ok"] = true;
		result["diff"] = shared_vision->diff_state(prev, curr);
		return result;
	}

	if (name == "ai_context_capture_ascii") {
		Ref<Image> img;
		const String image_path = p_args.get("image_path", "");
		if (!image_path.is_empty()) {
			img.instantiate();
			Error err = img->load(image_path);
			if (err != OK) {
				return _make_error(vformat("Failed to load image '%s' (err %d).", image_path, (int)err));
			}
		} else if (SceneTree::get_singleton() && SceneTree::get_singleton()->get_root()) {
			img = shared_vision->capture_viewport_grayscale(SceneTree::get_singleton()->get_root(), 0, 0);
		}
		if (img.is_null() || img->is_empty()) {
			return _make_error("No image or viewport texture available to capture.");
		}
		const int cols = MAX(4, int(p_args.get("cols", 48)));
		const int rows = MAX(4, int(p_args.get("rows", 24)));
		Dictionary result;
		result["ok"] = true;
		result["ascii"] = shared_vision->image_to_ascii(img, cols, rows);
		if (bool(p_args.get("include_base64", false))) {
			result["base64_png"] = shared_vision->image_to_base64_png(img);
		}
		return result;
	}

	if (name == "ai_context_memory_add") {
		const String text = p_args.get("text", "");
		if (text.is_empty()) {
			return _make_error("text is required.");
		}
		PackedStringArray tags;
		Array tag_arr = p_args.get("tags", Array());
		for (int i = 0; i < tag_arr.size(); i++) {
			tags.push_back(String(tag_arr[i]));
		}
		int64_t id = shared_memory->add_memory(
				text,
				(AIMemoryStore::MemoryKind) int(p_args.get("kind", AIMemoryStore::MEMORY_KIND_EPISODE)),
				tags,
				float(p_args.get("importance", 0.5f)),
				p_args.get("namespace_id", ""),
				bool(p_args.get("pinned", false)),
				PackedFloat32Array());
		Dictionary result;
		result["ok"] = id >= 0;
		result["id"] = id;
		result["count"] = shared_memory->get_count(p_args.get("namespace_id", ""));
		return result;
	}

	if (name == "ai_context_memory_upsert_fact") {
		const String fact_key = p_args.get("fact_key", "");
		const String text = p_args.get("text", "");
		if (fact_key.is_empty() || text.is_empty()) {
			return _make_error("fact_key and text are required.");
		}
		PackedStringArray tags;
		Array tag_arr = p_args.get("tags", Array());
		for (int i = 0; i < tag_arr.size(); i++) {
			tags.push_back(String(tag_arr[i]));
		}
		int64_t id = shared_memory->upsert_fact(
				fact_key,
				text,
				tags,
				float(p_args.get("importance", 0.8f)),
				p_args.get("namespace_id", ""),
				bool(p_args.get("pinned", false)));
		Dictionary result;
		result["ok"] = id >= 0;
		result["id"] = id;
		return result;
	}

	if (name == "ai_context_memory_query") {
		const String query = p_args.get("query", "");
		PackedStringArray req_tags;
		Array tag_arr = p_args.get("required_tags", Array());
		for (int i = 0; i < tag_arr.size(); i++) {
			req_tags.push_back(String(tag_arr[i]));
		}
		Array hits = shared_memory->query(
				query,
				int(p_args.get("top_k", 5)),
				int(p_args.get("kind_filter", AIMemoryStore::MEMORY_KIND_ANY)),
				req_tags,
				p_args.get("namespace_id", ""));
		Dictionary result;
		result["ok"] = true;
		result["results"] = hits;
		result["count"] = hits.size();
		return result;
	}

	if (name == "ai_context_memory_fts") {
		Array hits = shared_memory->search_text_fts(
				p_args.get("query", ""),
				int(p_args.get("top_k", 5)),
				p_args.get("namespace_id", ""));
		Dictionary result;
		result["ok"] = true;
		result["results"] = hits;
		result["count"] = hits.size();
		return result;
	}

	if (name == "ai_context_memory_save") {
		const String path = p_args.get("path", "");
		if (path.is_empty()) {
			return _make_error("path is required.");
		}
		if (p_args.has("backend")) {
			Error berr = shared_memory->set_storage_backend((AIMemoryStore::StorageBackend) int(p_args["backend"]));
			if (berr != OK) {
				return _make_error(vformat("Failed to set storage backend (err %d): %s", (int)berr, shared_memory->get_last_error()));
			}
		}
		Error err = shared_memory->save(path);
		if (err != OK) {
			return _make_error(vformat("Failed to save memory store (err %d): %s", (int)err, shared_memory->get_last_error()));
		}
		Dictionary result;
		result["ok"] = true;
		result["path"] = path;
		result["count"] = shared_memory->get_count();
		return result;
	}

	if (name == "ai_context_memory_load") {
		const String path = p_args.get("path", "");
		if (path.is_empty()) {
			return _make_error("path is required.");
		}
		if (p_args.has("backend")) {
			Error berr = shared_memory->set_storage_backend((AIMemoryStore::StorageBackend) int(p_args["backend"]));
			if (berr != OK) {
				return _make_error(vformat("Failed to set storage backend (err %d): %s", (int)berr, shared_memory->get_last_error()));
			}
		}
		Error err = shared_memory->load(path);
		if (err != OK) {
			return _make_error(vformat("Failed to load memory store (err %d): %s", (int)err, shared_memory->get_last_error()));
		}
		Dictionary result;
		result["ok"] = true;
		result["path"] = path;
		result["count"] = shared_memory->get_count();
		return result;
	}

	if (name == "ai_context_memory_clear") {
		int removed = shared_memory->clear(p_args.get("namespace_id", ""));
		Dictionary result;
		result["ok"] = true;
		result["removed"] = removed;
		return result;
	}

	if (name == "ai_context_build_prompt") {
		Ref<AIContext> ctx;
		ctx.instantiate();
		ctx->set_vision_serializer(shared_vision);
		ctx->set_memory_store(shared_memory);
		ctx->set_system_prompt(p_args.get("system_prompt", ""));
		ctx->set_token_budget(int(p_args.get("token_budget", 2048)));
		const String user_input = p_args.get("user_input", "");
		Dictionary game_state = p_args.get("game_state", Dictionary());
		int memory_top_k = int(p_args.get("memory_top_k", 5));
		String ns = p_args.get("namespace_id", "");

		Array messages = ctx->build_chat_messages(user_input, game_state, Ref<Image>(), memory_top_k, ns);
		String prompt = ctx->build_prompt(user_input, game_state, Ref<Image>(), memory_top_k, ns);
		Dictionary result;
		result["ok"] = true;
		result["messages"] = messages;
		result["prompt"] = prompt;
		result["token_count"] = ctx->get_last_token_count();
		return result;
	}

	return _make_error("Unknown AIContext tool: " + p_tool_name);
#endif
}

JustAMCPAIContextTools::JustAMCPAIContextTools() {
#ifdef MODULE_AI_CONTEXT_ENABLED
	shared_memory.instantiate();
	shared_vision.instantiate();
#endif
}

JustAMCPAIContextTools::~JustAMCPAIContextTools() {
}

#endif
