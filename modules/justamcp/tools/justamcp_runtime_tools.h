/**************************************************************************/
/*  justamcp_runtime_tools.h                                              */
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

#include "core/object/class_db.h"
#include "core/object/object.h"

class JustAMCPEditorPlugin;

class JustAMCPRuntimeTools : public Object {
	GDCLASS(JustAMCPRuntimeTools, Object);

	JustAMCPEditorPlugin *editor_plugin = nullptr;

	bool _recording_video = false;
	int _recorded_frames = 0;
	String _current_recording_dir;

	void _disconnect_recording();

	Vector<String> _console_buffer;

protected:
	static void _bind_methods();

public:
	void _on_process_frame();
	void set_editor_plugin(JustAMCPEditorPlugin *p_plugin) { editor_plugin = p_plugin; }

	Dictionary runtime_execute_gdscript(const Dictionary &p_args);
	Dictionary runtime_signal_emit(const Dictionary &p_args);
	Dictionary runtime_capture_output(const Dictionary &p_args);
	Dictionary runtime_compare_screenshots(const Dictionary &p_args);
	Dictionary runtime_record_video(const Dictionary &p_args);
	Dictionary execute_tool(const String &p_tool_name, const Dictionary &p_args);

	JustAMCPRuntimeTools() {}
	~JustAMCPRuntimeTools() {}
};
