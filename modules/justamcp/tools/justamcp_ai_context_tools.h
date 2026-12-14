/**************************************************************************/
/*  justamcp_ai_context_tools.h                                           */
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
#include "core/object/ref_counted.h"

#include "modules/modules_enabled.gen.h"

#ifdef MODULE_AI_CONTEXT_ENABLED
#include "modules/ai_context/ai_memory_store.h"
#include "modules/ai_context/ai_vision_serializer.h"
#endif

class JustAMCPAIContextTools : public Object {
	GDCLASS(JustAMCPAIContextTools, Object);

#ifdef MODULE_AI_CONTEXT_ENABLED
	Ref<AIMemoryStore> shared_memory;
	Ref<AIVisionSerializer> shared_vision;
#endif

protected:
	static void _bind_methods();

	Dictionary _make_error(const String &p_message) const;
	String _normalize_tool_name(const String &p_tool_name) const;

public:
	static Array get_tool_schemas(bool p_register_only = false, bool p_ignore_settings = false, bool p_include_disabled_tools = false);
	Array provide_tool_schemas(bool p_register_only = false, bool p_ignore_settings = false, bool p_include_disabled_tools = false);
	Dictionary execute_tool(const String &p_tool_name, const Dictionary &p_args);

	JustAMCPAIContextTools();
	~JustAMCPAIContextTools();
};

#endif
