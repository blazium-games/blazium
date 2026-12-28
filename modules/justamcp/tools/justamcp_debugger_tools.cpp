/**************************************************************************/
/*  justamcp_debugger_tools.cpp                                           */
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

#include "justamcp_debugger_tools.h"

#include "../justamcp_editor_plugin.h"
#include "../justamcp_server.h"
#include "../justamcp_tool_context.h"
#include "justamcp_agent_helpers.h"
#include "justamcp_agent_policy.h"
#include "justamcp_error_taxonomy.h"

#include "core/io/json.h"
#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "core/os/os.h"
#include "core/os/thread.h"
#include "editor/debugger/editor_debugger_node.h"
#include "editor/debugger/script_editor_debugger.h"
#include "editor/editor_interface.h"
#include "editor/editor_node.h"
#include "editor/run/editor_run_bar.h"
#include "servers/display/display_server.h"

Ref<JustAMCPDebuggerBridge> JustAMCPDebuggerBridge::shared_bridge;
bool JustAMCPDebuggerBridge::shared_registered = false;
static ObjectID shared_debugger_node_id;

void JustAMCPDebuggerBridge::_bind_methods() {
	ClassDB::bind_method(D_METHOD("_on_session_started", "id"), &JustAMCPDebuggerBridge::_on_session_started);
	ClassDB::bind_method(D_METHOD("_on_session_stopped", "id"), &JustAMCPDebuggerBridge::_on_session_stopped);
	ClassDB::bind_method(D_METHOD("_on_session_breaked", "can_debug", "id"), &JustAMCPDebuggerBridge::_on_session_breaked);
	ClassDB::bind_method(D_METHOD("_on_session_continued", "id"), &JustAMCPDebuggerBridge::_on_session_continued);
}

void JustAMCPDebuggerBridge::_on_session_started(int p_id) {
	SessionRecord &rec = session_records[p_id];
	rec.id = p_id;
	rec.active = true;
	rec.breaked = false;
}

void JustAMCPDebuggerBridge::_on_session_stopped(int p_id) {
	SessionRecord &rec = session_records[p_id];
	rec.id = p_id;
	rec.active = false;
	rec.breaked = false;
}

void JustAMCPDebuggerBridge::_on_session_breaked(bool p_can_debug, int p_id) {
	SessionRecord &rec = session_records[p_id];
	rec.id = p_id;
	rec.active = true;
	rec.breaked = true;
	rec.can_debug = p_can_debug;
}

void JustAMCPDebuggerBridge::_on_session_continued(int p_id) {
	SessionRecord &rec = session_records[p_id];
	rec.id = p_id;
	rec.breaked = false;
}

void JustAMCPDebuggerBridge::setup_session(int p_idx) {
	Ref<EditorDebuggerSession> session = get_session(p_idx);
	if (session.is_null()) {
		return;
	}
	SessionRecord &rec = session_records[p_idx];
	rec.id = p_idx;
	rec.active = session->is_active();
	rec.breaked = session->is_breaked();
	rec.can_debug = session->is_debuggable();

	if (!session->is_connected("started", callable_mp(this, &JustAMCPDebuggerBridge::_on_session_started))) {
		session->connect("started", callable_mp(this, &JustAMCPDebuggerBridge::_on_session_started).bind(p_idx));
	}
	if (!session->is_connected("stopped", callable_mp(this, &JustAMCPDebuggerBridge::_on_session_stopped))) {
		session->connect("stopped", callable_mp(this, &JustAMCPDebuggerBridge::_on_session_stopped).bind(p_idx));
	}
	if (!session->is_connected("breaked", callable_mp(this, &JustAMCPDebuggerBridge::_on_session_breaked))) {
		session->connect("breaked", callable_mp(this, &JustAMCPDebuggerBridge::_on_session_breaked).bind(p_idx));
	}
	if (!session->is_connected("continued", callable_mp(this, &JustAMCPDebuggerBridge::_on_session_continued))) {
		session->connect("continued", callable_mp(this, &JustAMCPDebuggerBridge::_on_session_continued).bind(p_idx));
	}
}

bool JustAMCPDebuggerBridge::has_capture(const String &p_capture) const {
	return p_capture == "justamcp";
}

