/**************************************************************************/
/*  blazium_games_connect.h                                               */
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
#include "core/templates/safe_refcount.h"
#include "core/variant/variant.h"

// Sign-in used when the process is not a play page and the native library is
// not loaded. A desktop build opens the login socket. A build with no socket
// uses the HTTPS poll. The page host never reaches this code.
Dictionary blazium_connect_start(const String &p_game_uid);
Dictionary blazium_connect_state();
void blazium_connect_pump();
Dictionary blazium_connect_cancel();
Dictionary blazium_connect_logout();
String blazium_connect_export();
Dictionary blazium_connect_restore(const String &p_token, const String &p_game_uid = String());
bool blazium_connect_signed_in();
String blazium_connect_game_uid();
Dictionary blazium_connect_api(const String &p_method, const String &p_path, const String &p_body);
// Gives the answer to a token request the form of the library: token, expires_at and expires_in at the
// top, or a code and a text. The service puts them in "data" and in "error".
Dictionary blazium_connect_token_answer(const Dictionary &p_answer);
// The access token of the player signed in here, or "".
String blazium_connect_jwt();
// Says who is signed in here without naming the account, or "" for nobody. It is the same after a new sign-in.
String blazium_connect_owner();
// Sends a body that is already built to api.blazium.online. It touches no sign-in state, so a
// worker thread may run it. It stops early when p_cancel is set.
Dictionary blazium_connect_upload(const String &p_path, const Vector<String> &p_headers, const PackedByteArray &p_body, uint64_t p_timeout_ms, const SafeFlag &p_cancel);
// Opens the lobby socket with the game JWT and sends one addon envelope.
// op is game_action, chat_lobby, or get_data.
Dictionary blazium_connect_lobby(const String &p_op, const String &p_payload_json, const String &p_lobby_id);
