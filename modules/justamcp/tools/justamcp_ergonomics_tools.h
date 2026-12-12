/**************************************************************************/
/*  justamcp_ergonomics_tools.h                                           */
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

#include "core/object/class_db.h"
#include "core/object/object.h"
#include "core/variant/dictionary.h"

class JustAMCPEditorPlugin;

class JustAMCPErgonomicsTools : public Object {
	GDCLASS(JustAMCPErgonomicsTools, Object);

private:
	JustAMCPEditorPlugin *editor_plugin = nullptr;

protected:
	static void _bind_methods();

public:
	static constexpr int64_t MAX_INLINE_FILE_BYTES = 32 * 1024 * 1024;

	void set_editor_plugin(JustAMCPEditorPlugin *p_plugin) { editor_plugin = p_plugin; }

	Dictionary execute_tool(const String &p_tool_name, const Dictionary &p_args);

	Dictionary node_find(const Dictionary &p_args);
	Dictionary node_fit_shape(const Dictionary &p_args);
	Dictionary node_generate_collision(const Dictionary &p_args);
	Dictionary project_shader_global_list(const Dictionary &p_args);
	Dictionary project_shader_global_get(const Dictionary &p_args);
	Dictionary project_shader_global_set(const Dictionary &p_args);
	Dictionary project_shader_global_remove(const Dictionary &p_args);
	Dictionary project_shader_global_clear(const Dictionary &p_args);
	Dictionary resource_inspect(const Dictionary &p_args);
	Dictionary script_outline(const Dictionary &p_args);
	Dictionary scene_reload(const Dictionary &p_args);
	Dictionary scene_extract(const Dictionary &p_args);
	Dictionary ui_build(const Dictionary &p_args);
	Dictionary animation_preset(const Dictionary &p_args);
	Dictionary animation_tween(const Dictionary &p_args);
	Dictionary file_send(const Dictionary &p_args);
	Dictionary file_get(const Dictionary &p_args);

	JustAMCPErgonomicsTools() {}
	~JustAMCPErgonomicsTools() {}
};

#endif