bool JustAMCPDebuggerBridge::capture(const String &p_message, const Array &p_data, int p_session) {
	if (p_message == "justamcp:reply") {
		if (p_data.size() >= 2) {
			const int64_t req_id = int64_t(p_data[0]);
			Dictionary reply;
			if (p_data[1].get_type() == Variant::DICTIONARY) {
				reply = p_data[1];
			} else {
				const Variant parsed = JSON::parse_string(String(p_data[1]));
				if (parsed.get_type() == Variant::DICTIONARY) {
					reply = parsed;
				}
			}
			MutexLock lock(bridge_mutex);
			pending_replies[req_id] = reply;
		}
		return true;
	}
	if (p_message == "justamcp:perf_progress") {
		if (p_data.size() >= 2) {
			const String cap_id = String(p_data[0]);
			Dictionary partial;
			if (p_data[1].get_type() == Variant::DICTIONARY) {
				partial = p_data[1];
			} else {
				const Variant parsed = JSON::parse_string(String(p_data[1]));
				if (parsed.get_type() == Variant::DICTIONARY) {
					partial = parsed;
				}
			}
			const bool is_final = p_data.size() >= 3 ? bool(p_data[2]) : false;
			if (!cap_id.is_empty()) {
				Dictionary entry;
				entry["capture_id"] = cap_id;
				entry["partial"] = partial;
				entry["is_final"] = is_final;
				entry["session_id"] = p_session;
				MutexLock lock(bridge_mutex);
				if (perf_progress_by_id.size() >= 16 && !perf_progress_by_id.has(cap_id)) {
					perf_progress_by_id.clear();
				}
				perf_progress_by_id[cap_id] = entry;
			}
		}
		return true;
	}

	SessionRecord &rec = session_records[p_session];
	rec.id = p_session;
	if (p_message == "justamcp:eval_result") {
		Dictionary entry;
		entry["data"] = p_data;
		rec.captured_evals.push_back(entry);
		if (rec.captured_evals.size() > 32) {
			rec.captured_evals.remove_at(0);
		}
		return true;
	}
	if (p_message == "justamcp:error") {
		Dictionary entry;
		entry["data"] = p_data;
		rec.captured_errors.push_back(entry);
		if (rec.captured_errors.size() > 128) {
			rec.captured_errors.remove_at(0);
		}
		return true;
	}
	return false;
}

Ref<JustAMCPDebuggerBridge> JustAMCPDebuggerBridge::get_shared() {
	if (shared_bridge.is_null()) {
		shared_bridge.instantiate();
	}
	return shared_bridge;
}

bool JustAMCPDebuggerBridge::ensure_shared_registered() {
	if (shared_registered && shared_bridge.is_valid()) {
		if (shared_debugger_node_id.is_valid() && ObjectDB::get_instance(shared_debugger_node_id) != nullptr) {
			return true;
		}
		shared_registered = false;
		shared_debugger_node_id = ObjectID();
	}
	if (!EditorNode::get_singleton()) {
		return false;
	}
	EditorDebuggerNode *debugger_node = EditorDebuggerNode::get_singleton();
	if (!debugger_node) {
		return false;
	}
	Ref<JustAMCPDebuggerBridge> bridge = get_shared();
	if (bridge.is_null()) {
		return false;
	}
	debugger_node->add_debugger_plugin(bridge);
	shared_debugger_node_id = debugger_node->get_instance_id();
	shared_registered = true;
	return true;
}

void JustAMCPDebuggerBridge::shutdown_shared() {
	if (shared_registered && shared_bridge.is_valid() && shared_debugger_node_id.is_valid()) {
		// EditorDebuggerNode is freed with EditorNode before MODULE_INITIALIZATION_LEVEL_EDITOR
		// uninit runs, and its destructor does not clear EditorDebuggerNode::singleton.
		EditorDebuggerNode *debugger_node = Object::cast_to<EditorDebuggerNode>(ObjectDB::get_instance(shared_debugger_node_id));
		if (debugger_node && debugger_node == EditorDebuggerNode::get_singleton()) {
			debugger_node->remove_debugger_plugin(shared_bridge);
		}
	}
	shared_registered = false;
	shared_debugger_node_id = ObjectID();
	if (shared_bridge.is_valid()) {
		shared_bridge->clear_records();
	}
	shared_bridge.unref();
}

ScriptEditorDebugger *JustAMCPDebuggerBridge::find_active_debugger(int *r_session_id) {
	if (r_session_id) {
		*r_session_id = -1;
	}
	if (!EditorNode::get_singleton()) {
		return nullptr;
	}
	EditorDebuggerNode *debugger_node = EditorDebuggerNode::get_singleton();
	if (!debugger_node) {
		return nullptr;
	}
	ScriptEditorDebugger *cur = debugger_node->get_current_debugger();
	if (cur && cur->is_session_active()) {
		if (r_session_id) {
			*r_session_id = 0;
		}
		return cur;
	}
	for (int i = 0; i < 16; i++) {
		ScriptEditorDebugger *dbg = debugger_node->get_debugger(i);
		if (!dbg) {
			break;
		}
		if (dbg->is_session_active()) {
			if (r_session_id) {
				*r_session_id = i;
			}
			return dbg;
		}
	}
	return nullptr;
}

bool JustAMCPDebuggerBridge::has_active_game_session() {
	if (find_active_debugger() != nullptr) {
		return true;
	}
	EditorInterface *ei = EditorInterface::get_singleton();
	return ei && ei->is_playing_scene();
}

