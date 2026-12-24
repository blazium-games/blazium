/**************************************************************************/
/*  telemetry_consent.cpp                                                 */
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

#include "telemetry_consent.h"

#include "core/config/app_identity.h"
#include "core/config/project_settings.h"
#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "core/io/json.h"
#include "core/os/mutex.h"
#include "core/os/os.h"

namespace {

Mutex g_consent_mutex;
bool g_loaded = false;
String g_loaded_path;
bool g_has_saved = false;
TelemetryConsent::State g_states[4] = {
	TelemetryConsent::STATE_UNSET,
	TelemetryConsent::STATE_UNSET,
	TelemetryConsent::STATE_UNSET,
	TelemetryConsent::STATE_UNSET,
};
bool g_has_restricted_override = false;
bool g_restricted_override = false;

int _category_index(const String &p_category) {
	const String c = p_category.strip_edges().to_lower();
	if (c == TelemetryConsent::CATEGORY_CRASHES) {
		return 0;
	}
	if (c == TelemetryConsent::CATEGORY_ERRORS) {
		return 1;
	}
	if (c == TelemetryConsent::CATEGORY_PERFORMANCE) {
		return 2;
	}
	if (c == TelemetryConsent::CATEGORY_USAGE) {
		return 3;
	}
	return -1;
}

bool _env_truthy(const String &p_name) {
	if (!OS::get_singleton() || !OS::get_singleton()->has_environment(p_name)) {
		return false;
	}
	const String v = OS::get_singleton()->get_environment(p_name).strip_edges().to_lower();
	return v == "1" || v == "true" || v == "yes";
}

bool _has_cmdline_flag(const String &p_flag) {
	if (!OS::get_singleton()) {
		return false;
	}
	const List<String> args = OS::get_singleton()->get_cmdline_args();
	for (const String &arg : args) {
		if (arg == p_flag) {
			return true;
		}
	}
	return false;
}

String _resolve_consent_path_unlocked() {
	if (OS::get_singleton()) {
		if (OS::get_singleton()->has_environment("BLAZIUM_TELEMETRY_CONSENT_PATH")) {
			const String env_path = OS::get_singleton()->get_environment("BLAZIUM_TELEMETRY_CONSENT_PATH").strip_edges();
			if (!env_path.is_empty()) {
				return env_path;
			}
		}
		if (OS::get_singleton()->has_environment("BLAZIUM_ANALYTICS_QUEUE_DIR")) {
			const String queue_dir = OS::get_singleton()->get_environment("BLAZIUM_ANALYTICS_QUEUE_DIR").strip_edges();
			if (!queue_dir.is_empty()) {
				return queue_dir.path_join("telemetry_consent.json");
			}
		}
		const String user_dir = OS::get_singleton()->get_user_data_dir();
		if (!user_dir.is_empty()) {
			return user_dir.path_join("telemetry_consent.json");
		}
	}
	return String();
}

void _ensure_loaded_unlocked() {
	const String path = _resolve_consent_path_unlocked();
	if (g_loaded && g_loaded_path == path) {
		return;
	}
	g_loaded = true;
	g_loaded_path = path;
	g_has_saved = false;
	for (int i = 0; i < 4; i++) {
		g_states[i] = TelemetryConsent::STATE_UNSET;
	}
	if (path.is_empty() || !FileAccess::exists(path)) {
		return;
	}
	const String text = FileAccess::get_file_as_string(path);
	if (text.strip_edges().is_empty()) {
		return;
	}
	const Variant parsed = JSON::parse_string(text);
	if (parsed.get_type() != Variant::DICTIONARY) {
		return;
	}
	const Dictionary data = parsed;
	const char *keys[4] = {
		TelemetryConsent::CATEGORY_CRASHES,
		TelemetryConsent::CATEGORY_ERRORS,
		TelemetryConsent::CATEGORY_PERFORMANCE,
		TelemetryConsent::CATEGORY_USAGE,
	};
	for (int i = 0; i < 4; i++) {
		if (data.has(keys[i])) {
			const Variant val = data[keys[i]];
			if (val.get_type() == Variant::BOOL) {
				g_states[i] = bool(val) ? TelemetryConsent::STATE_ACCEPTED : TelemetryConsent::STATE_DECLINED;
			} else {
				g_states[i] = TelemetryConsent::parse_state(String(val));
			}
			if (g_states[i] != TelemetryConsent::STATE_UNSET) {
				g_has_saved = true;
			}
		}
	}
	if (data.has("decided") && bool(data["decided"])) {
		g_has_saved = true;
	}
}

Error _save_unlocked() {
	const String path = _resolve_consent_path_unlocked();
	if (path.is_empty()) {
		return ERR_UNCONFIGURED;
	}
	const String base = path.get_base_dir();
	if (!base.is_empty()) {
		const Error mk = DirAccess::make_dir_recursive_absolute(base);
		if (mk != OK && mk != ERR_ALREADY_EXISTS) {
			return mk;
		}
	}
	Dictionary data;
	data["version"] = 1;
	data["decided"] = g_has_saved;
	data[TelemetryConsent::CATEGORY_CRASHES] = TelemetryConsent::state_to_string(g_states[0]);
	data[TelemetryConsent::CATEGORY_ERRORS] = TelemetryConsent::state_to_string(g_states[1]);
	data[TelemetryConsent::CATEGORY_PERFORMANCE] = TelemetryConsent::state_to_string(g_states[2]);
	data[TelemetryConsent::CATEGORY_USAGE] = TelemetryConsent::state_to_string(g_states[3]);

	const String tmp = path + ".tmp";
	Ref<FileAccess> file = FileAccess::open(tmp, FileAccess::WRITE);
	if (file.is_null()) {
		return ERR_CANT_CREATE;
	}
	file->store_string(JSON::stringify(data, "\t", false) + "\n");
	file->flush();
	const Error err = file->get_error();
	file->close();
	if (err != OK) {
		DirAccess::remove_absolute(tmp);
		return err;
	}
	if (DirAccess::rename_absolute(tmp, path) != OK) {
		// Fall back to direct write if rename across an existing file fails on the platform.
		Ref<FileAccess> direct = FileAccess::open(path, FileAccess::WRITE);
		DirAccess::remove_absolute(tmp);
		if (direct.is_null()) {
			return ERR_FILE_CANT_WRITE;
		}
		direct->store_string(JSON::stringify(data, "\t", false) + "\n");
		direct->flush();
		const Error derr = direct->get_error();
		direct->close();
		if (derr != OK) {
			return derr;
		}
	}
	g_loaded = true;
	g_loaded_path = path;
	return OK;
}

TelemetryConsent::State _override_for_category(int p_index) {
	if (p_index == 3) {
		const TelemetryConsent::State cli = TelemetryConsent::parse_state(AppIdentity::cmdline_equals_value("--analytics="));
		if (cli != TelemetryConsent::STATE_UNSET) {
			return cli;
		}
		if (OS::get_singleton() && OS::get_singleton()->has_environment("BLAZIUM_ANALYTICS_CONSENT")) {
			const TelemetryConsent::State env = TelemetryConsent::parse_state(OS::get_singleton()->get_environment("BLAZIUM_ANALYTICS_CONSENT"));
			if (env != TelemetryConsent::STATE_UNSET) {
				return env;
			}
		}
	} else if (p_index == 0) {
		if (_has_cmdline_flag("--no-crash-reporter")) {
			return TelemetryConsent::STATE_DECLINED;
		}
		if (OS::get_singleton() && OS::get_singleton()->has_environment("BLAZIUM_CRASH_REPORTER_ENABLED")) {
			const TelemetryConsent::State env = TelemetryConsent::parse_state(OS::get_singleton()->get_environment("BLAZIUM_CRASH_REPORTER_ENABLED"));
			if (env == TelemetryConsent::STATE_DECLINED) {
				return TelemetryConsent::STATE_DECLINED;
			}
		}
	}
	return TelemetryConsent::STATE_UNSET;
}

} // namespace

