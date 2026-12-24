/**************************************************************************/
/*  justamcp_runtime_commands.cpp                                         */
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

#include "justamcp_play_clock.h"
#include "justamcp_project_registry.h"
#include "justamcp_read_limits.h"
#include "justamcp_runtime.h"

#include "core/config/engine.h"
#include "core/config/project_settings.h"
#include "core/crypto/crypto_core.h"
#include "core/input/input.h"
#include "core/input/input_event.h"
#include "core/io/file_access.h"
#include "core/io/image.h"
#include "core/io/json.h"
#include "core/math/expression.h"
#include "core/object/callable_mp.h"
#include "core/object/message_queue.h"
#include "core/object/script_language.h"
#include "core/os/os.h"
#include "core/os/time.h"
#include "main/performance.h"
#include "scene/gui/base_button.h"
#include "scene/gui/control.h"
#include "scene/main/multiplayer_api.h"
#include "scene/main/scene_tree.h"
#include "scene/main/viewport.h"
#include "scene/main/window.h"
#include "servers/audio/audio_server.h"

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
#ifdef MODULE_ANALYTICS_ENABLED
#include "modules/analytics/analytics.h"
#include "modules/analytics/analytics_queue.h"
#endif

#ifdef TOOLS_ENABLED
#include "tools/justamcp_tool_executor.h"

#include "editor/editor_interface.h"
#include "editor/settings/editor_settings.h"
#endif

