/**************************************************************************/
/*  justaacp_agent_dock.cpp                                               */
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

#include "justaacp_agent_dock.h"

#include "core/config/project_settings.h"
#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "scene/gui/panel_container.h"
#include "scene/gui/separator.h"

void JustAACPAgentDock::_bind_methods() {
	ClassDB::bind_method(D_METHOD("get_client"), &JustAACPAgentDock::get_client);
	ClassDB::bind_method(D_METHOD("get_local_bridge"), &JustAACPAgentDock::get_local_bridge);
	ClassDB::bind_method(D_METHOD("attach_local_tts", "tts"), &JustAACPAgentDock::attach_local_tts);
	ClassDB::bind_method(D_METHOD("attach_local_asr", "asr"), &JustAACPAgentDock::attach_local_asr);
}

JustAACPAgentDock::JustAACPAgentDock() {
	set_name("Agent");
	set_custom_minimum_size(Size2(340, 360));

	client = memnew(JustAACPClient);
	client->connect("connected", callable_mp(this, &JustAACPAgentDock::_on_connected));
	client->connect("initialized", callable_mp(this, &JustAACPAgentDock::_on_initialized));
	client->connect("disconnected", callable_mp(this, &JustAACPAgentDock::_on_disconnected));
	client->connect("session_ready", callable_mp(this, &JustAACPAgentDock::_on_session_ready));
	client->connect("agent_message_chunk", callable_mp(this, &JustAACPAgentDock::_on_agent_message_chunk));
	client->connect("agent_thought_chunk", callable_mp(this, &JustAACPAgentDock::_on_agent_thought_chunk));
	client->connect("tool_call_updated", callable_mp(this, &JustAACPAgentDock::_on_tool_call_updated));
	client->connect("plan_updated", callable_mp(this, &JustAACPAgentDock::_on_plan_updated));
	client->connect("commands_updated", callable_mp(this, &JustAACPAgentDock::_on_commands_updated));
	client->connect("mode_updated", callable_mp(this, &JustAACPAgentDock::_on_mode_updated));
	client->connect("config_options_updated", callable_mp(this, &JustAACPAgentDock::_on_config_options_updated));
	client->connect("usage_updated", callable_mp(this, &JustAACPAgentDock::_on_usage_updated));
	client->connect("prompt_completed", callable_mp(this, &JustAACPAgentDock::_on_prompt_completed));
	client->connect("permission_requested", callable_mp(this, &JustAACPAgentDock::_on_permission_requested));
	client->connect("elicitation_requested", callable_mp(this, &JustAACPAgentDock::_on_elicitation_requested));
	client->connect("stderr_received", callable_mp(this, &JustAACPAgentDock::_on_stderr_received));
	client->connect("protocol_error", callable_mp(this, &JustAACPAgentDock::_on_protocol_error));

	// Connection bar.
	HBoxContainer *top = memnew(HBoxContainer);
	add_child(top);

	preset_option = memnew(OptionButton);
	preset_option->add_item("blazium-cli acp proxy (claude-agent-acp)", 0);
	preset_option->add_item("blazium-cli acp proxy (codex-acp)", 1);
	preset_option->add_item("blazium-cli acp proxy (opencode acp)", 2);
	preset_option->add_item("blazium-cli acp proxy (gemini --acp)", 3);
	preset_option->add_item("Custom ACP command...", 4);
#if defined(MODULE_AI_CONTEXT_ENABLED) && defined(MODULE_LLAMA_CPP_ENABLED)
	preset_option->add_item("Local LLM (llama.cpp + AIContext)", 5);
#endif
	preset_option->set_h_size_flags(Control::SIZE_EXPAND_FILL);
	preset_option->connect("item_selected", callable_mp(this, &JustAACPAgentDock::_on_preset_changed));
	top->add_child(preset_option);

	connect_btn = memnew(Button);
	connect_btn->set_text("Connect");
	connect_btn->connect("pressed", callable_mp(this, &JustAACPAgentDock::_on_connect_pressed));
	top->add_child(connect_btn);

	new_session_btn = memnew(Button);
	new_session_btn->set_text("New");
	new_session_btn->set_disabled(true);
	new_session_btn->connect("pressed", callable_mp(this, &JustAACPAgentDock::_on_new_session_pressed));
	top->add_child(new_session_btn);

	cancel_btn = memnew(Button);
	cancel_btn->set_text("Stop");
	cancel_btn->set_disabled(true);
	cancel_btn->connect("pressed", callable_mp(this, &JustAACPAgentDock::_on_cancel_pressed));
	top->add_child(cancel_btn);

	custom_cmd_edit = memnew(LineEdit);
	custom_cmd_edit->set_placeholder("e.g. blazium-cli acp proxy -- claude-agent-acp");
	custom_cmd_edit->set_visible(false);
	add_child(custom_cmd_edit);

#if defined(MODULE_AI_CONTEXT_ENABLED) && defined(MODULE_LLAMA_CPP_ENABLED)
	local_model_edit = memnew(LineEdit);
	local_model_edit->set_placeholder("Path to local .gguf model (e.g. user://models/model.gguf)");
	local_model_edit->set_visible(false);
	add_child(local_model_edit);

#ifdef MODULE_SHERPA_ONNX_ENABLED
	speak_replies_check = memnew(CheckBox);
	speak_replies_check->set_text("Speak Replies (SherpaOnnx TTS)");
	speak_replies_check->set_visible(false);
	speak_replies_check->connect("toggled", callable_mp(this, &JustAACPAgentDock::_on_speak_replies_toggled));
	add_child(speak_replies_check);
#endif
#endif

	// Status, mode & configOptions bar.
	HBoxContainer *meta = memnew(HBoxContainer);
	add_child(meta);

	status_label = memnew(Label);
	status_label->set_text("Disconnected");
	status_label->set_h_size_flags(Control::SIZE_EXPAND_FILL);
	meta->add_child(status_label);

	mode_option = memnew(OptionButton);
	mode_option->add_item("auto", 0);
	mode_option->add_item("plan", 1);
	mode_option->add_item("verify", 2);
	mode_option->add_item("readonly", 3);
	mode_option->set_disabled(true);
	mode_option->connect("item_selected", callable_mp(this, &JustAACPAgentDock::_on_mode_selected));
	meta->add_child(mode_option);

	usage_label = memnew(Label);
	usage_label->set_text("0 tok");
	meta->add_child(usage_label);

	config_bar = memnew(HBoxContainer);
	add_child(config_bar);

	plan_box = memnew(VBoxContainer);
	add_child(plan_box);

	transcript = memnew(RichTextLabel);
	transcript->set_use_bbcode(true);
	transcript->set_scroll_follow(true);
	transcript->set_selection_enabled(true);
	transcript->set_v_size_flags(Control::SIZE_EXPAND_FILL);
	add_child(transcript);

	cards_box = memnew(VBoxContainer);
	add_child(cards_box);

	add_child(memnew(HSeparator));

	HBoxContainer *slash_row = memnew(HBoxContainer);
	add_child(slash_row);

	slash_option = memnew(OptionButton);
	slash_option->add_item("Slash command...", 0);
	slash_option->add_item("/start", 1);
	slash_option->add_item("/help", 2);
	slash_option->add_item("/setup-blazium", 3);
	slash_option->set_h_size_flags(Control::SIZE_EXPAND_FILL);
	slash_option->connect("item_selected", callable_mp(this, &JustAACPAgentDock::_on_slash_selected));
	slash_row->add_child(slash_option);

	HBoxContainer *input_row = memnew(HBoxContainer);
	add_child(input_row);

	prompt_input = memnew(TextEdit);
	prompt_input->set_placeholder("Ask the Blazium ACP agent (or choose a /command)...");
	prompt_input->set_custom_minimum_size(Size2(0, 72));
	prompt_input->set_h_size_flags(Control::SIZE_EXPAND_FILL);
	input_row->add_child(prompt_input);

	send_btn = memnew(Button);
	send_btn->set_text("Send");
	send_btn->set_disabled(true);
	send_btn->connect("pressed", callable_mp(this, &JustAACPAgentDock::_on_send_pressed));
	input_row->add_child(send_btn);
}

