/**************************************************************************/
/*  justamcp_analytics_tools.h                                            */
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

#include "core/string/ustring.h"
#include "core/variant/dictionary.h"

// Local-only editor MCP tools for game analytics:
// - analytics_status: report module/plugin presence, IDs, consent, template support, local queue size
// - analytics_configure: update project analytics settings with UndoRedo support
// - analytics_find_events: scan local scripts for analytics event calls and compare with definitions
// - analytics_watch: read recorded events locally from the running game / queue before they are sent
//
// None of these tools perform outbound network requests or send project code/events anywhere.
class JustAMCPAnalyticsTools {
public:
	static bool handles(const String &p_tool_name);
	static Dictionary execute(const String &p_tool_name, const Dictionary &p_args);

	static Dictionary analytics_status(const Dictionary &p_args);
	static Dictionary analytics_configure(const Dictionary &p_args);
	static Dictionary analytics_find_events(const Dictionary &p_args);
	static Dictionary analytics_watch(const Dictionary &p_args);

	static bool can_undo_configure();
	static bool undo_last_configure();
	static void clear_local_undo_history();
};

#endif