Dictionary JustAMCPRuntime::execute_command(const String &p_command, const Dictionary &p_params) {
	if (this != get_singleton()) {
		Dictionary ret;
		ret["ok"] = false;
		ret["type"] = "error";
		ret["message"] = "JustAMCPRuntime command refused on non-singleton instance.";
		return ret;
	}
	if (p_command == "ping") {
		Dictionary ret;
		ret["type"] = "pong";
		ret["timestamp"] = Time::get_singleton()->get_unix_time_from_system();
		return ret;
	} else if (p_command == "ai_capabilities") {
		Dictionary ret;
		ret["ok"] = true;
#ifdef MODULE_AI_CONTEXT_ENABLED
		ret["ai_context_enabled"] = true;
		ret["sqlite3_available"] = AIMemoryStore::is_sqlite3_available();
#else
		ret["ai_context_enabled"] = false;
		ret["sqlite3_available"] = false;
#endif
#ifdef MODULE_LLAMA_CPP_ENABLED
		LlamaCpp *llama = LlamaCpp::get_singleton();
		ret["llama_cpp_enabled"] = true;
		ret["llama_cpp_loaded"] = llama && llama->is_library_loaded();
#else
		ret["llama_cpp_enabled"] = false;
		ret["llama_cpp_loaded"] = false;
#endif
#ifdef MODULE_SHERPA_ONNX_ENABLED
		SherpaOnnx *sherpa = SherpaOnnx::get_singleton();
		ret["sherpa_onnx_enabled"] = true;
		ret["sherpa_onnx_loaded"] = sherpa && sherpa->is_library_loaded();
#else
		ret["sherpa_onnx_enabled"] = false;
		ret["sherpa_onnx_loaded"] = false;
#endif
#ifdef MODULE_AI_CONTROLLER_ENABLED
		ret["ai_controller_enabled"] = true;
#else
		ret["ai_controller_enabled"] = false;
#endif
		return ret;
	} else if (p_command == "ai_controller_status") {
		Dictionary ret;
#ifdef MODULE_AI_CONTROLLER_ENABLED
		AIControllerRegistry *reg = AIControllerRegistry::get_singleton();
		if (reg) {
			ret = reg->get_status_snapshot();
			ret["ok"] = true;
		} else {
			ret["ok"] = false;
			ret["error"] = "AIControllerRegistry singleton unavailable.";
		}
#else
		ret["ok"] = false;
		ret["error"] = "ai_controller module is not enabled.";
#endif
		return ret;
	} else if (p_command == "ai_controller_invoke_action") {
		Dictionary ret;
#ifdef MODULE_AI_CONTROLLER_ENABLED
		AIControllerRegistry *reg = AIControllerRegistry::get_singleton();
		String game_name = p_params.get("game_name", "");
		AIControllerClient *cli = reg
				? (game_name.is_empty() ? Object::cast_to<AIControllerClient>(reg->get_primary_client()) : Object::cast_to<AIControllerClient>(reg->find_client_by_game(game_name)))
				: nullptr;
		if (!cli) {
			ret["ok"] = false;
			ret["error"] = "No active AIControllerClient found.";
			return ret;
		}
		ret = cli->invoke_action_locally(p_params.get("name", ""), p_params.get("data", Dictionary()));
		ret["ok"] = bool(ret.get("success", false));
#else
		ret["ok"] = false;
		ret["error"] = "ai_controller module is not enabled.";
#endif
		return ret;
	} else if (p_command == "ai_serialize_node") {
		Dictionary ret;
#ifdef MODULE_AI_CONTEXT_ENABLED
		SceneTree *tree = SceneTree::get_singleton();
		Window *root = tree ? tree->get_root() : nullptr;
		const String node_path = p_params.get("path", "");
		Node *target = root ? (node_path.is_empty() ? (Node *)root : root->get_node_or_null(NodePath(node_path))) : nullptr;
		if (!target) {
			ret["ok"] = false;
			ret["error"] = "Node not found: " + node_path;
			return ret;
		}
		Ref<AIVisionSerializer> vis;
		vis.instantiate();
		PackedStringArray wl;
		Array wl_arr = p_params.get("property_whitelist", Array());
		for (int i = 0; i < wl_arr.size(); i++) {
			wl.push_back(String(wl_arr[i]));
		}
		Dictionary state = vis->serialize_node_state(target, int(p_params.get("max_depth", 3)), wl);
		ret["ok"] = true;
		ret["state"] = state;
		if (bool(p_params.get("markdown", true))) {
			ret["markdown"] = vis->serialize_dict_to_markdown(state, p_params.get("title", "Game State"));
		}
#else
		ret["ok"] = false;
		ret["error"] = "ai_context module is not enabled.";
#endif
		return ret;
	} else if (p_command == "ai_capture_ascii") {
		Dictionary ret;
#ifdef MODULE_AI_CONTEXT_ENABLED
		SceneTree *tree = SceneTree::get_singleton();
		Window *root = tree ? tree->get_root() : nullptr;
		if (!root) {
			ret["ok"] = false;
			ret["error"] = "SceneTree root unavailable.";
			return ret;
		}
		Ref<AIVisionSerializer> vis;
		vis.instantiate();
		Ref<Image> img = vis->capture_viewport_grayscale(root, 0, 0);
		if (img.is_null() || img->is_empty()) {
			ret["ok"] = false;
			ret["error"] = "Viewport capture returned empty image.";
			return ret;
		}
		ret["ok"] = true;
		ret["ascii"] = vis->image_to_ascii(img, MAX(4, int(p_params.get("cols", 48))), MAX(4, int(p_params.get("rows", 24))));
		if (bool(p_params.get("include_base64", false))) {
			ret["base64_png"] = vis->image_to_base64_png(img);
		}
#else
		ret["ok"] = false;
		ret["error"] = "ai_context module is not enabled.";
#endif
		return ret;
	} else if (p_command == "get_tree") {
		return _cmd_get_tree(p_params);
	} else if (p_command == "get_node") {
		return _cmd_get_node(p_params);
	} else if (p_command == "set_property") {
		return _cmd_set_property(p_params);
	} else if (p_command == "call_method") {
		return _cmd_call_method(p_params);
	} else if (p_command == "get_metrics") {
		return _cmd_get_metrics(p_params);
	} else if (p_command == "capture_screenshot" || p_command == "capture_viewport") {
		return _cmd_capture_screenshot(p_params);
	} else if (p_command == "inject_action") {
		return _cmd_inject_action(p_params);
	} else if (p_command == "inject_key") {
		return _cmd_inject_key(p_params);
	} else if (p_command == "inject_mouse_click") {
		return _cmd_inject_mouse_click(p_params);
	} else if (p_command == "inject_mouse_motion") {
		return _cmd_inject_mouse_motion(p_params);
	} else if (p_command == "watch_signal") {
		return _cmd_watch_signal(p_params);
	} else if (p_command == "unwatch_signal") {
		return _cmd_unwatch_signal(p_params);
	}

	else if (p_command == "inject_drag") {
		return _cmd_inject_drag(p_params);
	} else if (p_command == "inject_scroll") {
		return _cmd_inject_scroll(p_params);
	} else if (p_command == "inject_gesture") {
		return _cmd_inject_gesture(p_params);
	} else if (p_command == "find_nodes") {
		return _cmd_find_nodes(p_params);
	} else if (p_command == "get_node_property") {
		return _cmd_get_node_property(p_params);
	} else if (p_command == "call_node_method") {
		return _cmd_call_node_method(p_params);
	} else if (p_command == "press_button") {
		return _cmd_press_button(p_params);
	} else if (p_command == "wait_for_property") {
		return _cmd_wait_for_property(p_params);
	} else if (p_command == "runtime_info") {
		return _cmd_runtime_info(p_params);
	} else if (p_command == "runtime_get_errors") {
		return _cmd_runtime_get_errors(p_params);
	} else if (p_command == "runtime_capabilities") {
		return _cmd_runtime_capabilities(p_params);
	} else if (p_command == "eval_expression") {
		return _cmd_eval_expression(p_params);
	} else if (p_command == "set_paused") {
		return _cmd_set_paused(p_params);
	} else if (p_command == "quit" || p_command == "runtime_quit") {
		return _cmd_runtime_quit(p_params);
	} else if (p_command == "network_state" || p_command == "get_network_info") {
		return _cmd_get_network_info(p_params);
	} else if (p_command == "audio_state" || p_command == "get_audio_info") {
		return _cmd_get_audio_info(p_params);
	} else if (p_command == "gamepad" || p_command == "inject_gamepad") {
		return _cmd_inject_gamepad(p_params);
	} else if (p_command == "run_custom_command") {
		return _cmd_run_custom_command(p_params);
	} else if (p_command == "get_autoload") {
		return _cmd_get_autoload(p_params);
	} else if (p_command == "find_nodes_by_script") {
		return _cmd_find_nodes_by_script(p_params);
	} else if (p_command == "batch_get_properties") {
		return _cmd_batch_get_properties(p_params);
	} else if (p_command == "find_ui_elements") {
		return _cmd_find_ui_elements(p_params);
	} else if (p_command == "click_button_by_text") {
		return _cmd_click_button_by_text(p_params);
	} else if (p_command == "navigate_to" || p_command == "move_to" || p_command == "move_node") {
		return _cmd_move_node(p_params);
	} else if (p_command == "monitor_properties") {
		return _cmd_monitor_properties(p_params);
	} else if (p_command == "auth_info") {
		return _cmd_auth_info(p_params);
	} else if (p_command == "performance" || p_command == "blazium_performance" || p_command == "get_performance_metrics") {
		return _cmd_get_metrics(p_params);
	} else if (p_command == "tool_call") {
		return _cmd_tool_call(p_params);
	} else if (p_command == "list_tools") {
		return _cmd_list_tools(p_params);
	} else if (p_command == "diagnose" || p_command == "runtime_diagnose") {
		return _cmd_diagnose(p_params);
	} else if (p_command == "get_log_tail" || p_command == "runtime_get_log_tail") {
		return _cmd_get_log_tail(p_params);
	} else if (p_command == "tags_get_on_asset") {
		return _cmd_tags_get_on_asset(p_params);
	} else if (p_command == "tags_list") {
		return _cmd_tags_list(p_params);
	} else if (p_command == "tags_find_assets") {
		return _cmd_tags_find_assets(p_params);
	} else if (p_command == "analytics_watch") {
		return _cmd_analytics_watch(p_params);
	}

	Dictionary clock_result;
	if (justamcp_try_play_clock_command(p_command, p_params, clock_result)) {
		return clock_result;
	}

	Dictionary ret;
	ret["type"] = "error";
	ret["message"] = "Unknown command: " + p_command;
	return ret;
}

