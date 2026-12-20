/**************************************************************************/
/*  justaacp_client.h                                                     */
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

#include "core/io/file_access.h"
#include "core/object/object.h"
#include "core/os/mutex.h"
#include "core/os/os.h"
#include "core/os/thread.h"
#include "core/templates/hash_map.h"
#include "core/variant/array.h"
#include "core/variant/dictionary.h"

#include <atomic>

class JustAACPClient : public Object {
	GDCLASS(JustAACPClient, Object);

public:
	struct TerminalSession {
		String id;
		ProcessID pid = 0;
		Ref<FileAccess> stdio;
		Ref<FileAccess> stderr_pipe;
		String output_buffer;
		bool exited = false;
		int exit_code = 0;
		int max_bytes = 1048576;
	};

private:
	ProcessID agent_pid = 0;
	Ref<FileAccess> agent_stdio;
	Ref<FileAccess> agent_stderr;
	Thread reader_thread;
	Thread stderr_thread;
	std::atomic<bool> stop_requested{ false };
	bool connected = false;
	bool initialized = false;

	Mutex write_mutex;
	int64_t next_request_id = 1;
	String active_session_id;
	String workspace_root;
	String current_mode;
	Dictionary agent_capabilities;
	Array available_commands;
	Array config_options;
	HashMap<int64_t, String> pending_requests;
	HashMap<String, TerminalSession> terminals;
	int64_t next_terminal_id = 1;

	// Captured outbound messages for headless testing when no subprocess is attached.
	Array test_outbound_messages;
	bool capture_outbound_for_tests = false;

	void _read_agent_stream(bool p_stderr);
	static void _stdout_reader_func(void *p_userdata);
	static void _stderr_reader_func(void *p_userdata);

	void _on_json_rpc_message(const Dictionary &p_msg);
	void _on_stderr_line(const String &p_line);
	void _on_process_disconnected(const String &p_reason);

	bool _send_json_line(const Dictionary &p_msg);
	int64_t _send_request(const String &p_method, const Dictionary &p_params);
	void _send_notification(const String &p_method, const Dictionary &p_params);
	void _send_response(const Variant &p_id, const Variant &p_result);
	void _send_error(const Variant &p_id, int p_code, const String &p_message);

	void _handle_response(const Dictionary &p_msg);
	void _handle_agent_request(const Dictionary &p_msg);
	void _handle_session_update(const Dictionary &p_params);

	Dictionary _handle_fs_read(const Dictionary &p_params, int &r_err_code, String &r_err_msg);
	Dictionary _handle_fs_write(const Dictionary &p_params, int &r_err_code, String &r_err_msg);
	Dictionary _handle_terminal_create(const Dictionary &p_params, int &r_err_code, String &r_err_msg);
	Dictionary _handle_terminal_output(const Dictionary &p_params, int &r_err_code, String &r_err_msg);
	Dictionary _handle_terminal_wait(const Dictionary &p_params, int &r_err_code, String &r_err_msg);
	Dictionary _handle_terminal_kill(const Dictionary &p_params, int &r_err_code, String &r_err_msg);
	Dictionary _handle_terminal_release(const Dictionary &p_params, int &r_err_code, String &r_err_msg);

	void _poll_terminal_output(TerminalSession &r_term);

protected:
	static void _bind_methods();

public:
	Error start_agent(const String &p_command, const PackedStringArray &p_args, const String &p_workspace_root);
	void stop_agent();
	bool is_connected_to_agent() const { return connected; }
	bool is_initialized() const { return initialized; }
	String get_session_id() const { return active_session_id; }
	String get_current_mode() const { return current_mode; }
	Array get_available_commands() const { return available_commands; }
	Array get_config_options() const { return config_options; }

	void set_workspace_root(const String &p_root) { workspace_root = p_root; }
	String get_workspace_root() const { return workspace_root; }

	int64_t send_initialize();
	int64_t send_session_new(const String &p_cwd = "");
	int64_t send_session_load(const String &p_session_id, const String &p_cwd = "");
	int64_t send_session_list();
	int64_t send_session_prompt(const String &p_text);
	void send_session_cancel();
	int64_t send_session_set_mode(const String &p_mode_id);
	int64_t send_session_set_config_option(const String &p_config_id, const String &p_value);

	void respond_permission(const Variant &p_request_id, const String &p_outcome, const String &p_option_id = "");
	void respond_elicitation(const Variant &p_request_id, const String &p_action, const Dictionary &p_content = Dictionary());

	Dictionary build_session_new_params(const String &p_cwd) const;
	static Dictionary get_local_ai_capabilities();
	void handle_incoming_message(const Dictionary &p_msg);

	void set_capture_outbound_for_tests(bool p_enable) { capture_outbound_for_tests = p_enable; }
	Array take_test_outbound_messages();

	JustAACPClient();
	~JustAACPClient();
};

#endif
