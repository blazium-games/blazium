/**************************************************************************/
/*  remote_control_ai_builtins.cpp                                        */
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

#include "remote_control_ai_builtins.h"

#include "remote_control_registry.h"

#include "core/object/callable_mp.h"
#include "scene/main/node.h"
#include "scene/main/scene_tree.h"
#include "scene/main/window.h"

#include "modules/modules_enabled.gen.h"

#ifdef MODULE_AI_CONTEXT_ENABLED
#include "modules/ai_context/ai_memory_store.h"
#include "modules/ai_context/ai_vision_serializer.h"
#endif
#ifdef MODULE_LLAMA_CPP_ENABLED
#include "modules/llama_cpp/llama_cpp.h"
#endif
#ifdef MODULE_SHERPA_ONNX_ENABLED
#include "modules/sherpa_onnx/sherpa_onnx.h"
#endif
#ifdef MODULE_AI_CONTROLLER_ENABLED
#include "modules/ai_controller/ai_controller_client.h"
#include "modules/ai_controller/ai_controller_registry.h"
#endif

static Dictionary _rc_cmd_ai_capabilities(const Dictionary &p_args) {
	(void)p_args;
	Dictionary res;
	res["ok"] = true;
#ifdef MODULE_AI_CONTEXT_ENABLED
	res["ai_context_enabled"] = true;
	res["sqlite3_available"] = AIMemoryStore::is_sqlite3_available();
#else
	res["ai_context_enabled"] = false;
	res["sqlite3_available"] = false;
#endif
#ifdef MODULE_LLAMA_CPP_ENABLED
	LlamaCpp *llama = LlamaCpp::get_singleton();
	res["llama_cpp_enabled"] = true;
	res["llama_cpp_loaded"] = llama && llama->is_library_loaded();
#else
	res["llama_cpp_enabled"] = false;
	res["llama_cpp_loaded"] = false;
#endif
#ifdef MODULE_SHERPA_ONNX_ENABLED
	SherpaOnnx *sherpa = SherpaOnnx::get_singleton();
	res["sherpa_onnx_enabled"] = true;
	res["sherpa_onnx_loaded"] = sherpa && sherpa->is_library_loaded();
#else
	res["sherpa_onnx_enabled"] = false;
	res["sherpa_onnx_loaded"] = false;
#endif
	return res;
}

static Dictionary _rc_cmd_ai_serialize_node(const Dictionary &p_args) {
	Dictionary res;
#ifdef MODULE_AI_CONTEXT_ENABLED
	SceneTree *tree = SceneTree::get_singleton();
	Window *root = tree ? tree->get_root() : nullptr;
	const String path = p_args.get("path", "");
	Node *target = root ? (path.is_empty() ? (Node *)root : root->get_node_or_null(NodePath(path))) : nullptr;
	if (!target) {
		res["ok"] = false;
		res["error"] = "Node not found: " + path;
		return res;
	}
	Ref<AIVisionSerializer> vis;
	vis.instantiate();
	PackedStringArray wl;
	Array wl_arr = p_args.get("property_whitelist", Array());
	for (int i = 0; i < wl_arr.size(); i++) {
		wl.push_back(String(wl_arr[i]));
	}
	Dictionary state = vis->serialize_node_state(target, int(p_args.get("max_depth", 3)), wl);
	res["ok"] = true;
	res["state"] = state;
	if (bool(p_args.get("markdown", true))) {
		res["markdown"] = vis->serialize_dict_to_markdown(state, p_args.get("title", "Node State"));
	}
#else
	(void)p_args;
	res["ok"] = false;
	res["error"] = "ai_context module is not enabled.";
#endif
	return res;
}

static Dictionary _rc_cmd_llama_cpp_status(const Dictionary &p_args) {
	(void)p_args;
	Dictionary res;
#ifdef MODULE_LLAMA_CPP_ENABLED
	LlamaCpp *llama = LlamaCpp::get_singleton();
	res["ok"] = llama != nullptr;
	res["loaded"] = llama && llama->is_library_loaded();
	res["library_path"] = llama ? llama->get_loaded_library_path() : String();
	res["system_info"] = llama ? llama->get_system_info() : String();
	res["devices"] = llama ? llama->get_available_devices() : Array();
	res["last_error"] = llama ? llama->get_last_error() : String("LlamaCpp singleton unavailable.");
#else
	res["ok"] = false;
	res["error"] = "llama_cpp module is not enabled.";
#endif
	return res;
}

static Dictionary _rc_cmd_llama_cpp_validate_model(const Dictionary &p_args) {
	Dictionary res;
#ifdef MODULE_LLAMA_CPP_ENABLED
	LlamaCpp *llama = LlamaCpp::get_singleton();
	const String path = p_args.get("path", "");
	if (!llama || path.is_empty()) {
		res["ok"] = false;
		res["error"] = path.is_empty() ? "path is required." : "LlamaCpp singleton unavailable.";
		return res;
	}
	return llama->validate_model_file(path);
#else
	(void)p_args;
	res["ok"] = false;
	res["error"] = "llama_cpp module is not enabled.";
	return res;
#endif
}