Dictionary JustAMCPRuntime::_cmd_runtime_quit(const Dictionary &p_params) {
	if (this != get_singleton()) {
		Dictionary ret;
		ret["ok"] = false;
		ret["status"] = "refused";
		ret["message"] = "Quit refused on non-singleton JustAMCPRuntime instance.";
		return ret;
	}
#ifdef TOOLS_ENABLED
	if (Engine::get_singleton() && Engine::get_singleton()->is_editor_hint()) {
		if (EditorInterface::get_singleton() && EditorInterface::get_singleton()->is_playing_scene()) {
			EditorInterface::get_singleton()->stop_playing_scene();
			Dictionary ret;
			ret["ok"] = true;
			ret["status"] = "stopped_play";
			ret["message"] = "Stopped editor play mode (refused to kill editor process).";
			return ret;
		}
		Dictionary ret;
		ret["ok"] = true;
		ret["status"] = "noop";
		ret["message"] = "No play session to stop; editor process left running.";
		return ret;
	}
#endif
	if (MessageQueue::get_singleton()) {
		MessageQueue::get_singleton()->push_callable(callable_mp(this, &JustAMCPRuntime::_quit_engine));
	}

	Dictionary ret;
	ret["ok"] = true;
	ret["status"] = "quitting";
	return ret;
}