bool JustAMCPDebuggerBridge::pump_debugger_once(int p_sleep_usec) {
	if (Thread::is_main_thread()) {
		if (EditorNode::get_singleton()) {
			if (EditorDebuggerNode *debugger_node = EditorDebuggerNode::get_singleton()) {
				debugger_node->notification(Node::NOTIFICATION_PROCESS);
				for (int i = 0; i < 16; i++) {
					ScriptEditorDebugger *dbg = debugger_node->get_debugger(i);
					if (!dbg) {
						break;
					}
					if (dbg->is_session_active()) {
						dbg->notification(Node::NOTIFICATION_PROCESS);
					}
				}
			}
		}
		if (DisplayServer::get_singleton() && DisplayServer::get_singleton()->get_name() != "headless") {
			DisplayServer::get_singleton()->process_events();
		}
	}
	if (p_sleep_usec > 0 && OS::get_singleton()) {
		OS::get_singleton()->delay_usec(uint64_t(p_sleep_usec));
	}
	return find_active_debugger() != nullptr;
}

bool JustAMCPDebuggerBridge::send_game_command(const String &p_command, const Dictionary &p_params, int p_timeout_ms, Dictionary &r_reply, String &r_error, bool *r_disconnected) {
	r_reply.clear();
	r_error = String();
	if (r_disconnected) {
		*r_disconnected = false;
	}
	const int timeout_ms = CLAMP(p_timeout_ms, 50, 120000);
	if (!ensure_shared_registered()) {
		r_error = "EditorDebuggerNode is not available.";
		return false;
	}
	Ref<JustAMCPDebuggerBridge> bridge = get_shared();
	if (bridge.is_null()) {
		r_error = "Debugger bridge unavailable.";
		return false;
	}

	const uint64_t start_msec = OS::get_singleton() ? OS::get_singleton()->get_ticks_msec() : 0;
	ScriptEditorDebugger *dbg = find_active_debugger();
	if (!dbg && EditorInterface::get_singleton() && EditorInterface::get_singleton()->is_playing_scene()) {
		const uint64_t attach_wait_ms = uint64_t(MIN(timeout_ms, 1500));
		while (!dbg && OS::get_singleton() && (OS::get_singleton()->get_ticks_msec() - start_msec) < attach_wait_ms) {
			if (justamcp_is_cancel_requested()) {
				r_error = "cancelled";
				return false;
			}
			pump_debugger_once(10000);
			dbg = find_active_debugger();
		}
	}
	if (!dbg || !dbg->is_session_active()) {
		r_error = "No active game debug session.";
		return false;
	}

	int64_t req_id = 0;
	{
		MutexLock lock(bridge->bridge_mutex);
		req_id = bridge->next_request_id++;
		bridge->pending_replies.erase(req_id);
	}

	Array payload;
	payload.push_back(req_id);
	payload.push_back(p_command);
	payload.push_back(JSON::stringify(p_params));
	dbg->send_message("justamcp:cmd", payload);

	while (true) {
		if (Thread::is_main_thread()) {
			dbg->notification(Node::NOTIFICATION_PROCESS);
			if (DisplayServer::get_singleton() && DisplayServer::get_singleton()->get_name() != "headless") {
				DisplayServer::get_singleton()->process_events();
			}
		}
		{
			MutexLock lock(bridge->bridge_mutex);
			if (bridge->pending_replies.has(req_id)) {
				r_reply = bridge->pending_replies[req_id];
				bridge->pending_replies.erase(req_id);
				return true;
			}
		}
		if (justamcp_is_cancel_requested()) {
			MutexLock lock(bridge->bridge_mutex);
			bridge->pending_replies.erase(req_id);
			r_error = "cancelled";
			return false;
		}
		if (!dbg->is_session_active()) {
			MutexLock lock(bridge->bridge_mutex);
			bridge->pending_replies.erase(req_id);
			if (r_disconnected) {
				*r_disconnected = true;
			}
			r_error = "Running game closed before completing command '" + p_command + "'.";
			return false;
		}
		const uint64_t elapsed_ms = OS::get_singleton() ? (OS::get_singleton()->get_ticks_msec() - start_msec) : uint64_t(timeout_ms);
		if (elapsed_ms >= uint64_t(timeout_ms)) {
			MutexLock lock(bridge->bridge_mutex);
			bridge->pending_replies.erase(req_id);
			r_error = vformat("Timed out waiting %d ms for running game command '%s'.", timeout_ms, p_command);
			return false;
		}
		if (OS::get_singleton()) {
			OS::get_singleton()->delay_usec(5000);
		}
	}
}