JustAACPAgentDock::~JustAACPAgentDock() {
#if defined(MODULE_AI_CONTEXT_ENABLED) && defined(MODULE_LLAMA_CPP_ENABLED)
	_disconnect_local_ai();
#endif
	if (client) {
		memdelete(client);
		client = nullptr;
	}
}

Object *JustAACPAgentDock::get_local_bridge() const {
#if defined(MODULE_AI_CONTEXT_ENABLED) && defined(MODULE_LLAMA_CPP_ENABLED)
	return local_bridge;
#else
	return nullptr;
#endif
}

void JustAACPAgentDock::attach_local_tts(Object *p_tts) {
#if defined(MODULE_AI_CONTEXT_ENABLED) && defined(MODULE_LLAMA_CPP_ENABLED)
	if (local_bridge) {
		local_bridge->attach_tts(p_tts);
	}
#else
	(void)p_tts;
#endif
}

void JustAACPAgentDock::attach_local_asr(Object *p_asr) {
#if defined(MODULE_AI_CONTEXT_ENABLED) && defined(MODULE_LLAMA_CPP_ENABLED)
	if (local_bridge) {
		local_bridge->attach_asr(p_asr);
	}
#else
	(void)p_asr;
#endif
}

#if defined(MODULE_AI_CONTEXT_ENABLED) && defined(MODULE_LLAMA_CPP_ENABLED)
void JustAACPAgentDock::_disconnect_local_ai() {
	if (local_bridge) {
		local_bridge->interrupt();
		local_bridge->detach_llm_session();
		local_bridge->detach_asr();
		if (local_bridge->get_parent()) {
			local_bridge->get_parent()->remove_child(local_bridge);
		}
		memdelete(local_bridge);
		local_bridge = nullptr;
	}
	if (local_llama_session) {
		local_llama_session->detach_model();
		memdelete(local_llama_session);
		local_llama_session = nullptr;
	}
	if (local_llama_model.is_valid()) {
		local_llama_model->unload();
		local_llama_model.unref();
	}
	local_ai_context.unref();
	local_mode_connected = false;
}

