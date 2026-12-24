/**************************************************************************/
/*  justamcp_skill_dialog.h                                               */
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

#include "scene/gui/box_container.h"
#include "scene/gui/button.h"
#include "scene/gui/dialogs.h"
#include "scene/gui/label.h"
#include "scene/gui/option_button.h"
#include "scene/gui/scroll_container.h"
#include "scene/gui/text_edit.h"

class JustAMCPMcpSetupDialog : public AcceptDialog {
	GDCLASS(JustAMCPMcpSetupDialog, AcceptDialog);

private:
	String target_agent;
	OptionButton *transport_option = nullptr;
	OptionButton *scope_option = nullptr;
	Label *status_label = nullptr;
	TextEdit *output_preview = nullptr;
	Button *apply_button = nullptr;
	Button *remove_button = nullptr;

	void _on_apply_pressed();
	void _on_remove_pressed();
	void _run_cli_async(const PackedStringArray &p_args, const String &p_action_label);
	void _on_cli_finished(const Dictionary &p_result);

protected:
	static void _bind_methods();

public:
	void open_for_agent(const String &p_agent_id, const String &p_default_scope);

	JustAMCPMcpSetupDialog();
};

class JustAMCPSkillDialog : public AcceptDialog {
	GDCLASS(JustAMCPSkillDialog, AcceptDialog);

private:
	OptionButton *scope_option = nullptr;
	OptionButton *interface_option = nullptr;
	Button *refresh_button = nullptr;
	Label *status_label = nullptr;
	VBoxContainer *rows_container = nullptr;
	TextEdit *fallback_box = nullptr;
	JustAMCPMcpSetupDialog *mcp_setup_dialog = nullptr;
	bool busy = false;

	String _selected_scope() const;
	String _selected_interface() const;
	void _set_busy(bool p_busy, const String &p_message);
	void _run_cli_async(const PackedStringArray &p_args, const String &p_op);
	void _on_cli_finished(const Dictionary &p_result);
	void _populate_rows(const Array &p_agents);

	void _on_refresh_pressed();
	void _on_option_changed(int p_index);
	void _on_install_agent(const String &p_agent_id);
	void _on_remove_agent(const String &p_agent_id);
	void _on_configure_mcp(const String &p_agent_id);

protected:
	static void _bind_methods();

public:
	static String resolve_cli_binary();
	static Dictionary run_skill_cli_sync(const PackedStringArray &p_args);
	void refresh_agents();

	JustAMCPSkillDialog();
};

#endif