void JustAMCPRuntime::_quit_engine() {
	OS::get_singleton()->kill(OS::get_singleton()->get_process_id());
}

Dictionary JustAMCPRuntime::_cmd_auth_info(const Dictionary &p_params) {
	Dictionary ret;
	ret["proto"] = "blazium/1";
	ret["tier"] = 3;
	ret["danger_enabled"] = true;
	ret["engine"] = "Blazium";
	return ret;
}

Dictionary JustAMCPRuntime::_cmd_get_network_info(const Dictionary &p_params) {
	Dictionary ret;
	ret["type"] = "network_info";

	SceneTree *tree = Object::cast_to<SceneTree>(OS::get_singleton()->get_main_loop());
	if (!tree) {
		ret["error"] = "No SceneTree";
		return ret;
	}

	Ref<MultiplayerAPI> mp = tree->get_multiplayer();
	if (mp.is_valid()) {
		ret["is_active"] = true;
		ret["unique_id"] = mp->get_unique_id();
		ret["is_server"] = mp->is_server();

		Array peers;
		Vector<int> peer_ids = mp->get_peer_ids();
		for (int i = 0; i < peer_ids.size(); i++) {
			peers.push_back(peer_ids[i]);
		}
		ret["peers"] = peers;
	} else {
		ret["is_active"] = false;
	}

	return ret;
}

Dictionary JustAMCPRuntime::_cmd_get_audio_info(const Dictionary &p_params) {
	Dictionary ret;
	ret["type"] = "audio_info";

	AudioServer *as = AudioServer::get_singleton();
	if (!as) {
		ret["type"] = "error";
		ret["message"] = "AudioServer not available";
		return ret;
	}
	Array buses;
	for (int i = 0; i < as->get_bus_count(); i++) {
		Dictionary bus;
		bus["name"] = as->get_bus_name(i);
		bus["volume_db"] = as->get_bus_volume_db(i);
		bus["mute"] = as->is_bus_mute(i);
		bus["bypass_effects"] = as->is_bus_bypassing_effects(i);
		bus["channels"] = as->get_bus_channels(i);
		buses.push_back(bus);
	}
	ret["buses"] = buses;
	return ret;
}

Dictionary JustAMCPRuntime::_cmd_run_custom_command(const Dictionary &p_params) {
	String name = p_params.get("name", "");
	Array args = p_params.get("args", Array());

	if (name.is_empty()) {
		Dictionary ret;
		ret["type"] = "error";
		ret["message"] = "Missing custom command 'name'";
		return ret;
	}

	if (!_custom_commands.has(name)) {
		Dictionary ret;
		ret["type"] = "error";
		ret["message"] = "Custom command not found: " + name;
		return ret;
	}

	Callable c = _custom_commands[name];
	if (!c.is_valid()) {
		_custom_commands.erase(name);
		Dictionary ret;
		ret["type"] = "error";
		ret["message"] = "Custom command callable is no longer valid: " + name;
		return ret;
	}

	Variant result = c.callv(args);

	Dictionary ret;
	ret["type"] = "custom_command_result";
	ret["name"] = name;
	ret["result"] = _serialize_value(result);
	return ret;
}

void JustAMCPRuntime::register_custom_command(const String &p_name, const Callable &p_callable) {
	if (SceneTree *tree = OS::get_singleton() ? Object::cast_to<SceneTree>(OS::get_singleton()->get_main_loop()) : nullptr) {
		_connect_tree_exiting(tree);
	} else if (SceneTree *tree_singleton = SceneTree::get_singleton()) {
		_connect_tree_exiting(tree_singleton);
	}
	_custom_commands[p_name] = p_callable;
}

void JustAMCPRuntime::unregister_custom_command(const String &p_name) {
	_custom_commands.erase(p_name);
}
Dictionary JustAMCPRuntime::_cmd_tool_call(const Dictionary &p_params) {
	String tool_name = p_params.get("name", "");
	Dictionary tool_args = p_params.get("args", Dictionary());

	if (tool_name.is_empty()) {
		Dictionary ret;
		ret["type"] = "error";
		ret["message"] = "Missing tool 'name'";
		return ret;
	}

	if (JustAMCPProjectRegistry::has_tool(tool_name)) {
		return JustAMCPProjectRegistry::call_tool(tool_name, tool_args);
	}

#ifdef TOOLS_ENABLED
	if (executor) {
		return executor->execute_tool(tool_name, tool_args);
	}
#endif
	Dictionary ret;
	ret["type"] = "error";
	ret["message"] = "Unknown project tool: " + tool_name;
	return ret;
}