Dictionary JustAMCPDebuggerBridge::get_last_perf_progress(const String &p_capture_id) {
	if (shared_bridge.is_null() || p_capture_id.is_empty()) {
		return Dictionary();
	}
	MutexLock lock(shared_bridge->bridge_mutex);
	if (!shared_bridge->perf_progress_by_id.has(p_capture_id)) {
		return Dictionary();
	}
	return shared_bridge->perf_progress_by_id[p_capture_id].duplicate(true);
}

void JustAMCPDebuggerBridge::clear_perf_progress(const String &p_capture_id) {
	if (shared_bridge.is_null()) {
		return;
	}
	MutexLock lock(shared_bridge->bridge_mutex);
	if (p_capture_id.is_empty()) {
		shared_bridge->perf_progress_by_id.clear();
	} else {
		shared_bridge->perf_progress_by_id.erase(p_capture_id);
	}
}

Dictionary JustAMCPDebuggerBridge::get_session_record(int p_id) const {
	Dictionary d;
	if (!session_records.has(p_id)) {
		return d;
	}
	const SessionRecord &rec = session_records[p_id];
	d["id"] = rec.id;
	d["active"] = rec.active;
	d["breaked"] = rec.breaked;
	d["can_debug"] = rec.can_debug;
	d["reason"] = rec.break_reason;
	return d;
}

Array JustAMCPDebuggerBridge::list_session_records() const {
	Array out;
	for (const KeyValue<int, SessionRecord> &kv : session_records) {
		out.push_back(get_session_record(kv.key));
	}
	return out;
}

void JustAMCPDebuggerBridge::clear_records() {
	MutexLock lock(bridge_mutex);
	session_records.clear();
	pending_replies.clear();
	perf_progress_by_id.clear();
}

void JustAMCPDebuggerTools::_bind_methods() {
}

JustAMCPDebuggerTools::JustAMCPDebuggerTools() {
}

JustAMCPDebuggerTools::~JustAMCPDebuggerTools() {
	cleanup();
}

void JustAMCPDebuggerTools::cleanup() {
	bridge_registered = false;
	debugger_bridge.unref();
}

void JustAMCPDebuggerTools::set_editor_plugin(JustAMCPEditorPlugin *p_plugin) {
	editor_plugin = p_plugin;
	_ensure_bridge_registered();
}

void JustAMCPDebuggerTools::_ensure_bridge_registered() {
	if (bridge_registered && debugger_bridge.is_valid()) {
		return;
	}
	if (JustAMCPDebuggerBridge::ensure_shared_registered()) {
		debugger_bridge = JustAMCPDebuggerBridge::get_shared();
		bridge_registered = true;
	}
}

ScriptEditorDebugger *JustAMCPDebuggerTools::_resolve_debugger(int p_session_override, int &r_resolved_id) const {
	EditorDebuggerNode *editor_debugger = EditorDebuggerNode::get_singleton();
	if (!editor_debugger) {
		r_resolved_id = -1;
		return nullptr;
	}
	int idx = p_session_override >= 0 ? p_session_override : selected_session_id;
	ScriptEditorDebugger *dbg = editor_debugger->get_debugger(idx);
	if (dbg) {
		r_resolved_id = idx;
		return dbg;
	}
	dbg = editor_debugger->get_current_debugger();
	if (dbg) {
		r_resolved_id = 0;
		return dbg;
	}
	dbg = editor_debugger->get_default_debugger();
	r_resolved_id = dbg ? 0 : -1;
	return dbg;
}

String JustAMCPDebuggerTools::compute_game_status() {
	EditorInterface *ei = EditorInterface::get_singleton();
	EditorDebuggerNode *editor_debugger = EditorDebuggerNode::get_singleton();
	if (editor_debugger) {
		ScriptEditorDebugger *dbg = editor_debugger->get_current_debugger();
		if (dbg && dbg->is_session_active()) {
			return dbg->is_breaked() ? String("at-break") : String("live");
		}
	}
	if (ei && ei->is_playing_scene()) {
		return String("launching");
	}
	return String("stopped");
}

Dictionary JustAMCPDebuggerTools::debug_run(const Dictionary &p_args) {
	String scene_path = String(p_args.get("scene_path", p_args.get("scene", "")));
	if (!scene_path.is_empty()) {
		String error;
		if (!justamcp_canonical_sandbox_path(scene_path, scene_path, error)) {
			return justamcp_make_error(JustAMCPErrorPrefix::VALIDATION, error);
		}
	} else if (DisplayServer::get_singleton() && DisplayServer::get_singleton()->get_name() == "headless") {
		return justamcp_make_error(JustAMCPErrorPrefix::VALIDATION, "Provide a scene_path for a headless debug run.");
	}
	EditorInterface *ei = EditorInterface::get_singleton();
	if (!ei || !EditorRunBar::get_singleton()) {
		return justamcp_make_error(JustAMCPErrorPrefix::NOT_READY, "Editor run controls are not available.");
	}
	_ensure_bridge_registered();
	if (scene_path.is_empty()) {
		ei->play_main_scene();
	} else {
		ei->play_custom_scene(scene_path);
	}
	Dictionary res;
	res["ok"] = true;
	res["scene_path"] = scene_path;
	res["game_status"] = compute_game_status();
	return res;
}

