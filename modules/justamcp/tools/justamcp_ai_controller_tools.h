/**************************************************************************/
/*  justamcp_ai_controller_tools.h                                        */
/**************************************************************************/
/*                         This file is part of:                          */
/*                             BLAZIUM ENGINE                             */
/*                          https://blazium.app                           */
/**************************************************************************/

#pragma once

#ifdef TOOLS_ENABLED

#include "core/object/class_db.h"
#include "core/object/object.h"

class JustAMCPAIControllerTools : public Object {
	GDCLASS(JustAMCPAIControllerTools, Object);

protected:
	static void _bind_methods();

	Dictionary _make_error(const String &p_message) const;
	String _normalize_tool_name(const String &p_tool_name) const;

public:
	static Array get_tool_schemas(bool p_register_only = false, bool p_ignore_settings = false, bool p_include_disabled_tools = false);
	Array provide_tool_schemas(bool p_register_only = false, bool p_ignore_settings = false, bool p_include_disabled_tools = false);
	Dictionary execute_tool(const String &p_tool_name, const Dictionary &p_args);

	JustAMCPAIControllerTools();
	~JustAMCPAIControllerTools();
};

#endif