Dictionary JustAMCPRuntime::_cmd_list_tools(const Dictionary &p_params) {
	Dictionary ret;
	ret["type"] = "tool_list";
#ifdef TOOLS_ENABLED
	if (executor) {
		ret["tools"] = JustAMCPToolExecutor::get_tool_schemas(false, true);
		return ret;
	}
#endif
	ret["tools"] = JustAMCPProjectRegistry::list_tool_schemas();
	return ret;
}
Dictionary JustAMCPRuntime::_cmd_get_log_tail(const Dictionary &p_params) {
	int count = p_params.get("count", 20);
	if (count <= 0) {
		count = 20;
	}
	if (count > 500) {
		count = 500;
	}

	Vector<Dictionary> slots;
	int stored = 0;
	int next = 0;
	{
		MutexLock lock(_error_log_mutex);
		slots = _error_log_slots;
		stored = _error_log_count;
		next = _error_log_next;
	}
	Array tail;
	if (stored > 0 && slots.size() > 0) {
		const int cap = slots.size();
		const int start_slot = stored < cap ? 0 : next;
		const int from = MAX(0, stored - count);
		for (int i = from; i < stored; i++) {
			tail.push_back(slots[(start_slot + i) % cap]);
		}
	}

	Dictionary ret;
	ret["type"] = "log_tail";
	ret["logs"] = tail;
	ret["total_available"] = stored;
	return ret;
}

static Dictionary _runtime_read_asset_index() {
	Dictionary index;
	const String path = "res://.blazium/asset_tags/asset_index.json";
	if (!FileAccess::exists(path)) {
		return index;
	}
	String text;
	int64_t size = 0;
	Dictionary limit_err;
	if (!justamcp_read_utf8_within_limit(path, JUSTAMCP_MAX_SYNC_READ_BYTES, text, size, limit_err)) {
		return index;
	}
	Variant parsed = JSON::parse_string(text);
	if (parsed.get_type() == Variant::DICTIONARY) {
		index = parsed;
	}
	return index;
}

static Dictionary _runtime_read_tag_dictionary() {
	Dictionary tags;
	const String path = "res://.blazium/asset_tags/tags.json";
	if (!FileAccess::exists(path)) {
		return tags;
	}
	String text;
	int64_t size = 0;
	Dictionary limit_err;
	if (!justamcp_read_utf8_within_limit(path, JUSTAMCP_MAX_SYNC_READ_BYTES, text, size, limit_err)) {
		return tags;
	}
	Variant parsed = JSON::parse_string(text);
	if (parsed.get_type() == Variant::DICTIONARY) {
		Dictionary root = parsed;
		if (root.has("tags")) {
			tags = root["tags"];
		}
	}
	return tags;
}

Dictionary JustAMCPRuntime::_cmd_tags_get_on_asset(const Dictionary &p_params) {
	String path = p_params.get("path", "");
	if (!path.begins_with("res://")) {
		path = "res://" + path;
	}
	Dictionary index = _runtime_read_asset_index();
	Dictionary ret;
	ret["type"] = "tags_get_on_asset";
	ret["path"] = path;
	ret["tags"] = index.get(path, Array());
	return ret;
}

Dictionary JustAMCPRuntime::_cmd_tags_list(const Dictionary &p_params) {
	const String parent = p_params.get("parent_tag", "");
	Dictionary tags_dict = _runtime_read_tag_dictionary();
	Array names = tags_dict.keys();
	Array listed;
	for (int i = 0; i < names.size(); i++) {
		const String tag = names[i];
		if (parent.is_empty()) {
			if (!tag.contains(".")) {
				listed.push_back(tag);
			}
		} else if (tag.begins_with(parent + ".")) {
			const String remainder = tag.substr(parent.length() + 1);
			if (!remainder.contains(".")) {
				listed.push_back(tag);
			}
		}
	}
	Dictionary ret;
	ret["type"] = "tags_list";
	ret["tags"] = listed;
	return ret;
}