void JustAACPAgentDock::_on_local_token(int64_t p_request_id, const String &p_token) {
	(void)p_request_id;
	_append_transcript(p_token);
}

void JustAACPAgentDock::_on_local_turn_completed(int64_t p_request_id, const String &p_user_text, const String &p_assistant_text, const Dictionary &p_stats) {
	(void)p_request_id;
	(void)p_user_text;
	(void)p_assistant_text;
	(void)p_stats;
	_append_transcript("\n");
	status_label->set_text("Local LLM Ready");
}

void JustAACPAgentDock::_on_local_turn_failed(int64_t p_request_id, const String &p_error) {
	(void)p_request_id;
	_append_transcript("\n[color=red][Local LLM Error] " + p_error + "[/color]\n");
	status_label->set_text("Local LLM Error");
}

void JustAACPAgentDock::_on_local_interrupted() {
	_append_transcript("\n[color=orange][Interrupted][/color]\n");
	status_label->set_text("Local LLM Ready");
}

void JustAACPAgentDock::_on_speak_replies_toggled(bool p_pressed) {
	if (local_bridge) {
		local_bridge->set_auto_speak_stream(p_pressed);
	}
}
#endif

void JustAACPAgentDock::_append_transcript(const String &p_bbcode) {
	if (transcript) {
		transcript->append_text(p_bbcode);
	}
}

void JustAACPAgentDock::_on_preset_changed(int p_index) {
	if (custom_cmd_edit) {
		custom_cmd_edit->set_visible(p_index == 4);
	}
	if (local_model_edit) {
		local_model_edit->set_visible(p_index == 5);
	}
	if (speak_replies_check) {
		speak_replies_check->set_visible(p_index == 5);
	}
}

