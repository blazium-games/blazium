/**************************************************************************/
/*  justamcp_ai_resource_provider.cpp                                     */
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

#include "justamcp_ai_resource_provider.h"

#include "core/config/engine.h"
#include "core/io/json.h"

#include "modules/modules_enabled.gen.h"

#ifdef MODULE_AI_CONTEXT_ENABLED
#include "modules/ai_context/ai_memory_store.h"
#endif
#ifdef MODULE_LLAMA_CPP_ENABLED
#include "modules/llama_cpp/llama_cpp.h"
#endif
#ifdef MODULE_SHERPA_ONNX_ENABLED
#include "modules/sherpa_onnx/sherpa_onnx.h"
#endif
#ifdef MODULE_AI_CONTROLLER_ENABLED
#include "modules/ai_controller/ai_controller_registry.h"
#endif

static Dictionary _ai_json_contents(const String &p_uri, const Dictionary &p_payload) {
	Dictionary result;
	result["ok"] = true;
	Array contents;
	Dictionary content;
	content["uri"] = p_uri;
	content["mimeType"] = "application/json";
	content["text"] = JSON::stringify(p_payload, "\t");
	contents.push_back(content);
	result["contents"] = contents;
	return result;
}

static Dictionary _ai_json_error(const String &p_uri, const String &p_error) {
	Dictionary result;
	result["ok"] = false;
	result["error_code"] = -32602;
	result["error"] = p_error;
	result["uri"] = p_uri;
	return result;
}

bool JustAMCPAIResourceProvider::can_read(const String &p_canonical_uri) {
	return p_canonical_uri.begins_with("blazium://ai/");
}

Dictionary JustAMCPAIResourceProvider::read(const String &p_uri, const String &p_canonical_uri) {
	if (p_canonical_uri == "blazium://ai/capabilities") {
		Dictionary payload;
#ifdef MODULE_AI_CONTEXT_ENABLED
		payload["ai_context_enabled"] = true;
		payload["sqlite3_available"] = AIMemoryStore::is_sqlite3_available();
#else
		payload["ai_context_enabled"] = false;
		payload["sqlite3_available"] = false;
#endif
#ifdef MODULE_LLAMA_CPP_ENABLED
		LlamaCpp *llama = LlamaCpp::get_singleton();
		payload["llama_cpp_enabled"] = true;
		payload["llama_cpp_loaded"] = llama && llama->is_library_loaded();
#else
		payload["llama_cpp_enabled"] = false;
		payload["llama_cpp_loaded"] = false;
#endif
#ifdef MODULE_SHERPA_ONNX_ENABLED
		SherpaOnnx *sherpa = SherpaOnnx::get_singleton();
		payload["sherpa_onnx_enabled"] = true;
		payload["sherpa_onnx_loaded"] = sherpa && sherpa->is_library_loaded();
#else
		payload["sherpa_onnx_enabled"] = false;
		payload["sherpa_onnx_loaded"] = false;
#endif
#ifdef MODULE_AI_CONTROLLER_ENABLED
		payload["ai_controller_enabled"] = true;
#else
		payload["ai_controller_enabled"] = false;
#endif
		return _ai_json_contents(p_uri, payload);
	}

	if (p_canonical_uri == "blazium://ai/llama_cpp/status") {
#ifdef MODULE_LLAMA_CPP_ENABLED
		LlamaCpp *llama = LlamaCpp::get_singleton();
		if (!llama) {
			return _ai_json_error(p_uri, "LlamaCpp singleton unavailable.");
		}
		Dictionary payload;
		payload["loaded"] = llama->is_library_loaded();
		payload["library_path"] = llama->get_loaded_library_path();
		payload["system_info"] = llama->get_system_info();
		payload["supports_gpu_offload"] = llama->supports_gpu_offload();
		payload["devices"] = llama->get_available_devices();
		payload["last_error"] = llama->get_last_error();
		return _ai_json_contents(p_uri, payload);
#else
		return _ai_json_error(p_uri, "llama_cpp module is not enabled.");
#endif
	}

	if (p_canonical_uri == "blazium://ai/sherpa_onnx/status") {
#ifdef MODULE_SHERPA_ONNX_ENABLED
		SherpaOnnx *sherpa = SherpaOnnx::get_singleton();
		if (!sherpa) {
			return _ai_json_error(p_uri, "SherpaOnnx singleton unavailable.");
		}
		Dictionary payload;
		payload["loaded"] = sherpa->is_library_loaded();
		payload["version"] = sherpa->get_version();
		payload["library_path"] = sherpa->get_loaded_library_path();
		payload["last_error"] = sherpa->get_last_error();
		return _ai_json_contents(p_uri, payload);
#else
		return _ai_json_error(p_uri, "sherpa_onnx module is not enabled.");
#endif
	}

	if (p_canonical_uri == "blazium://ai/controller/state") {
#ifdef MODULE_AI_CONTROLLER_ENABLED
		AIControllerRegistry *reg = AIControllerRegistry::get_singleton();
		if (!reg) {
			return _ai_json_error(p_uri, "AIControllerRegistry singleton unavailable.");
		}
		return _ai_json_contents(p_uri, reg->get_status_snapshot());
#else
		return _ai_json_error(p_uri, "ai_controller module is not enabled.");
#endif
	}

	return _ai_json_error(p_uri, "Unknown AI resource URI: " + p_uri);
}

#endif