Dictionary JustAMCPRuntime::_cmd_tags_find_assets(const Dictionary &p_params) {
	const String tag_name = p_params.get("tag_name", "");
	Dictionary index = _runtime_read_asset_index();
	Array paths;
	Array keys = index.keys();
	for (int i = 0; i < keys.size(); i++) {
		const String path = keys[i];
		Array tags = index[path];
		for (int j = 0; j < tags.size(); j++) {
			const String tag = tags[j];
			if (tag == tag_name || tag.begins_with(tag_name + ".")) {
				paths.push_back(path);
				break;
			}
		}
	}
	Dictionary ret;
	ret["type"] = "tags_find_assets";
	ret["tag_name"] = tag_name;
	ret["paths"] = paths;
	return ret;
}

Dictionary JustAMCPRuntime::_cmd_diagnose(const Dictionary &p_params) {
	Dictionary report;
	report["type"] = "diagnostic_report";
	report["timestamp"] = Time::get_singleton()->get_unix_time_from_system();
	report["engine"] = "Blazium Engine (JustAMCP Module)";

	report["metrics"] = _cmd_get_metrics(Dictionary());

	Dictionary log_params;
	log_params["count"] = 10;
	report["recent_logs"] = _cmd_get_log_tail(log_params).get("logs", Array());

	SceneTree *tree = Object::cast_to<SceneTree>(OS::get_singleton()->get_main_loop());
	if (tree) {
		Node *root = tree->get_root();
		Dictionary scene;
		scene["node_count"] = tree->get_node_count();
		if (tree->get_current_scene()) {
			scene["current_scene"] = tree->get_current_scene()->get_scene_file_path();
			scene["root_name"] = tree->get_current_scene()->get_name();
		} else {
			scene["current_scene"] = "None";
			scene["root_name"] = root ? String(root->get_name()) : "null";
		}
		report["scene"] = scene;
	}

	return report;
}

Dictionary JustAMCPRuntime::_cmd_analytics_watch(const Dictionary &p_params) {
	const int since_index = MAX(0, int(p_params.get("since_index", 0)));
	const int limit = CLAMP(int(p_params.get("limit", 100)), 1, 500);
	const String event_filter = String(p_params.get("event_filter", "")).strip_edges().to_lower();

	Array combined;
	String queue_dir;

#ifdef MODULE_ANALYTICS_ENABLED
	if (Analytics::get_singleton()) {
		queue_dir = Analytics::get_singleton()->get_queue_directory();
		const TypedArray<Dictionary> queued = AnalyticsQueue::load(queue_dir);
		for (int i = 0; i < queued.size(); i++) {
			Dictionary ev = queued[i].duplicate(true);
			ev["_source"] = "analytics_queue";
			combined.push_back(ev);
		}
	}
#endif

	// Also inspect any in-memory BlaziumGames plugin node queues in the running SceneTree before flush.
	SceneTree *tree = OS::get_singleton() ? Object::cast_to<SceneTree>(OS::get_singleton()->get_main_loop()) : nullptr;
	if (!tree) {
		tree = SceneTree::get_singleton();
	}
	if (tree) {
		const Vector<Node *> nodes = tree->get_nodes_in_group("blazium_games");
		for (int ni = 0; ni < nodes.size(); ni++) {
			Node *node = nodes[ni];
			if (!node) {
				continue;
			}
			bool valid = false;
			Variant qv = node->get("_event_queue", &valid);
			if (!valid || qv.get_type() != Variant::ARRAY) {
				continue;
			}
			Array q = qv;
			for (int qi = 0; qi < q.size(); qi++) {
				if (q[qi].get_type() != Variant::DICTIONARY) {
					continue;
				}
				Dictionary ev = Dictionary(q[qi]).duplicate(true);
				ev["_source"] = "blazium_games_queue";
				combined.push_back(ev);
			}
		}
	}

	Array out_events;
	int next_index = combined.size();
	for (int i = since_index; i < combined.size() && out_events.size() < limit; i++) {
		if (combined[i].get_type() != Variant::DICTIONARY) {
			continue;
		}
		Dictionary ev = Dictionary(combined[i]);
		const String ev_name = String(ev.get("event", "")).to_lower();
		if (!event_filter.is_empty() && !ev_name.contains(event_filter)) {
			continue;
		}
		ev["index"] = i;
		out_events.push_back(ev);
		next_index = i + 1;
	}

	Dictionary ret;
	ret["ok"] = true;
	ret["type"] = "analytics_watch";
	ret["events"] = out_events;
	ret["count"] = out_events.size();
	ret["total_recorded"] = combined.size();
	ret["since_index"] = since_index;
	ret["next_index"] = next_index;
	ret["queue_dir"] = queue_dir;
	ret["source"] = "runtime_and_queue";
	ret["network_io"] = false;
	return ret;
}