void JustAACPAgentDock::_on_connect_pressed() {
#if defined(MODULE_AI_CONTEXT_ENABLED) && defined(MODULE_LLAMA_CPP_ENABLED)
	if (local_mode_connected) {
		_disconnect_local_ai();
		connect_btn->set_text("Connect");
		status_label->set_text("Disconnected");
		send_btn->set_disabled(true);
		new_session_btn->set_disabled(true);
		cancel_btn->set_disabled(true);
		mode_option->set_disabled(true);
		return;
	}
	if (preset_option && preset_option->get_selected() == 5) {
		const String model_path = local_model_edit ? local_model_edit->get_text().strip_edges() : "";
		if (model_path.is_empty()) {
			status_label->set_text("Enter a local .gguf model path.");
			return;
		}
		local_llama_model.instantiate();
		Error merr = local_llama_model->load_from_file(model_path);
		if (merr != OK) {
			status_label->set_text("Failed to load model: " + local_llama_model->get_last_error());
			local_llama_model.unref();
			return;
		}
		local_llama_session = memnew(LlamaCppSession);
		Error serr = local_llama_session->attach_model(local_llama_model);
		if (serr != OK) {
			status_label->set_text("Failed to init session: " + local_llama_session->get_last_error());
			_disconnect_local_ai();
			return;
		}
		local_ai_context.instantiate();
		local_ai_context->set_tokenizer_provider(local_llama_model.ptr());
		local_bridge = memnew(AIAgentBridge);
		add_child(local_bridge);
		local_bridge->set_context(local_ai_context);
		local_bridge->attach_llm_session(local_llama_session);
		local_bridge->attach_tokenizer_model(local_llama_model.ptr());
		if (speak_replies_check) {
			local_bridge->set_auto_speak_stream(speak_replies_check->is_pressed());
		}
		local_bridge->connect("response_token", callable_mp(this, &JustAACPAgentDock::_on_local_token));
		local_bridge->connect("turn_completed", callable_mp(this, &JustAACPAgentDock::_on_local_turn_completed));
		local_bridge->connect("turn_failed", callable_mp(this, &JustAACPAgentDock::_on_local_turn_failed));
		local_bridge->connect("interrupted", callable_mp(this, &JustAACPAgentDock::_on_local_interrupted));
		local_mode_connected = true;
		connect_btn->set_text("Disconnect");
		status_label->set_text("Local LLM Ready");
		send_btn->set_disabled(false);
		new_session_btn->set_disabled(false);
		cancel_btn->set_disabled(false);
		return;
	}
#endif
	if (!client) {
		return;
	}
	if (client->is_connected_to_agent()) {
		client->stop_agent();
		connect_btn->set_text("Connect");
		status_label->set_text("Disconnected");
		send_btn->set_disabled(true);
		new_session_btn->set_disabled(true);
		cancel_btn->set_disabled(true);
		mode_option->set_disabled(true);
		return;
	}

	String cmd;
	PackedStringArray args;
	const int preset = preset_option->get_selected();
#ifdef WINDOWS_ENABLED
	const String cli_bin = "blazium-cli.exe";
#else
	const String cli_bin = "blazium-cli";
#endif
	if (preset == 0) {
		cmd = cli_bin;
		args.push_back("acp");
		args.push_back("proxy");
		args.push_back("--");
		args.push_back("claude-agent-acp");
	} else if (preset == 1) {
		cmd = cli_bin;
		args.push_back("acp");
		args.push_back("proxy");
		args.push_back("--");
		args.push_back("codex-acp");
	} else if (preset == 2) {
		cmd = cli_bin;
		args.push_back("acp");
		args.push_back("proxy");
		args.push_back("--");
		args.push_back("opencode");
		args.push_back("acp");
	} else if (preset == 3) {
		cmd = cli_bin;
		args.push_back("acp");
		args.push_back("proxy");
		args.push_back("--");
		args.push_back("gemini");
		args.push_back("--acp");
	} else {
		Vector<String> parts = custom_cmd_edit->get_text().strip_edges().split(" ", false);
		if (parts.is_empty()) {
			status_label->set_text("Enter a custom ACP command.");
			return;
		}
		cmd = parts[0];
		for (int i = 1; i < parts.size(); i++) {
			args.push_back(parts[i]);
		}
	}

	const String root = ProjectSettings::get_singleton() ? ProjectSettings::get_singleton()->globalize_path("res://") : "";
	Error err = client->start_agent(cmd, args, root);
	if (err != OK) {
		status_label->set_text(vformat("Failed to spawn '%s' (err %d).", cmd, int(err)));
		return;
	}
	connect_btn->set_text("Disconnect");
	status_label->set_text("Initializing ACP...");
}

