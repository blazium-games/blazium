/**************************************************************************/
/*  justaacp_agent_dock.h                                                 */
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

#pragma once

#ifdef TOOLS_ENABLED

#include "justaacp_client.h"

#include "scene/gui/box_container.h"
#include "scene/gui/button.h"
#include "scene/gui/check_box.h"
#include "scene/gui/label.h"
#include "scene/gui/line_edit.h"

#include "modules/modules_enabled.gen.h"

#if defined(MODULE_AI_CONTEXT_ENABLED) && defined(MODULE_LLAMA_CPP_ENABLED)
#include "modules/ai_context/ai_agent_bridge.h"
#include "modules/ai_context/ai_context.h"
#include "modules/llama_cpp/llama_cpp_model.h"
#include "modules/llama_cpp/llama_cpp_session.h"
#endif
#include "scene/gui/option_button.h"
#include "scene/gui/rich_text_label.h"
#include "scene/gui/scroll_container.h"
#include "scene/gui/text_edit.h"

class JustAACPAgentDock : public VBoxContainer {
	GDCLASS(JustAACPAgentDock, VBoxContainer);

private:
	JustAACPClient *client = nullptr;

	OptionButton *preset_option = nullptr;
	LineEdit *custom_cmd_edit = nullptr;
	LineEdit *local_model_edit = nullptr;
	CheckBox *speak_replies_check = nullptr;
	Button *connect_btn = nullptr;
	Button *new_session_btn = nullptr;
	Button *cancel_btn = nullptr;

#if defined(MODULE_AI_CONTEXT_ENABLED) && defined(MODULE_LLAMA_CPP_ENABLED)
	bool local_mode_connected = false;
	Ref<AIContext> local_ai_context;
	Ref<LlamaCppModel> local_llama_model;
	LlamaCppSession *local_llama_session = nullptr;
	AIAgentBridge *local_bridge = nullptr;

	void _disconnect_local_ai();
	void _on_local_token(int64_t p_request_id, const String &p_token);
	void _on_local_turn_completed(int64_t p_request_id, const String &p_user_text, const String &p_assistant_text, const Dictionary &p_stats);
	void _on_local_turn_failed(int64_t p_request_id, const String &p_error);
	void _on_local_interrupted();
	void _on_speak_replies_toggled(bool p_pressed);
#endif

	OptionButton *mode_option = nullptr;
	HBoxContainer *config_bar = nullptr;
	Label *status_label = nullptr;
	Label *usage_label = nullptr;

	RichTextLabel *transcript = nullptr;
	VBoxContainer *plan_box = nullptr;
	VBoxContainer *cards_box = nullptr;

	OptionButton *slash_option = nullptr;
	TextEdit *prompt_input = nullptr;
	Button *send_btn = nullptr;

	void _append_transcript(const String &p_bbcode);
	void _on_preset_changed(int p_index);
	void _on_connect_pressed();
	void _on_new_session_pressed();
	void _on_cancel_pressed();
	void _on_send_pressed();
	void _on_mode_selected(int p_index);
	void _on_slash_selected(int p_index);
	void _on_config_option_selected(int p_index, const String &p_config_id, OptionButton *p_btn);

	void _on_connected();
	void _on_initialized(const Dictionary &p_info);
	void _on_disconnected(const String &p_reason);
	void _on_session_ready(const String &p_session_id, const Dictionary &p_details);
	void _on_agent_message_chunk(const String &p_text);
	void _on_agent_thought_chunk(const String &p_text);
	void _on_tool_call_updated(const Dictionary &p_tool_call);
	void _on_plan_updated(const Array &p_entries);
	void _on_commands_updated(const Array &p_commands);
	void _on_mode_updated(const String &p_mode_id);
	void _on_config_options_updated(const Array &p_options);
	void _on_usage_updated(const Dictionary &p_usage);
	void _on_prompt_completed(const Dictionary &p_result);
	void _on_permission_requested(const Variant &p_req_id, const Dictionary &p_params);
	void _on_elicitation_requested(const Variant &p_req_id, const Dictionary &p_params);
	void _on_stderr_received(const String &p_line);
	void _on_protocol_error(const String &p_message);

	void _on_permission_decision(const Variant &p_req_id, const String &p_outcome, const String &p_option_id, Node *p_card);
	void _on_elicitation_decision(const Variant &p_req_id, const String &p_action, Node *p_card);

protected:
	static void _bind_methods();

public:
	JustAACPClient *get_client() const { return client; }
	Object *get_local_bridge() const;
	void attach_local_tts(Object *p_tts);
	void attach_local_asr(Object *p_asr);

	JustAACPAgentDock();
	~JustAACPAgentDock();
};

#endif
