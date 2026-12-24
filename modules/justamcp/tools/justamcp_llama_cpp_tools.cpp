/**************************************************************************/
/*  justamcp_llama_cpp_tools.cpp                                          */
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

#include "justamcp_llama_cpp_tools.h"

#include "justamcp_tool_schema_builder.h"

#include "core/object/class_db.h"

#include "modules/modules_enabled.gen.h"

#ifdef MODULE_LLAMA_CPP_ENABLED
#include "modules/llama_cpp/llama_cpp.h"
#include "modules/llama_cpp/llama_cpp_embeddings.h"
#include "modules/llama_cpp/llama_cpp_model.h"
#include "modules/llama_cpp/llama_cpp_session.h"
#endif

void JustAMCPLlamaCppTools::_bind_methods() {
	ClassDB::bind_method(D_METHOD("provide_tool_schemas", "register_only", "ignore_settings", "include_disabled_tools"), &JustAMCPLlamaCppTools::provide_tool_schemas, DEFVAL(false), DEFVAL(false), DEFVAL(false));
	ClassDB::bind_method(D_METHOD("execute_tool", "tool_name", "arguments"), &JustAMCPLlamaCppTools::execute_tool);
}

Dictionary JustAMCPLlamaCppTools::_make_error(const String &p_message) const {
	Dictionary result;
	result["ok"] = false;
	result["error"] = p_message;
	return result;
}

String JustAMCPLlamaCppTools::_normalize_tool_name(const String &p_tool_name) const {
	if (p_tool_name.begins_with("blazium_")) {
		return p_tool_name.substr(8);
	}
	return p_tool_name;
}

Array JustAMCPLlamaCppTools::provide_tool_schemas(bool p_register_only, bool p_ignore_settings, bool p_include_disabled_tools) {
	return get_tool_schemas(p_register_only, p_ignore_settings, p_include_disabled_tools);
}

Array JustAMCPLlamaCppTools::get_tool_schemas(bool p_register_only, bool p_ignore_settings, bool p_include_disabled_tools) {
	Array tools;
#ifndef MODULE_LLAMA_CPP_ENABLED
	(void)p_register_only;
	(void)p_ignore_settings;
	(void)p_include_disabled_tools;
	return tools;
#else
	const String current_category = "llama_cpp_tools";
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

	add_schema("llama_cpp_status", "Returns llama.cpp runtime load state, devices, capabilities, and last error/warnings.",
			Vector<String>{}, Vector<String>{});
	add_schema("llama_cpp_load_runtime", "Loads the llama.cpp native runtime from an optional path or directory.",
			Vector<String>{ "path", "string" }, Vector<String>{});
	add_schema("llama_cpp_unload_runtime", "Unloads the llama.cpp native runtime if no models or sessions are active.",
			Vector<String>{}, Vector<String>{});
	add_schema("llama_cpp_validate_runtime", "Validates a llama.cpp runtime directory without loading it.",
			Vector<String>{ "dir", "string" }, Vector<String>{});
	add_schema("llama_cpp_validate_model", "Validates a GGUF model file (including split shards) without loading weights.",
			Vector<String>{ "path", "string" }, Vector<String>{ "path" });
	add_schema("llama_cpp_tokenize", "Tokenizes text using a GGUF model file.",
			Vector<String>{ "model_path", "string", "text", "string", "add_special", "boolean", "parse_special", "boolean" }, Vector<String>{ "model_path", "text" });
	add_schema("llama_cpp_embed", "Computes an embedding vector for text using a GGUF embedding model.",
			Vector<String>{ "model_path", "string", "text", "string", "normalize", "boolean" }, Vector<String>{ "model_path", "text" });
	add_schema("llama_cpp_chat", "Runs a single synchronous chat completion against a GGUF model.",
			Vector<String>{ "model_path", "string", "messages", "array", "max_tokens", "integer", "n_ctx", "integer" }, Vector<String>{ "model_path", "messages" });

	return tools;
#endif
}