void JustAACPAgentDock::_on_new_session_pressed() {
#if defined(MODULE_AI_CONTEXT_ENABLED) && defined(MODULE_LLAMA_CPP_ENABLED)
	if (local_mode_connected && local_ai_context.is_valid()) {
		local_ai_context->clear_history();
		if (transcript) {
			transcript->clear();
		}
		status_label->set_text("Local LLM Ready (history cleared)");
		return;
	}
#endif
	if (client && client->is_initialized()) {
		client->send_session_new();
		status_label->set_text("Starting new ACP session...");
	}
}

void JustAACPAgentDock::_on_cancel_pressed() {
#if defined(MODULE_AI_CONTEXT_ENABLED) && defined(MODULE_LLAMA_CPP_ENABLED)
	if (local_mode_connected && local_bridge) {
		local_bridge->interrupt();
		return;
	}
#endif
	if (client && client->is_connected_to_agent()) {
		client->send_session_cancel();
		_append_transcript("\n[color=orange][Cancelled][/color]\n");
	}
}

void JustAACPAgentDock::_on_send_pressed() {
#if defined(MODULE_AI_CONTEXT_ENABLED) && defined(MODULE_LLAMA_CPP_ENABLED)
	if (local_mode_connected && local_bridge) {
		const String text = prompt_input->get_text().strip_edges();
		if (text.is_empty()) {
			return;
		}
		prompt_input->set_text("");
		_append_transcript("\n[b][color=#66b3ff]You:[/color][/b] " + text + "\n[b][color=#7ce38b]Local LLM:[/color][/b] ");
		status_label->set_text("Generating...");
		local_bridge->submit_user_text(text);
		return;
	}
#endif
	if (!client || client->get_session_id().is_empty()) {
		return;
	}
	const String text = prompt_input->get_text().strip_edges();
	if (text.is_empty()) {
		return;
	}
	prompt_input->set_text("");
	_append_transcript("\n[b][color=#66b3ff]You:[/color][/b] " + text + "\n[b][color=#7ce38b]Agent:[/color][/b] ");
	client->send_session_prompt(text);
}

void JustAACPAgentDock::_on_mode_selected(int p_index) {
	if (!client || client->get_session_id().is_empty()) {
		return;
	}
	const String mode_id = mode_option->get_item_text(p_index);
	client->send_session_set_mode(mode_id);
}

void JustAACPAgentDock::_on_slash_selected(int p_index) {
	if (p_index <= 0) {
		return;
	}
	const String cmd = slash_option->get_item_text(p_index);
	prompt_input->set_text(cmd + " ");
	slash_option->select(0);
}

void JustAACPAgentDock::_on_config_option_selected(int p_index, const String &p_config_id, OptionButton *p_btn) {
	if (!client || !p_btn || client->get_session_id().is_empty()) {
		return;
	}
	const String val = String(p_btn->get_item_metadata(p_index));
	client->send_session_set_config_option(p_config_id, val);
}

void JustAACPAgentDock::_on_connected() {
	status_label->set_text("Connected; initializing...");
}

void JustAACPAgentDock::_on_initialized(const Dictionary &p_info) {
	(void)p_info;
	status_label->set_text("Initialized; creating session...");
	new_session_btn->set_disabled(false);
}

void JustAACPAgentDock::_on_disconnected(const String &p_reason) {
	connect_btn->set_text("Connect");
	status_label->set_text("Disconnected: " + p_reason);
	send_btn->set_disabled(true);
	new_session_btn->set_disabled(true);
	cancel_btn->set_disabled(true);
	mode_option->set_disabled(true);
}

void JustAACPAgentDock::_on_session_ready(const String &p_session_id, const Dictionary &p_details) {
	(void)p_details;
	status_label->set_text("Session: " + p_session_id);
	send_btn->set_disabled(false);
	cancel_btn->set_disabled(false);
	mode_option->set_disabled(false);
	_append_transcript("\n[color=gray]--- Session " + p_session_id + " ready ---[/color]\n");
}

void JustAACPAgentDock::_on_agent_message_chunk(const String &p_text) {
	_append_transcript(p_text);
}

