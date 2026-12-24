/**************************************************************************/
/*  blazium_games_analytics.h                                             */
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
#include "core/variant/dictionary.h"

// What the player allows, and how it is written for the library and for the play page.
namespace BlaziumGamesAnalytics {
enum Category {
	USAGE = 1,
	ERRORS = 2,
	CRASHES = 4,
	PERFORMANCE = 8,
	ALL = 15,
};

// Reads {"usage": bool, "errors": bool, "crashes": bool, "performance": bool}. Only true accepts. Any other
// value declines. False means the text was not understood, and then every choice in r_choices is declined.
bool parse_consent(const String &p_json, Dictionary &r_choices, String &r_error);
// The categories the engine's saved choice and project settings allow now.
int allowed();
Dictionary consent_dictionary(int p_allowed);
// An empty text is an object without fields.
bool parse_fields(const String &p_json, Dictionary &r_fields);
// The web SDK has the analytics calls from version 1.2.0.
bool web_version_has_analytics(const String &p_version);
} //namespace BlaziumGamesAnalytics