static Dictionary _rc_cmd_sherpa_onnx_status(const Dictionary &p_args) {
	(void)p_args;
	Dictionary res;
#ifdef MODULE_SHERPA_ONNX_ENABLED
	SherpaOnnx *sherpa = SherpaOnnx::get_singleton();
	res["ok"] = sherpa != nullptr;
	res["loaded"] = sherpa && sherpa->is_library_loaded();
	res["version"] = sherpa ? sherpa->get_version() : String();
	res["library_path"] = sherpa ? sherpa->get_loaded_library_path() : String();
	res["last_error"] = sherpa ? sherpa->get_last_error() : String("SherpaOnnx singleton unavailable.");
#else
	res["ok"] = false;
	res["error"] = "sherpa_onnx module is not enabled.";
#endif
	return res;
}

static Dictionary _rc_cmd_sherpa_onnx_validate_runtime(const Dictionary &p_args) {
	Dictionary res;
#ifdef MODULE_SHERPA_ONNX_ENABLED
	SherpaOnnx *sherpa = SherpaOnnx::get_singleton();
	if (!sherpa) {
		res["ok"] = false;
		res["error"] = "SherpaOnnx singleton unavailable.";
		return res;
	}
	return sherpa->validate_runtime(p_args.get("dir", ""));
#else
	(void)p_args;
	res["ok"] = false;
	res["error"] = "sherpa_onnx module is not enabled.";
	return res;
#endif
}

static Dictionary _rc_cmd_ai_controller_status(const Dictionary &p_args) {
	(void)p_args;
#ifdef MODULE_AI_CONTROLLER_ENABLED
	AIControllerRegistry *reg = AIControllerRegistry::get_singleton();
	if (!reg) {
		Dictionary res;
		res["ok"] = false;
		res["error"] = "AIControllerRegistry singleton unavailable.";
		return res;
	}
	Dictionary res = reg->get_status_snapshot();
	res["ok"] = true;
	return res;
#else
	Dictionary res;
	res["ok"] = false;
	res["error"] = "ai_controller module is not enabled.";
	return res;
#endif
}

static Dictionary _rc_cmd_ai_controller_actions(const Dictionary &p_args) {
#ifdef MODULE_AI_CONTROLLER_ENABLED
	AIControllerRegistry *reg = AIControllerRegistry::get_singleton();
	String game_name = p_args.get("game_name", "");
	AIControllerClient *cli = reg
			? (game_name.is_empty() ? Object::cast_to<AIControllerClient>(reg->get_primary_client()) : Object::cast_to<AIControllerClient>(reg->find_client_by_game(game_name)))
			: nullptr;
	Dictionary res;
	res["ok"] = true;
	res["has_client"] = cli != nullptr;
	res["actions"] = cli ? cli->get_registered_action_dicts() : Array();
	return res;
#else
	(void)p_args;
	Dictionary res;
	res["ok"] = false;
	res["error"] = "ai_controller module is not enabled.";
	return res;
#endif
}

static Dictionary _rc_cmd_ai_controller_send_context(const Dictionary &p_args) {
#ifdef MODULE_AI_CONTROLLER_ENABLED
	AIControllerRegistry *reg = AIControllerRegistry::get_singleton();
	String game_name = p_args.get("game_name", "");
	AIControllerClient *cli = reg
			? (game_name.is_empty() ? Object::cast_to<AIControllerClient>(reg->get_primary_client()) : Object::cast_to<AIControllerClient>(reg->find_client_by_game(game_name)))
			: nullptr;
	Dictionary res;
	if (!cli) {
		res["ok"] = false;
		res["error"] = "No active AIControllerClient found.";
		return res;
	}
	cli->send_context(p_args.get("message", ""), bool(p_args.get("silent", false)));
	res["ok"] = true;
	return res;
#else
	(void)p_args;
	Dictionary res;
	res["ok"] = false;
	res["error"] = "ai_controller module is not enabled.";
	return res;
#endif
}

void RemoteControlAIBuiltins::register_commands(RemoteControlRegistry *p_registry) {
	if (!p_registry) {
		return;
	}
	p_registry->register_command("ai_capabilities", callable_mp_static(_rc_cmd_ai_capabilities), "Report ai_context, llama_cpp, and sherpa_onnx capabilities");
	p_registry->register_command("ai_serialize_node", callable_mp_static(_rc_cmd_ai_serialize_node), "Serialize a scene node subtree via AIVisionSerializer");
	p_registry->register_command("llama_cpp_status", callable_mp_static(_rc_cmd_llama_cpp_status), "Report llama.cpp runtime status and devices");
	p_registry->register_command("llama_cpp_validate_model", callable_mp_static(_rc_cmd_llama_cpp_validate_model), "Validate a GGUF model file without loading weights");
	p_registry->register_command("sherpa_onnx_status", callable_mp_static(_rc_cmd_sherpa_onnx_status), "Report SherpaOnnx runtime status and version");
	p_registry->register_command("sherpa_onnx_validate_runtime", callable_mp_static(_rc_cmd_sherpa_onnx_validate_runtime), "Validate a SherpaOnnx runtime directory");
	p_registry->register_command("ai.controller.status", callable_mp_static(_rc_cmd_ai_controller_status), "Report active AIController clients and servers");
	p_registry->register_command("ai.controller.actions", callable_mp_static(_rc_cmd_ai_controller_actions), "List registered actions on an active AIControllerClient");
	p_registry->register_command("ai.controller.send_context", callable_mp_static(_rc_cmd_ai_controller_send_context), "Send a context message through an active AIControllerClient");
}
