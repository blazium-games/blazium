/**************************************************************************/
/*  justamcp_prompt_autowork_topics.cpp                                   */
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

#include "justamcp_prompt_autowork_topics.h"

void JustAMCPPromptAutoworkTopic::_bind_methods() {
}

JustAMCPPromptAutoworkTopic::JustAMCPPromptAutoworkTopic(const String &p_name, const String &p_title, const String &p_body) {
	topic_name = p_name;
	topic_title = p_title;
	topic_body = p_body;
}

Dictionary JustAMCPPromptAutoworkTopic::get_prompt() const {
	Dictionary result;
	result["name"] = topic_name;
	result["title"] = topic_title;
	result["description"] = topic_title + ". Read blazium://guide/autowork.";
	result["arguments"] = Array();
	return result;
}

Dictionary JustAMCPPromptAutoworkTopic::get_messages(const Dictionary &p_args) {
	(void)p_args;
	Dictionary result;
	result["description"] = topic_title;
	Array messages;
	messages.push_back(_make_text_message(topic_body));
	messages.push_back(_make_resource_message("blazium://guide/autowork"));
	result["messages"] = messages;
	return result;
}

Dictionary JustAMCPPromptAutoworkTopic::complete(const Dictionary &p_argument) {
	(void)p_argument;
	return _make_empty_completion();
}

#endif