Dictionary JustAMCPDebuggerTools::debug_stop(const Dictionary &p_args) {
	EditorInterface *ei = EditorInterface::get_singleton();
	if (!ei || !EditorRunBar::get_singleton()) {
		return justamcp_make_error(JustAMCPErrorPrefix::NOT_READY, "Editor run controls are not available.");
	}
	ei->stop_playing_scene();
	Dictionary res;
	res["ok"] = true;
	res["game_status"] = compute_game_status();
	return res;
}

Dictionary JustAMCPDebuggerTools::debug_status(const Dictionary &p_args) {
	_ensure_bridge_registered();
	int session_override = p_args.has("session_id") ? int(p_args["session_id"]) : -1;
	int resolved_id = -1;
	ScriptEditorDebugger *dbg = _resolve_debugger(session_override, resolved_id);

	Dictionary res;
	res["ok"] = true;
	res["current_session_id"] = resolved_id >= 0 ? resolved_id : selected_session_id;
	res["game_status"] = compute_game_status();
	if (!dbg) {
		res["session_active"] = false;
		res["breaked"] = false;
		res["can_debug"] = false;
		res["error_count"] = 0;
		res["warning_count"] = 0;
		return res;
	}
	res["session_active"] = dbg->is_session_active();
	res["breaked"] = dbg->is_breaked();
	res["can_debug"] = dbg->is_debuggable();
	res["remote_pid"] = dbg->get_remote_pid();
	res["error_count"] = dbg->get_error_count();
	res["warning_count"] = dbg->get_warning_count();
	res["reason"] = dbg->get_break_reason();
	res["stack_file"] = dbg->get_stack_script_file();
	res["stack_line"] = dbg->get_stack_script_line();
	res["stack_frame"] = dbg->get_stack_script_frame();
	return res;
}

Dictionary JustAMCPDebuggerTools::debug_session_list(const Dictionary &p_args) {
	_ensure_bridge_registered();
	Array sessions;
	EditorDebuggerNode *editor_debugger = EditorDebuggerNode::get_singleton();
	if (editor_debugger) {
		for (int i = 0; i < 16; i++) {
			ScriptEditorDebugger *dbg = editor_debugger->get_debugger(i);
			if (!dbg) {
				break;
			}
			Dictionary row;
			row["id"] = i;
			row["active"] = dbg->is_session_active();
			row["breaked"] = dbg->is_breaked();
			row["debuggable"] = dbg->is_debuggable();
			row["remote_pid"] = dbg->get_remote_pid();
			row["error_count"] = dbg->get_error_count();
			row["warning_count"] = dbg->get_warning_count();
			row["current"] = (i == selected_session_id);
			sessions.push_back(row);
		}
	}
	Dictionary res;
	res["ok"] = true;
	res["current_session_id"] = selected_session_id;
	res["sessions"] = sessions;
	return res;
}

Dictionary JustAMCPDebuggerTools::debug_session_current(const Dictionary &p_args) {
	Dictionary status = debug_status(p_args);
	status["selected_session_id"] = selected_session_id;
	return status;
}

Dictionary JustAMCPDebuggerTools::debug_session_select(const Dictionary &p_args) {
	if (!p_args.has("session_id")) {
		return justamcp_make_error(JustAMCPErrorPrefix::VALIDATION, "Missing required parameter 'session_id'.");
	}
	int target_id = int(p_args["session_id"]);
	if (target_id < 0) {
		return justamcp_make_error(JustAMCPErrorPrefix::VALIDATION, "Parameter 'session_id' must be >= 0.");
	}
	EditorDebuggerNode *editor_debugger = EditorDebuggerNode::get_singleton();
	if (editor_debugger && !editor_debugger->get_debugger(target_id)) {
		return justamcp_make_error(JustAMCPErrorPrefix::NO_GAME_SESSION, vformat("Debugger session %d does not exist.", target_id));
	}
	selected_session_id = target_id;
	Dictionary res;
	res["ok"] = true;
	res["current_session_id"] = selected_session_id;
	return res;
}