void JustAACPAgentDock::_on_agent_thought_chunk(const String &p_text) {
	_append_transcript("[color=gray][i]" + p_text + "[/i][/color]");
}

void JustAACPAgentDock::_on_tool_call_updated(const Dictionary &p_tool_call) {
	const String title = String(p_tool_call.get("title", p_tool_call.get("toolCallId", "tool")));
	const String status = String(p_tool_call.get("status", "in_progress"));
	_append_transcript(vformat("\n[color=#e5c07b][tool] %s (%s)[/color]\n", title, status));
	Array content = p_tool_call.get("content", Array());
	for (int i = 0; i < content.size(); i++) {
		if (content[i].get_type() == Variant::DICTIONARY) {
			const Dictionary item = content[i];
			if (String(item.get("type", "")) == "diff") {
				_append_transcript(vformat("[color=#98c379][diff] %s[/color]\n", String(item.get("path", ""))));
			}
		}
	}
}

void JustAACPAgentDock::_on_plan_updated(const Array &p_entries) {
	while (plan_box->get_child_count() > 0) {
		Node *c = plan_box->get_child(0);
		plan_box->remove_child(c);
		c->queue_free();
	}
	for (int i = 0; i < p_entries.size(); i++) {
		if (p_entries[i].get_type() != Variant::DICTIONARY) {
			continue;
		}
		const Dictionary entry = p_entries[i];
		Label *lbl = memnew(Label);
		lbl->set_text(vformat("[%s] %s", String(entry.get("status", "pending")), String(entry.get("content", ""))));
		plan_box->add_child(lbl);
	}
}

void JustAACPAgentDock::_on_commands_updated(const Array &p_commands) {
	slash_option->clear();
	slash_option->add_item("Slash command...", 0);
	for (int i = 0; i < p_commands.size(); i++) {
		if (p_commands[i].get_type() == Variant::DICTIONARY) {
			const Dictionary c = p_commands[i];
			String name = String(c.get("name", ""));
			if (!name.begins_with("/")) {
				name = "/" + name;
			}
			slash_option->add_item(name);
		}
	}
}

void JustAACPAgentDock::_on_mode_updated(const String &p_mode_id) {
	for (int i = 0; i < mode_option->get_item_count(); i++) {
		if (mode_option->get_item_text(i) == p_mode_id) {
			mode_option->select(i);
			return;
		}
	}
	mode_option->add_item(p_mode_id);
	mode_option->select(mode_option->get_item_count() - 1);
}

void JustAACPAgentDock::_on_config_options_updated(const Array &p_options) {
	while (config_bar->get_child_count() > 0) {
		Node *c = config_bar->get_child(0);
		config_bar->remove_child(c);
		c->queue_free();
	}
	for (int i = 0; i < p_options.size(); i++) {
		if (p_options[i].get_type() != Variant::DICTIONARY) {
			continue;
		}
		const Dictionary opt = p_options[i];
		const String cid = String(opt.get("id", ""));
		const String cname = String(opt.get("name", cid));
		const String current = String(opt.get("currentValue", ""));
		Array choices = opt.get("options", Array());
		if (cid.is_empty() || choices.is_empty()) {
			continue;
		}
		Label *lbl = memnew(Label);
		lbl->set_text(cname + ":");
		config_bar->add_child(lbl);
		OptionButton *btn = memnew(OptionButton);
		int selected_idx = 0;
		for (int j = 0; j < choices.size(); j++) {
			if (choices[j].get_type() == Variant::DICTIONARY) {
				const Dictionary ch = choices[j];
				const String val = String(ch.get("value", ""));
				btn->add_item(String(ch.get("name", val)), j);
				btn->set_item_metadata(j, val);
				if (val == current) {
					selected_idx = j;
				}
			}
		}
		btn->select(selected_idx);
		btn->connect("item_selected", callable_mp(this, &JustAACPAgentDock::_on_config_option_selected).bind(cid, btn));
		config_bar->add_child(btn);
	}
}