bool TelemetryConsent::is_valid_category(const String &p_category) {
	return _category_index(p_category) >= 0;
}

TelemetryConsent::State TelemetryConsent::parse_state(const String &p_value) {
	const String v = p_value.strip_edges().to_lower();
	if (v == "accepted" || v == "accept" || v == "1" || v == "true" || v == "yes") {
		return STATE_ACCEPTED;
	}
	if (v == "declined" || v == "decline" || v == "0" || v == "false" || v == "no") {
		return STATE_DECLINED;
	}
	return STATE_UNSET;
}

String TelemetryConsent::state_to_string(State p_state) {
	switch (p_state) {
		case STATE_ACCEPTED:
			return "accepted";
		case STATE_DECLINED:
			return "declined";
		default:
			return "unset";
	}
}

String TelemetryConsent::consent_file_path() {
	MutexLock lock(g_consent_mutex);
	return _resolve_consent_path_unlocked();
}

void TelemetryConsent::reload() {
	MutexLock lock(g_consent_mutex);
	g_loaded = false;
	g_loaded_path = String();
	_ensure_loaded_unlocked();
}

void TelemetryConsent::clear_runtime_cache() {
	MutexLock lock(g_consent_mutex);
	g_loaded = false;
	g_loaded_path = String();
	g_has_saved = false;
	for (int i = 0; i < 4; i++) {
		g_states[i] = STATE_UNSET;
	}
	g_has_restricted_override = false;
	g_restricted_override = false;
}

