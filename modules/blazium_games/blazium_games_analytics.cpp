/**************************************************************************/
/*  blazium_games_analytics.cpp                                           */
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

#include "blazium_games_analytics.h"

#include "core/config/project_settings.h"
#include "core/config/telemetry_consent.h"
#include "core/io/json.h"

struct ConsentName {
	int category;
	const char *name;
	const char *setting;
};

static const ConsentName consent_names[] = {
	{ BlaziumGamesAnalytics::USAGE, TelemetryConsent::CATEGORY_USAGE, "application/analytics/require_user_consent" },
	{ BlaziumGamesAnalytics::ERRORS, TelemetryConsent::CATEGORY_ERRORS, "application/crash_reporter/require_user_consent" },
	{ BlaziumGamesAnalytics::CRASHES, TelemetryConsent::CATEGORY_CRASHES, "application/crash_reporter/require_user_consent" },
	{ BlaziumGamesAnalytics::PERFORMANCE, TelemetryConsent::CATEGORY_PERFORMANCE, "application/analytics/require_user_consent" },
};

static bool parse_object(const String &p_json, Dictionary &r_object) {
	Ref<JSON> json;
	json.instantiate();
	if (json->parse(p_json) != OK || json->get_data().get_type() != Variant::DICTIONARY) {
		return false;
	}
	r_object = json->get_data();
	return true;
}

bool BlaziumGamesAnalytics::parse_consent(const String &p_json, Dictionary &r_choices, String &r_error) {
	r_choices = consent_dictionary(0);
	r_error = String();
	Dictionary given;
	if (!parse_object(p_json, given) || given.is_empty()) {
		r_error = "choices_json must be a JSON object with usage, errors, crashes or performance";
		return false;
	}
	Dictionary choices;
	const Array keys = given.keys();
	for (int i = 0; i < keys.size(); i++) {
		const String key = keys[i];
		if (!r_choices.has(key)) {
			r_error = "unknown consent choice \"" + key + "\", use usage, errors, crashes or performance";
			return false;
		}
		const Variant value = given[keys[i]];
		choices[key] = value.get_type() == Variant::BOOL && bool(value);
	}
	r_choices = choices;
	return true;
}

int BlaziumGamesAnalytics::allowed() {
	int out = 0;
	ProjectSettings *settings = ProjectSettings::get_singleton();
	for (const ConsentName &entry : consent_names) {
		const bool required = settings == nullptr || !settings->has_setting(entry.setting) || bool(settings->get_setting_with_override(entry.setting));
		if (TelemetryConsent::is_category_allowed(entry.name, required)) {
			out |= entry.category;
		}
	}
	return out;
}

Dictionary BlaziumGamesAnalytics::consent_dictionary(int p_allowed) {
	Dictionary out;
	for (const ConsentName &entry : consent_names) {
		out[entry.name] = (p_allowed & entry.category) != 0;
	}
	return out;
}

bool BlaziumGamesAnalytics::parse_fields(const String &p_json, Dictionary &r_fields) {
	r_fields = Dictionary();
	return p_json.strip_edges().is_empty() || parse_object(p_json, r_fields);
}

bool BlaziumGamesAnalytics::web_version_has_analytics(const String &p_version) {
	const PackedStringArray parts = p_version.split(".");
	if (parts.size() < 2 || !parts[0].is_valid_int() || !parts[1].is_valid_int()) {
		return false;
	}
	const int major = parts[0].to_int();
	return major > 1 || (major == 1 && parts[1].to_int() >= 2);
}