void JustAACPAgentDock::_on_usage_updated(const Dictionary &p_usage) {
	const int used = int(p_usage.get("used", 0));
	const int size = int(p_usage.get("size", 0));
	if (size > 0) {
		usage_label->set_text(vformat("%d / %d tok", used, size));
	} else {
		usage_label->set_text(vformat("%d tok", used));
	}
}

void JustAACPAgentDock::_on_prompt_completed(const Dictionary &p_result) {
	const String reason = String(p_result.get("stopReason", "end_turn"));
	_append_transcript(vformat("\n[color=gray](%s)[/color]\n", reason));
}

void JustAACPAgentDock::_on_permission_requested(const Variant &p_req_id, const Dictionary &p_params) {
	PanelContainer *card = memnew(PanelContainer);
	VBoxContainer *inner = memnew(VBoxContainer);
	card->add_child(inner);

	const Dictionary tc = p_params.get("toolCall", Dictionary());
	Label *title = memnew(Label);
	title->set_text("Permission requested: " + String(tc.get("title", "Tool call")));
	inner->add_child(title);

	HBoxContainer *btns = memnew(HBoxContainer);
	inner->add_child(btns);

	Array opts = p_params.get("options", Array());
	if (opts.is_empty()) {
		Button *allow = memnew(Button);
		allow->set_text("Allow Once");
		allow->connect("pressed", callable_mp(this, &JustAACPAgentDock::_on_permission_decision).bind(p_req_id, String("selected"), String("allow_once"), card));
		btns->add_child(allow);

		Button *deny = memnew(Button);
		deny->set_text("Reject");
		deny->connect("pressed", callable_mp(this, &JustAACPAgentDock::_on_permission_decision).bind(p_req_id, String("cancelled"), String(), card));
		btns->add_child(deny);
	} else {
		for (int i = 0; i < opts.size(); i++) {
			if (opts[i].get_type() != Variant::DICTIONARY) {
				continue;
			}
			const Dictionary o = opts[i];
			const String oid = String(o.get("optionId", ""));
			const String oname = String(o.get("name", oid));
			Button *b = memnew(Button);
			b->set_text(oname);
			b->connect("pressed", callable_mp(this, &JustAACPAgentDock::_on_permission_decision).bind(p_req_id, String("selected"), oid, card));
			btns->add_child(b);
		}
	}
	cards_box->add_child(card);
}

void JustAACPAgentDock::_on_elicitation_requested(const Variant &p_req_id, const Dictionary &p_params) {
	PanelContainer *card = memnew(PanelContainer);
	VBoxContainer *inner = memnew(VBoxContainer);
	card->add_child(inner);

	Label *msg = memnew(Label);
	msg->set_text("Agent input requested: " + String(p_params.get("message", "Confirm action")));
	inner->add_child(msg);

	HBoxContainer *btns = memnew(HBoxContainer);
	inner->add_child(btns);

	Button *accept = memnew(Button);
	accept->set_text("Accept");
	accept->connect("pressed", callable_mp(this, &JustAACPAgentDock::_on_elicitation_decision).bind(p_req_id, String("accept"), card));
	btns->add_child(accept);

	Button *decline = memnew(Button);
	decline->set_text("Decline");
	decline->connect("pressed", callable_mp(this, &JustAACPAgentDock::_on_elicitation_decision).bind(p_req_id, String("decline"), card));
	btns->add_child(decline);

	cards_box->add_child(card);
}

void JustAACPAgentDock::_on_permission_decision(const Variant &p_req_id, const String &p_outcome, const String &p_option_id, Node *p_card) {
	if (client) {
		client->respond_permission(p_req_id, p_outcome, p_option_id);
	}
	if (p_card) {
		p_card->queue_free();
	}
}

void JustAACPAgentDock::_on_elicitation_decision(const Variant &p_req_id, const String &p_action, Node *p_card) {
	if (client) {
		client->respond_elicitation(p_req_id, p_action);
	}
	if (p_card) {
		p_card->queue_free();
	}
}

void JustAACPAgentDock::_on_stderr_received(const String &p_line) {
	_append_transcript("[color=#888888]" + p_line + "[/color]\n");
}

void JustAACPAgentDock::_on_protocol_error(const String &p_message) {
	_append_transcript("\n[color=#e06c75][ACP Error] " + p_message + "[/color]\n");
}

#endif