Dictionary JustAMCPDebuggerTools::debug_breakpoint_list(const Dictionary &p_args) {
	Array parsed;
	EditorDebuggerNode *editor_debugger = EditorDebuggerNode::get_singleton();
	if (editor_debugger) {
		Array raw = editor_debugger->get_breakpoints_list();
		for (int i = 0; i < raw.size(); i++) {
			String entry = String(raw[i]);
			int sep = entry.rfind(":");
			Dictionary item;
			if (sep > 0) {
				item["path"] = entry.substr(0, sep);
				item["line"] = entry.substr(sep + 1).to_int();
			} else {
				item["path"] = entry;
				item["line"] = 0;
			}
			parsed.push_back(item);
		}
	} else {
		for (const KeyValue<String, HashSet<int>> &kv : local_breakpoints) {
			for (const int &line : kv.value) {
				Dictionary item;
				item["path"] = kv.key;
				item["line"] = line;
				parsed.push_back(item);
			}
		}
	}
	Dictionary res;
	res["ok"] = true;
	res["breakpoints"] = parsed;
	res["count"] = parsed.size();
	return res;
}

Dictionary JustAMCPDebuggerTools::debug_breakpoint_set(const Dictionary &p_args) {
	String path = String(p_args.get("path", p_args.get("script_path", "")));
	int line = int(p_args.get("line", 0));
	bool enabled = bool(p_args.get("enabled", true));
	if (path.is_empty()) {
		return justamcp_make_error(JustAMCPErrorPrefix::VALIDATION, "Missing required parameter 'path'.");
	}
	if (line <= 0) {
		return justamcp_make_error(JustAMCPErrorPrefix::VALIDATION, "Parameter 'line' must be a 1-based positive integer.");
	}
	if (EditorDebuggerNode *editor_debugger = EditorDebuggerNode::get_singleton()) {
		editor_debugger->set_breakpoint(path, line, enabled);
	}
	if (enabled) {
		local_breakpoints[path].insert(line);
	} else if (local_breakpoints.has(path)) {
		local_breakpoints[path].erase(line);
		if (local_breakpoints[path].is_empty()) {
			local_breakpoints.erase(path);
		}
	}
	Dictionary res;
	res["ok"] = true;
	res["path"] = path;
	res["line"] = line;
	res["enabled"] = enabled;
	return res;
}

Dictionary JustAMCPDebuggerTools::debug_breakpoint_clear(const Dictionary &p_args) {
	String path = String(p_args.get("path", p_args.get("script_path", "")));
	int line = int(p_args.get("line", 0));
	bool clear_all = bool(p_args.get("all", false));

	if (!clear_all && path.is_empty()) {
		return justamcp_make_error(JustAMCPErrorPrefix::VALIDATION, "Provide 'path' (and optional 'line') or set 'all' to true.");
	}

	int cleared = 0;
	EditorDebuggerNode *editor_debugger = EditorDebuggerNode::get_singleton();
	if (clear_all) {
		if (editor_debugger) {
			Array raw = editor_debugger->get_breakpoints_list();
			for (int i = 0; i < raw.size(); i++) {
				String entry = String(raw[i]);
				int sep = entry.rfind(":");
				if (sep > 0) {
					editor_debugger->set_breakpoint(entry.substr(0, sep), entry.substr(sep + 1).to_int(), false);
					cleared++;
				}
			}
		} else {
			for (const KeyValue<String, HashSet<int>> &kv : local_breakpoints) {
				cleared += kv.value.size();
			}
		}
		local_breakpoints.clear();
	} else if (line > 0) {
		if (editor_debugger) {
			editor_debugger->set_breakpoint(path, line, false);
			cleared = 1;
		}
		if (local_breakpoints.has(path) && local_breakpoints[path].has(line)) {
			local_breakpoints[path].erase(line);
			if (!editor_debugger) {
				cleared = 1;
			}
		}
	} else {
		if (editor_debugger) {
			Array raw = editor_debugger->get_breakpoints_list();
			for (int i = 0; i < raw.size(); i++) {
				String entry = String(raw[i]);
				int sep = entry.rfind(":");
				if (sep > 0 && entry.substr(0, sep) == path) {
					editor_debugger->set_breakpoint(path, entry.substr(sep + 1).to_int(), false);
					cleared++;
				}
			}
		} else if (local_breakpoints.has(path)) {
			cleared = local_breakpoints[path].size();
		}
		local_breakpoints.erase(path);
	}

	Dictionary res;
	res["ok"] = true;
	res["cleared"] = cleared;
	return res;
}

Dictionary JustAMCPDebuggerTools::debug_pause(const Dictionary &p_args) {
	int resolved_id = -1;
	ScriptEditorDebugger *dbg = _resolve_debugger(p_args.has("session_id") ? int(p_args["session_id"]) : -1, resolved_id);
	if (!dbg || !dbg->is_session_active()) {
		return justamcp_make_error(JustAMCPErrorPrefix::NO_GAME_SESSION, "No active debug session to pause.");
	}
	dbg->debug_break();
	Dictionary res;
	res["ok"] = true;
	res["session_id"] = resolved_id;
	res["game_status"] = compute_game_status();
	return res;
}

