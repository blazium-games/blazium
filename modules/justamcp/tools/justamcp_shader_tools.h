/**************************************************************************/
/*  justamcp_shader_tools.h                                               */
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
#include "scene/main/node.h"

class JustAMCPEditorPlugin;

class JustAMCPShaderTools : public Object {
	GDCLASS(JustAMCPShaderTools, Object);

private:
	JustAMCPEditorPlugin *editor_plugin = nullptr;
	Node *_find_node_by_path(const String &p_path);

public:
	void set_editor_plugin(JustAMCPEditorPlugin *p_plugin) { editor_plugin = p_plugin; }

	Dictionary execute_tool(const String &p_tool_name, const Dictionary &p_args);

	Dictionary create_shader(const Dictionary &p_params);
	Dictionary read_shader(const Dictionary &p_params);
	Dictionary edit_shader(const Dictionary &p_params);
	Dictionary assign_shader_material(const Dictionary &p_params);
	Dictionary set_shader_param(const Dictionary &p_params);
	Dictionary get_shader_params(const Dictionary &p_params);
	Dictionary validate_shader(const Dictionary &p_params);
	Dictionary visual_shader_edit(const Dictionary &p_params);

	static bool validate_shader_code(const String &p_code, bool p_is_include, String &r_error_text, int &r_error_line);

	JustAMCPShaderTools();
	~JustAMCPShaderTools();
};

#endif