bool TelemetryConsent::has_saved_choice() {
	MutexLock lock(g_consent_mutex);
	_ensure_loaded_unlocked();
	return g_has_saved;
}

TelemetryConsent::State TelemetryConsent::get_category(const String &p_category) {
	const int idx = _category_index(p_category);
	if (idx < 0) {
		return STATE_UNSET;
	}
	if (is_restricted_session()) {
		return STATE_DECLINED;
	}
	const State ov = _override_for_category(idx);
	if (ov != STATE_UNSET) {
		return ov;
	}
	MutexLock lock(g_consent_mutex);
	_ensure_loaded_unlocked();
	return g_states[idx];
}

String TelemetryConsent::get_category_string(const String &p_category) {
	return state_to_string(get_category(p_category));
}

Error TelemetryConsent::set_category(const String &p_category, State p_state) {
	const int idx = _category_index(p_category);
	if (idx < 0) {
		return ERR_INVALID_PARAMETER;
	}
	MutexLock lock(g_consent_mutex);
	_ensure_loaded_unlocked();
	g_states[idx] = p_state;
	if (p_state != STATE_UNSET) {
		g_has_saved = true;
	}
	return _save_unlocked();
}

Error TelemetryConsent::set_choices(const Dictionary &p_choices) {
	MutexLock lock(g_consent_mutex);
	_ensure_loaded_unlocked();
	bool changed = false;
	const Array keys = p_choices.keys();
	for (int i = 0; i < keys.size(); i++) {
		const String key = String(keys[i]);
		const int idx = _category_index(key);
		if (idx < 0) {
			return ERR_INVALID_PARAMETER;
		}
		const Variant val = p_choices[key];
		State next = STATE_UNSET;
		if (val.get_type() == Variant::BOOL) {
			next = bool(val) ? STATE_ACCEPTED : STATE_DECLINED;
		} else {
			next = parse_state(String(val));
		}
		g_states[idx] = next;
		changed = true;
	}
	if (!changed) {
		return ERR_INVALID_PARAMETER;
	}
	g_has_saved = true;
	return _save_unlocked();
}

Dictionary TelemetryConsent::get_choices() {
	Dictionary out;
	out[CATEGORY_CRASHES] = get_category_string(CATEGORY_CRASHES);
	out[CATEGORY_ERRORS] = get_category_string(CATEGORY_ERRORS);
	out[CATEGORY_PERFORMANCE] = get_category_string(CATEGORY_PERFORMANCE);
	out[CATEGORY_USAGE] = get_category_string(CATEGORY_USAGE);
	out["decided"] = has_saved_choice();
	out["restricted"] = is_restricted_session();
	out["version"] = 1;
	return out;
}

void TelemetryConsent::set_restricted_session(bool p_restricted) {
	MutexLock lock(g_consent_mutex);
	g_has_restricted_override = true;
	g_restricted_override = p_restricted;
}

bool TelemetryConsent::is_restricted_session() {
	{
		MutexLock lock(g_consent_mutex);
		if (g_has_restricted_override) {
			return g_restricted_override;
		}
	}
	if (_has_cmdline_flag("--school-project") || _has_cmdline_flag("--child-session")) {
		return true;
	}
	if (_env_truthy("BLAZIUM_SCHOOL_PROJECT") || _env_truthy("BLAZIUM_CHILD_SESSION")) {
		return true;
	}
	if (ProjectSettings::get_singleton() && ProjectSettings::get_singleton()->has_setting("application/analytics/school_project") &&
			bool(GLOBAL_GET("application/analytics/school_project"))) {
		return true;
	}
	return false;
}

bool TelemetryConsent::is_category_allowed(const String &p_category, bool p_require_consent) {
	if (!is_valid_category(p_category) || is_restricted_session()) {
		return false;
	}
	const State st = get_category(p_category);
	if (st == STATE_DECLINED) {
		return false;
	}
	if (p_require_consent) {
		return st == STATE_ACCEPTED;
	}
	return true;
}