Dictionary JustAMCPDebuggerTools::debug_resume(const Dictionary &p_args) {
	int resolved_id = -1;
	ScriptEditorDebugger *dbg = _resolve_debugger(p_args.has("session_id") ? int(p_args["session_id"]) : -1, resolved_id);
	if (!dbg || !dbg->is_session_active()) {
		return justamcp_make_error(JustAMCPErrorPrefix::NO_GAME_SESSION, "No active debug session to resume.");
	}
	dbg->debug_continue();
	Dictionary res;
	res["ok"] = true;
	res["session_id"] = resolved_id;
	res["game_status"] = compute_game_status();
	return res;
}

Dictionary JustAMCPDebuggerTools::debug_step(const Dictionary &p_args) {
	int resolved_id = -1;
	ScriptEditorDebugger *dbg = _resolve_debugger(p_args.has("session_id") ? int(p_args["session_id"]) : -1, resolved_id);
	if (!dbg || !dbg->is_session_active()) {
		return justamcp_make_error(JustAMCPErrorPrefix::NO_GAME_SESSION, "No active debug session.");
	}
	if (!dbg->is_breaked()) {
		return justamcp_make_error(JustAMCPErrorPrefix::NOT_READY, "Debugger session is not currently paused at a breakpoint.");
	}
	dbg->debug_next();
	Dictionary res;
	res["ok"] = true;
	res["action"] = "step_over";
	res["session_id"] = resolved_id;
	return res;
}

Dictionary JustAMCPDebuggerTools::debug_step_into(const Dictionary &p_args) {
	int resolved_id = -1;
	ScriptEditorDebugger *dbg = _resolve_debugger(p_args.has("session_id") ? int(p_args["session_id"]) : -1, resolved_id);
	if (!dbg || !dbg->is_session_active()) {
		return justamcp_make_error(JustAMCPErrorPrefix::NO_GAME_SESSION, "No active debug session.");
	}
	if (!dbg->is_breaked()) {
		return justamcp_make_error(JustAMCPErrorPrefix::NOT_READY, "Debugger session is not currently paused at a breakpoint.");
	}
	dbg->debug_step();
	Dictionary res;
	res["ok"] = true;
	res["action"] = "step_into";
	res["session_id"] = resolved_id;
	return res;
}

Dictionary JustAMCPDebuggerTools::debug_step_out(const Dictionary &p_args) {
	int resolved_id = -1;
	ScriptEditorDebugger *dbg = _resolve_debugger(p_args.has("session_id") ? int(p_args["session_id"]) : -1, resolved_id);
	if (!dbg || !dbg->is_session_active()) {
		return justamcp_make_error(JustAMCPErrorPrefix::NO_GAME_SESSION, "No active debug session.");
	}
	if (!dbg->is_breaked()) {
		return justamcp_make_error(JustAMCPErrorPrefix::NOT_READY, "Debugger session is not currently paused at a breakpoint.");
	}
	dbg->send_message("step_out", Array());
	Dictionary res;
	res["ok"] = true;
	res["action"] = "step_out";
	res["session_id"] = resolved_id;
	return res;
}

Dictionary JustAMCPDebuggerTools::debug_stack(const Dictionary &p_args) {
	int resolved_id = -1;
	ScriptEditorDebugger *dbg = _resolve_debugger(p_args.has("session_id") ? int(p_args["session_id"]) : -1, resolved_id);
	if (!dbg || !dbg->is_session_active()) {
		return justamcp_make_error(JustAMCPErrorPrefix::NO_GAME_SESSION, "No active debug session.");
	}
	Dictionary res;
	res["ok"] = true;
	res["session_id"] = resolved_id;
	res["breaked"] = dbg->is_breaked();
	res["reason"] = dbg->get_break_reason();
	res["file"] = dbg->get_stack_script_file();
	res["line"] = dbg->get_stack_script_line();
	res["frame"] = dbg->get_stack_script_frame();
	res["frames"] = dbg->get_stack_frames();
	return res;
}

Dictionary JustAMCPDebuggerTools::debug_frame_vars(const Dictionary &p_args) {
	int resolved_id = -1;
	ScriptEditorDebugger *dbg = _resolve_debugger(p_args.has("session_id") ? int(p_args["session_id"]) : -1, resolved_id);
	if (!dbg || !dbg->is_session_active()) {
		return justamcp_make_error(JustAMCPErrorPrefix::NO_GAME_SESSION, "No active debug session.");
	}
	if (!dbg->is_breaked()) {
		return justamcp_make_error(JustAMCPErrorPrefix::NOT_READY, "Debugger session is not paused at a breakpoint.");
	}
	int frame = int(p_args.get("frame", dbg->get_stack_script_frame()));
	bool requested = dbg->request_stack_dump(frame);
	Dictionary vars;
	if (p_args.has("names") && p_args["names"].get_type() == Variant::ARRAY) {
		Array names = p_args["names"];
		for (int i = 0; i < names.size(); i++) {
			String name = String(names[i]);
			if (!name.is_empty()) {
				vars[name] = dbg->get_var_value(name);
			}
		}
	}
	Dictionary res;
	res["ok"] = true;
	res["session_id"] = resolved_id;
	res["frame"] = frame;
	res["stack_dump_requested"] = requested;
	res["variables"] = vars;
	return res;
}

