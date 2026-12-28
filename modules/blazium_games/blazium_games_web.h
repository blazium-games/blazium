/**************************************************************************/
/*  blazium_games_web.h                                                   */
/**************************************************************************/
/*                         This file is part of:                          */
/*                            BLAZIUM ENGINE                              */
/*                          https://blazium.app                           */
/**************************************************************************/
/* Copyright (c) 2024-present Blazium Engine contributors.                */
/* Copyright (c) 2014-present Godot Engine contributors (see AUTHORS.md). */
/* Copyright (c) 2007-2014 Juan Linietsky, Ariel Manzur.                  */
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

#include "core/string/ustring.h"
#include "core/variant/array.h"
#include "core/variant/dictionary.h"

// Web builds talk to window.Blazium on the play page. Desktop builds never enter this path.
namespace BlaziumGamesWeb {
bool active();
bool host_present();
// The version of the web SDK on the page. Empty when there is none.
String host_version();
// The play session that the page's analytics gives its events. It says nothing about the player's choice.
String session_id();
// Tests stand a function in for the page. It returns the call's id. Null removes it.
using FakeHost = int (*)(const String &p_method, const String &p_params_json);
void set_fake_host(FakeHost p_host, const String &p_version, const String &p_session = String());
// The page always answers later, so the answer to this fake call is there from now on.
void fake_reply(int p_id, const Dictionary &p_reply);
// Starts a call the page answers later. Returns 0 when there is no page.
bool listen_for_lobby();
void stop_lobby_events();
Array take_lobby_events();
void fake_lobby_event(const String &p_name, const Dictionary &p_data);
int start_call(const String &p_method, const String &p_params_json);
// Hands out the answer of start_call once. Returns false while the page has not answered.
bool take_reply(int p_id, Dictionary &r_reply);
Dictionary request_token(const String &p_audience);
Dictionary refused(const String &p_code, const String &p_message = String());
} //namespace BlaziumGamesWeb