Dictionary JustAMCPLlamaCppTools::execute_tool(const String &p_tool_name, const Dictionary &p_args) {
#ifndef MODULE_LLAMA_CPP_ENABLED
	(void)p_tool_name;
	(void)p_args;
	return _make_error("llama_cpp module is not enabled in this build.");
#else
	LlamaCpp *llama = LlamaCpp::get_singleton();
	if (!llama) {
		return _make_error("LlamaCpp singleton is unavailable.");
	}
	const String name = _normalize_tool_name(p_tool_name);

	if (name == "llama_cpp_status") {
		Dictionary result;
		result["ok"] = true;
		result["loaded"] = llama->is_library_loaded();
		result["library_path"] = llama->get_loaded_library_path();
		result["system_info"] = llama->get_system_info();
		result["supports_gpu_offload"] = llama->supports_gpu_offload();
		result["supports_mmap"] = llama->supports_mmap();
		result["supports_mlock"] = llama->supports_mlock();
		result["max_devices"] = llama->get_max_devices();
		result["devices"] = llama->get_available_devices();
		result["last_error"] = llama->get_last_error();
		result["last_warnings"] = llama->get_last_warnings();
		return result;
	}

	if (name == "llama_cpp_load_runtime") {
		Error err = llama->load_library(p_args.get("path", ""));
		Dictionary result;
		result["ok"] = err == OK;
		result["loaded"] = llama->is_library_loaded();
		result["library_path"] = llama->get_loaded_library_path();
		if (err != OK) {
			result["error"] = llama->get_last_error();
		}
		return result;
	}

	if (name == "llama_cpp_unload_runtime") {
		Error err = llama->unload_library();
		Dictionary result;
		result["ok"] = err == OK;
		result["loaded"] = llama->is_library_loaded();
		if (err != OK) {
			result["error"] = llama->get_last_error();
		}
		return result;
	}

	if (name == "llama_cpp_validate_runtime") {
		return llama->validate_runtime(p_args.get("dir", ""));
	}

	if (name == "llama_cpp_validate_model") {
		const String path = p_args.get("path", "");
		if (path.is_empty()) {
			return _make_error("path is required.");
		}
		return llama->validate_model_file(path);
	}

	if (name == "llama_cpp_tokenize") {
		const String model_path = p_args.get("model_path", "");
		const String text = p_args.get("text", "");
		if (model_path.is_empty()) {
			return _make_error("model_path is required.");
		}
		Ref<LlamaCppModel> model;
		model.instantiate();
		Error err = model->load_from_file(model_path);
		if (err != OK) {
			return _make_error(vformat("Failed to load model '%s': %s", model_path, model->get_last_error()));
		}
		PackedInt32Array tokens = model->tokenize(text, bool(p_args.get("add_special", true)), bool(p_args.get("parse_special", false)));
		model->unload();
		Dictionary result;
		result["ok"] = true;
		result["tokens"] = tokens;
		result["count"] = tokens.size();
		return result;
	}

	if (name == "llama_cpp_embed") {
		const String model_path = p_args.get("model_path", "");
		const String text = p_args.get("text", "");
		if (model_path.is_empty()) {
			return _make_error("model_path is required.");
		}
		Ref<LlamaCppModel> model;
		model.instantiate();
		Error err = model->load_from_file(model_path);
		if (err != OK) {
			return _make_error(vformat("Failed to load model '%s': %s", model_path, model->get_last_error()));
		}
		Ref<LlamaCppEmbeddings> emb;
		emb.instantiate();
		err = emb->attach_model(model);
		if (err != OK) {
			model->unload();
			return _make_error(vformat("Failed to initialize embeddings: %s", emb->get_last_error()));
		}
		PackedFloat32Array vec = emb->embed(text, bool(p_args.get("normalize", true)));
		emb->detach_model();
		model->unload();
		Dictionary result;
		result["ok"] = !vec.is_empty();
		result["dimension"] = vec.size();
		result["embedding"] = vec;
		return result;
	}

	if (name == "llama_cpp_chat") {
		const String model_path = p_args.get("model_path", "");
		Array messages = p_args.get("messages", Array());
		if (model_path.is_empty() || messages.is_empty()) {
			return _make_error("model_path and messages are required.");
		}
		Ref<LlamaCppModel> model;
		model.instantiate();
		Error err = model->load_from_file(model_path);
		if (err != OK) {
			return _make_error(vformat("Failed to load model '%s': %s", model_path, model->get_last_error()));
		}
		LlamaCppSession *session = memnew(LlamaCppSession);
		const int n_ctx = p_args.has("n_ctx") ? int(p_args["n_ctx"]) : 4096;
		if (p_args.has("max_tokens")) {
			session->set_max_tokens(int64_t(p_args["max_tokens"]));
		}
		err = session->attach_model(model, n_ctx);
		if (err != OK) {
			String serr = session->get_last_error();
			memdelete(session);
			model->unload();
			return _make_error(vformat("Failed to initialize session: %s", serr));
		}
		String reply = session->chat(messages);
		String serr = session->get_last_error();
		session->detach_model();
		memdelete(session);
		model->unload();
		Dictionary result;
		result["ok"] = serr.is_empty();
		result["reply"] = reply;
		if (!serr.is_empty()) {
			result["error"] = serr;
		}
		return result;
	}

	return _make_error("Unknown LlamaCpp tool: " + p_tool_name);
#endif
}

JustAMCPLlamaCppTools::JustAMCPLlamaCppTools() {
}

JustAMCPLlamaCppTools::~JustAMCPLlamaCppTools() {
}

#endif