Dictionary JustAMCPDebuggerTools::debug_eval(const Dictionary &p_args) {
	if (!JustAMCPAgentPolicy::allow_eval()) {
		return justamcp_make_error(JustAMCPErrorPrefix::DENIED, "Expression evaluation is disabled by blazium/justamcp/allow_eval policy.");
	}
	String expression = String(p_args.get("expression", p_args.get("code", "")));
	if (expression.is_empty()) {
		return justamcp_make_error(JustAMCPErrorPrefix::VALIDATION, "Missing required parameter 'expression'.");
	}
	int resolved_id = -1;
	ScriptEditorDebugger *dbg = _resolve_debugger(p_args.has("session_id") ? int(p_args["session_id"]) : -1, resolved_id);
	if (!dbg || !dbg->is_session_active()) {
		return justamcp_make_error(JustAMCPErrorPrefix::NO_GAME_SESSION, "No active debug session.");
	}
	if (!dbg->is_breaked()) {
		return justamcp_make_error(JustAMCPErrorPrefix::NOT_READY, "Debugger session is not paused at a breakpoint.");
	}
	int frame = int(p_args.get("frame", dbg->get_stack_script_frame()));
	dbg->request_remote_evaluate(expression, frame);
	Dictionary res;
	res["ok"] = true;
	res["session_id"] = resolved_id;
	res["frame"] = frame;
	res["expression"] = expression;
	res["submitted"] = true;
	return res;
}

Dictionary JustAMCPDebuggerTools::debug_errors(const Dictionary &p_args) {
	int resolved_id = -1;
	ScriptEditorDebugger *dbg = _resolve_debugger(p_args.has("session_id") ? int(p_args["session_id"]) : -1, resolved_id);
	Array errors;
	int err_count = 0;
	int warn_count = 0;
	if (dbg) {
		errors = dbg->get_error_list();
		err_count = dbg->get_error_count();
		warn_count = dbg->get_warning_count();
		if (bool(p_args.get("clear", false))) {
			dbg->clear_errors();
		}
	} else if (EditorDebuggerNode *editor_debugger = EditorDebuggerNode::get_singleton()) {
		errors = editor_debugger->get_error_list();
		if (bool(p_args.get("clear", false))) {
			editor_debugger->clear_errors();
		}
	}
	Dictionary res;
	res["ok"] = true;
	res["session_id"] = resolved_id;
	res["error_count"] = err_count;
	res["warning_count"] = warn_count;
	res["errors"] = errors;
	return res;
}

Dictionary JustAMCPDebuggerTools::execute_tool(const String &p_tool_name, const Dictionary &p_args) {
	if (p_tool_name == "debug_run") {
		return debug_run(p_args);
	}
	if (p_tool_name == "debug_stop") {
		return debug_stop(p_args);
	}
	if (p_tool_name == "debug_status") {
		return debug_status(p_args);
	}
	if (p_tool_name == "debug_session_list") {
		return debug_session_list(p_args);
	}
	if (p_tool_name == "debug_session_current") {
		return debug_session_current(p_args);
	}
	if (p_tool_name == "debug_session_select") {
		return debug_session_select(p_args);
	}
	if (p_tool_name == "debug_breakpoint_list") {
		return debug_breakpoint_list(p_args);
	}
	if (p_tool_name == "debug_breakpoint_set") {
		return debug_breakpoint_set(p_args);
	}
	if (p_tool_name == "debug_breakpoint_clear") {
		return debug_breakpoint_clear(p_args);
	}
	if (p_tool_name == "debug_pause") {
		return debug_pause(p_args);
	}
	if (p_tool_name == "debug_resume") {
		return debug_resume(p_args);
	}
	if (p_tool_name == "debug_step") {
		return debug_step(p_args);
	}
	if (p_tool_name == "debug_step_into") {
		return debug_step_into(p_args);
	}
	if (p_tool_name == "debug_step_out") {
		return debug_step_out(p_args);
	}
	if (p_tool_name == "debug_stack") {
		return debug_stack(p_args);
	}
	if (p_tool_name == "debug_frame_vars") {
		return debug_frame_vars(p_args);
	}
	if (p_tool_name == "debug_eval") {
		return debug_eval(p_args);
	}
	if (p_tool_name == "debug_errors") {
		return debug_errors(p_args);
	}
	return Dictionary();
}

#endif
