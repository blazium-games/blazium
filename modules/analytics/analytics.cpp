/**************************************************************************/
/*  analytics.cpp                                                         */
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

#include "analytics.h"

#include "analytics_http.h"
#include "analytics_queue.h"

#include "core/config/app_identity.h"
#include "core/config/engine.h"
#include "core/config/project_settings.h"
#include "core/config/telemetry_consent.h"
#include "core/crypto/crypto_core.h"
#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "core/io/json.h"
#include "core/object/class_db.h"
#include "core/os/os.h"
#include "core/os/time.h"
#include "core/version.h"
#include "servers/display/display_server.h"

#include "modules/modules_enabled.gen.h"

#include <cstring>

#ifdef MODULE_CRASH_REPORTER_ENABLED
#include "modules/crash_reporter/crash_reporter.h"
#endif

#if defined(USE_BREAKPAD) && defined(MODULE_CRASH_REPORTER_ENABLED)
#include "modules/crash_reporter/breakpad_linuxbsd_windows.h"
#endif

#ifdef TOOLS_ENABLED
#include "editor/file_system/editor_paths.h"
#include "editor/settings/editor_settings.h"
#endif

#ifndef ANALYTICS_EDITOR_APP_ID
#define ANALYTICS_EDITOR_APP_ID ""
#endif
#ifndef ANALYTICS_EDITOR_BUILD_ID
#define ANALYTICS_EDITOR_BUILD_ID ""
#endif
#ifndef ANALYTICS_EDITOR_BUILD_CHANNEL
#define ANALYTICS_EDITOR_BUILD_CHANNEL ""
#endif
#ifndef ANALYTICS_EDITOR_ENDPOINT
#define ANALYTICS_EDITOR_ENDPOINT ""
#endif
#ifndef ANALYTICS_TEMPLATE_APP_ID
#define ANALYTICS_TEMPLATE_APP_ID ""
#endif
#ifndef ANALYTICS_TEMPLATE_BUILD_ID
#define ANALYTICS_TEMPLATE_BUILD_ID ""
#endif
#ifndef ANALYTICS_TEMPLATE_ENDPOINT
#define ANALYTICS_TEMPLATE_ENDPOINT ""
#endif

Analytics *Analytics::singleton = nullptr;

Analytics *Analytics::get_singleton() {
	return singleton;
}

static String _make_session_id() {
	uint8_t bytes[16];
	if (CryptoCore::generate_random(bytes, sizeof(bytes)) != OK) {
		return String();
	}
	return String::hex_encode_buffer(bytes, sizeof(bytes));
}

Analytics::Analytics() {
	singleton = this;
	session_id = _make_session_id();
	session_start_msec = OS::get_singleton() ? OS::get_singleton()->get_ticks_msec() : 0;
}

Analytics::~Analytics() {
	if (singleton == this) {
		singleton = nullptr;
	}
}

String Analytics::_cmdline_value(const String &p_prefix) const {
	if (!OS::get_singleton()) {
		return String();
	}
	List<String> args = OS::get_singleton()->get_cmdline_args();
	for (const String &arg : args) {
		if (arg.begins_with(p_prefix)) {
			return arg.substr(p_prefix.length());
		}
	}
	return String();
}

String Analytics::_env(const String &p_name) const {
	if (!OS::get_singleton() || !OS::get_singleton()->has_environment(p_name)) {
		return String();
	}
	return OS::get_singleton()->get_environment(p_name);
}

Analytics::Consent Analytics::_parse_consent(const String &p_value) const {
	const String v = p_value.strip_edges().to_lower();
	if (v == "accepted" || v == "accept" || v == "1" || v == "true" || v == "yes") {
		return CONSENT_ACCEPTED;
	}
	if (v == "declined" || v == "decline" || v == "0" || v == "false" || v == "no") {
		return CONSENT_DECLINED;
	}
	return CONSENT_UNSET;
}

bool Analytics::_parse_bool_env(const String &p_value, bool p_fallback) const {
	const String v = p_value.strip_edges().to_lower();
	if (v == "1" || v == "true" || v == "yes") {
		return true;
	}
	if (v == "0" || v == "false" || v == "no") {
		return false;
	}
	return p_fallback;
}

String Analytics::_setting_string(const String &p_key, const String &p_fallback) const {
	if (ProjectSettings::get_singleton() && ProjectSettings::get_singleton()->has_setting(p_key)) {
		return String(GLOBAL_GET(p_key));
	}
	return p_fallback;
}

bool Analytics::_setting_bool(const String &p_key, bool p_fallback) const {
	if (ProjectSettings::get_singleton() && ProjectSettings::get_singleton()->has_setting(p_key)) {
		return bool(GLOBAL_GET(p_key));
	}
	return p_fallback;
}

bool Analytics::_is_editor_context() const {
#ifdef TOOLS_ENABLED
	return Engine::get_singleton() && Engine::get_singleton()->is_editor_hint();
#else
	return false;
#endif
}

static bool _is_performance_event(const String &p_event) {
	return p_event.begins_with("perf_") || p_event == "performance_sample" || p_event == "frame_metrics";
}

bool Analytics::_can_queue() const {
#ifdef ANALYTICS_ENABLED
	if (_is_editor_context()) {
		if (get_endpoint().strip_edges().is_empty()) {
			return false;
		}
		return get_consent() == "accepted";
	}
	if (!_setting_bool("application/analytics/enabled", false) || is_restricted_session()) {
		return false;
	}
	return is_category_allowed(TelemetryConsent::CATEGORY_USAGE);
#else
	return false;
#endif
}

bool Analytics::_can_queue_event(const String &p_event) const {
#ifdef ANALYTICS_ENABLED
	if (p_event.is_empty()) {
		return false;
	}
	if (_is_editor_context()) {
		return _can_queue();
	}
	if (!_setting_bool("application/analytics/enabled", false) || is_restricted_session()) {
		return false;
	}
	if (_is_performance_event(p_event)) {
		return is_category_allowed(TelemetryConsent::CATEGORY_PERFORMANCE);
	}
	if (p_event == "crash") {
		return is_category_allowed(TelemetryConsent::CATEGORY_USAGE) && is_category_allowed(TelemetryConsent::CATEGORY_CRASHES);
	}
	return is_category_allowed(TelemetryConsent::CATEGORY_USAGE);
#else
	(void)p_event;
	return false;
#endif
}

void Analytics::_warn_consent_setting_if_needed() const {
	if (_setting_bool("application/analytics/enabled", false) && !_setting_bool("application/analytics/require_user_consent", true)) {
		WARN_PRINT("Analytics: application/analytics/require_user_consent is false in this project. Enable it before release so telemetry is not stored or sent before the player chooses.");
	}
}

void Analytics::_apply_consent_side_effects() {
	const bool usage_allowed = _is_editor_context() ? (get_consent() == "accepted") : is_category_allowed(TelemetryConsent::CATEGORY_USAGE);
	const bool perf_allowed = _is_editor_context() ? (get_consent() == "accepted") : is_category_allowed(TelemetryConsent::CATEGORY_PERFORMANCE);
	const bool crashes_allowed = _is_editor_context() ? true : is_category_allowed(TelemetryConsent::CATEGORY_CRASHES);
	if (!usage_allowed) {
		user_id = String();
		user_properties.clear();
#if defined(USE_BREAKPAD) && defined(MODULE_CRASH_REPORTER_ENABLED)
		breakpad_cache_health(nullptr, nullptr);
#endif
		const String dir = get_queue_directory();
		if (!dir.is_empty()) {
			for (const char *name : { "pending_crash.json", "install_id" }) {
				const String path = dir.path_join(name);
				if (FileAccess::exists(path)) {
					DirAccess::remove_absolute(path);
				}
			}
			if (!perf_allowed) {
				AnalyticsQueue::clear(dir);
			} else if (FileAccess::exists(AnalyticsQueue::events_path(dir))) {
				const TypedArray<Dictionary> pending = AnalyticsQueue::load(dir);
				TypedArray<Dictionary> keep;
				for (int i = 0; i < pending.size(); i++) {
					const Dictionary row = pending[i];
					if (_is_performance_event(String(row.get("event", String())))) {
						keep.push_back(row);
					}
				}
				AnalyticsQueue::replace(dir, keep);
			}
		}
		session_id = _make_session_id();
		session_start_sent = false;
	} else {
		if (!perf_allowed) {
			const String dir = get_queue_directory();
			if (!dir.is_empty() && FileAccess::exists(AnalyticsQueue::events_path(dir))) {
				const TypedArray<Dictionary> pending = AnalyticsQueue::load(dir);
				TypedArray<Dictionary> keep;
				for (int i = 0; i < pending.size(); i++) {
					const Dictionary row = pending[i];
					if (!_is_performance_event(String(row.get("event", String())))) {
						keep.push_back(row);
					}
				}
				if (keep.size() != pending.size()) {
					AnalyticsQueue::replace(dir, keep);
				}
			}
		}
		if (!crashes_allowed) {
#if defined(USE_BREAKPAD) && defined(MODULE_CRASH_REPORTER_ENABLED)
			breakpad_cache_health(nullptr, nullptr);
#endif
			const String dir = get_queue_directory();
			if (!dir.is_empty()) {
				const String marker = dir.path_join("pending_crash.json");
				if (FileAccess::exists(marker)) {
					DirAccess::remove_absolute(marker);
				}
			}
		} else {
			_prepare_crash_event();
		}
	}
#ifdef MODULE_CRASH_REPORTER_ENABLED
	if (CrashReporter::get_singleton()) {
		CrashReporter::get_singleton()->apply_telemetry_consent();
	}
#endif
}

String Analytics::_iso_timestamp() const {
	if (!Time::get_singleton()) {
		return String();
	}
	return Time::get_singleton()->get_datetime_string_from_system(true, false) + "Z";
}

String Analytics::_size_string(const Size2i &p_size) const {
	return vformat("%dx%d", p_size.x, p_size.y);
}

void Analytics::_attach_editor_context(Dictionary &r_props) const {
	if (!OS::get_singleton()) {
		return;
	}
	r_props["os_name"] = OS::get_singleton()->get_name();
	const String os_version = OS::get_singleton()->get_version();
	if (!os_version.is_empty()) {
		r_props["os_version"] = os_version;
	}
	if (Engine::get_singleton()) {
		r_props["arch"] = Engine::get_singleton()->get_architecture_name();
	}
	const String dist = OS::get_singleton()->get_distribution_name();
	if (!dist.is_empty()) {
		r_props["distribution"] = dist;
	}
	r_props["locale"] = OS::get_singleton()->get_locale();
	if (DisplayServer::get_singleton() && DisplayServer::get_singleton()->get_screen_count() > 0) {
		r_props["display_server"] = DisplayServer::get_singleton()->get_name();
		r_props["screen_count"] = DisplayServer::get_singleton()->get_screen_count();
		r_props["primary_screen_size"] = _size_string(DisplayServer::get_singleton()->screen_get_size(0));
		r_props["hi_dpi"] = DisplayServer::get_singleton()->screen_get_scale(0) > 1.0f;
	}
	r_props["editor_video_driver"] = OS::get_singleton()->get_current_rendering_driver_name();
	r_props["renderer"] = OS::get_singleton()->get_current_rendering_method();
#ifdef REAL_T_IS_DOUBLE
	r_props["precision"] = "double";
#else
	r_props["precision"] = "float";
#endif
}

void Analytics::_attach_game_context(Dictionary &r_props) const {
	if (!OS::get_singleton()) {
		return;
	}
	r_props["os_name"] = OS::get_singleton()->get_name();
	if (Engine::get_singleton()) {
		r_props["arch"] = Engine::get_singleton()->get_architecture_name();
	}
	r_props["locale"] = OS::get_singleton()->get_locale();
	if (DisplayServer::get_singleton()) {
		r_props["display_server"] = DisplayServer::get_singleton()->get_name();
		if (DisplayServer::get_singleton()->get_screen_count() > 0) {
			r_props["screen_size"] = _size_string(DisplayServer::get_singleton()->screen_get_size(0));
		}
		if (DisplayServer::get_singleton()->get_window_list().size() > 0) {
			r_props["window_size"] = _size_string(DisplayServer::get_singleton()->window_get_size());
		}
	}
	const String renderer = OS::get_singleton()->get_current_rendering_method();
	if (!renderer.is_empty()) {
		r_props["renderer"] = renderer;
	}
}

Dictionary Analytics::_build_event(const String &p_event, const Dictionary &p_properties) const {
	Dictionary ev;
	ev["app_id"] = get_app_id();
	ev["build_id"] = get_build_id();
	ev["app_version"] = get_app_version();
	ev["build_channel"] = get_build_channel();
	ev["engine_version"] = String(GODOT_VERSION_FULL_NAME);
	ev["session_id"] = session_id;
	const bool anonymous = is_anonymous();
	ev["anonymous"] = anonymous;
	if (_install_health_enabled()) {
		// The raw install ID is added only to the outgoing request, never
		// stored in the queue or included in a crash report.
		ev["_install_health"] = true;
		ev["os"] = OS::get_singleton()->get_name();
		ev["arch"] = Engine::get_singleton()->get_architecture_name();
		const String channel = get_build_channel();
		ev["channel"] = channel == "release" ? "stable" : (channel == "prerelease" ? "beta" : channel);
	}
	if (p_event == "session_end") {
		ev["seconds"] = CLAMP(int(p_properties.get("seconds", p_properties.get("session_sec", 0))), 0, 86400);
	} else if ((p_event == "boot_ok" || p_event == "first_input") && p_properties.has("ms")) {
		ev["ms"] = CLAMP(int(p_properties["ms"]), 0, 600000);
	}
	ev["event"] = p_event;
	ev["timestamp"] = _iso_timestamp();
	Dictionary props = p_properties.duplicate();
	if (!anonymous) {
		if (!user_id.is_empty()) {
			props["user_id"] = user_id;
		}
		const Array keys = user_properties.keys();
		for (int i = 0; i < keys.size(); i++) {
			props[keys[i]] = user_properties[keys[i]];
		}
	} else {
		props.erase("user_id");
		props.erase("device_uid");
	}
	props.erase("install_id");
	props.erase("device_uid");
	ev["properties"] = props;
	return ev;
}

void Analytics::_enqueue(const String &p_event, const Dictionary &p_properties, bool p_editor_context) {
	if (!_can_queue_event(p_event)) {
		return;
	}
	Dictionary props = p_properties.duplicate();
	if (p_editor_context) {
		_attach_editor_context(props);
	} else {
		_attach_game_context(props);
	}
	if (!_is_performance_event(p_event) && _install_health_enabled() && _install_id().is_empty()) {
		return;
	}
	const Error err = AnalyticsQueue::append(get_queue_directory(), _build_event(p_event, props));
	if (err != OK) {
		WARN_PRINT(vformat("Analytics: failed to queue event '%s' (%d).", p_event, err));
	}
}

void Analytics::report_user_data_dir_ready() {
	if (shutdown_notified || session_start_sent || _is_editor_context()) {
		return;
	}
	TelemetryConsent::reload();
	_prepare_crash_event();
	if (_can_queue()) {
		_enqueue("session_start", Dictionary(), false);
		session_start_sent = true;
	}
}

void Analytics::notify_editor_ready() {
#ifdef TOOLS_ENABLED
	if (shutdown_notified || editor_launched_sent || !_is_editor_context()) {
		return;
	}
	_warn_consent_setting_if_needed();
	if (_can_queue()) {
		_enqueue("editor_launched", Dictionary(), true);
		editor_launched_sent = true;
	}
#endif
}

void Analytics::notify_shutdown() {
	if (shutdown_notified) {
		return;
	}
	shutdown_notified = true;
	const double session_sec = OS::get_singleton() ? (double)(OS::get_singleton()->get_ticks_msec() - session_start_msec) / 1000.0 : 0.0;
	Dictionary props;
	props["session_sec"] = session_sec;
	if (editor_launched_sent) {
		_enqueue("editor_session_ended", props, true);
	}
	if (session_start_sent) {
		_enqueue("session_end", props, false);
	}
}

bool Analytics::is_available() const {
	return true;
}

bool Analytics::is_enabled() const {
	return _can_queue();
}

String Analytics::get_consent() const {
	if (is_restricted_session()) {
		return "declined";
	}
	const Consent cli = _parse_consent(_cmdline_value("--analytics="));
	if (cli != CONSENT_UNSET) {
		return cli == CONSENT_ACCEPTED ? "accepted" : "declined";
	}
	const Consent env = _parse_consent(_env("BLAZIUM_ANALYTICS_CONSENT"));
	if (env != CONSENT_UNSET) {
		return env == CONSENT_ACCEPTED ? "accepted" : "declined";
	}
#ifdef TOOLS_ENABLED
	if (_is_editor_context()) {
		if (has_consent_override) {
			if (consent_override == CONSENT_ACCEPTED) {
				return "accepted";
			}
			if (consent_override == CONSENT_DECLINED) {
				return "declined";
			}
		}
		if (EditorSettings::get_singleton() && EditorSettings::get_singleton()->has_setting("blazium/analytics/consent")) {
			const Consent persisted = _parse_consent(String(EditorSettings::get_singleton()->get_setting("blazium/analytics/consent")));
			if (persisted == CONSENT_ACCEPTED) {
				return "accepted";
			}
			if (persisted == CONSENT_DECLINED) {
				return "declined";
			}
		}
		return "unset";
	}
#endif
	const String persisted = TelemetryConsent::get_category_string(TelemetryConsent::CATEGORY_USAGE);
	if (persisted != "unset") {
		return persisted;
	}
	if (has_consent_override) {
		if (consent_override == CONSENT_ACCEPTED) {
			return "accepted";
		}
		if (consent_override == CONSENT_DECLINED) {
			return "declined";
		}
	}
	return "unset";
}

void Analytics::set_consent(bool p_accepted) {
#ifdef TOOLS_ENABLED
	if (_is_editor_context()) {
		has_consent_override = true;
		consent_override = p_accepted ? CONSENT_ACCEPTED : CONSENT_DECLINED;
		if (EditorSettings::get_singleton()) {
			EditorSettings::get_singleton()->set_setting("blazium/analytics/consent", p_accepted ? "accepted" : "declined");
		}
		_apply_consent_side_effects();
		emit_signal(SNAME("consent_changed"), get_telemetry_consent());
		return;
	}
#endif
	has_consent_override = false;
	const Error err = TelemetryConsent::set_category(TelemetryConsent::CATEGORY_USAGE, p_accepted ? TelemetryConsent::STATE_ACCEPTED : TelemetryConsent::STATE_DECLINED);
	if (err != OK) {
		has_consent_override = true;
		consent_override = p_accepted ? CONSENT_ACCEPTED : CONSENT_DECLINED;
	}
	_apply_consent_side_effects();
	emit_signal(SNAME("consent_changed"), get_telemetry_consent());
}

Dictionary Analytics::get_telemetry_consent() const {
	Dictionary out = TelemetryConsent::get_choices();
	out[TelemetryConsent::CATEGORY_USAGE] = get_consent();
	return out;
}

Error Analytics::set_telemetry_consent(const Dictionary &p_choices) {
	has_consent_override = false;
	const Error err = TelemetryConsent::set_choices(p_choices);
	if (err != OK) {
		return err;
	}
#ifdef TOOLS_ENABLED
	if (_is_editor_context() && p_choices.has(TelemetryConsent::CATEGORY_USAGE) && EditorSettings::get_singleton()) {
		EditorSettings::get_singleton()->set_setting("blazium/analytics/consent", TelemetryConsent::get_category_string(TelemetryConsent::CATEGORY_USAGE));
	}
#endif
	_apply_consent_side_effects();
	emit_signal(SNAME("consent_changed"), get_telemetry_consent());
	return OK;
}

String Analytics::get_category_consent(const String &p_category) const {
	const String key = p_category.strip_edges().to_lower();
	if (key == TelemetryConsent::CATEGORY_USAGE) {
		return get_consent();
	}
	return TelemetryConsent::get_category_string(key);
}

Error Analytics::set_category_consent(const String &p_category, bool p_accepted) {
	const String key = p_category.strip_edges().to_lower();
	if (!TelemetryConsent::is_valid_category(key)) {
		return ERR_INVALID_PARAMETER;
	}
	Dictionary patch;
	patch[key] = p_accepted;
	return set_telemetry_consent(patch);
}

bool Analytics::has_consent_choice() const {
	return TelemetryConsent::has_saved_choice();
}

bool Analytics::is_category_allowed(const String &p_category) const {
	const String key = p_category.strip_edges().to_lower();
	if (!TelemetryConsent::is_valid_category(key) || is_restricted_session()) {
		return false;
	}
	bool require_consent = true;
	if (key == TelemetryConsent::CATEGORY_CRASHES || key == TelemetryConsent::CATEGORY_ERRORS) {
		require_consent = _setting_bool("application/crash_reporter/require_user_consent", true);
	} else {
		require_consent = _setting_bool("application/analytics/require_user_consent", true);
	}
	if (key == TelemetryConsent::CATEGORY_USAGE) {
		const String state = get_consent();
		if (state == "declined") {
			return false;
		}
		return require_consent ? (state == "accepted") : true;
	}
	return TelemetryConsent::is_category_allowed(key, require_consent);
}

void Analytics::set_restricted_session(bool p_restricted) {
	TelemetryConsent::set_restricted_session(p_restricted);
	_apply_consent_side_effects();
	emit_signal(SNAME("consent_changed"), get_telemetry_consent());
}

bool Analytics::is_restricted_session() const {
	return TelemetryConsent::is_restricted_session();
}

void Analytics::reload_consent() {
	has_consent_override = false;
	consent_override = CONSENT_UNSET;
	TelemetryConsent::reload();
	_apply_consent_side_effects();
}

bool Analytics::is_anonymous() const {
	const String mode = _cmdline_value("--analytics-mode=").strip_edges().to_lower();
	if (mode == "anonymous") {
		return true;
	}
	if (mode == "identified") {
		return false;
	}
	const String env = _env("BLAZIUM_ANALYTICS_ANONYMOUS");
	if (!env.is_empty()) {
		return _parse_bool_env(env, true);
	}
	if (has_anonymous_override) {
		return anonymous_override;
	}
#ifdef TOOLS_ENABLED
	if (_is_editor_context() && EditorSettings::get_singleton() && EditorSettings::get_singleton()->has_setting("blazium/analytics/anonymous")) {
		return bool(EditorSettings::get_singleton()->get_setting("blazium/analytics/anonymous"));
	}
#endif
	return _setting_bool("application/analytics/anonymous", true);
}

void Analytics::set_anonymous(bool p_anonymous) {
	has_anonymous_override = true;
	anonymous_override = p_anonymous;
	_prepare_crash_event();
#ifdef TOOLS_ENABLED
	if (_is_editor_context() && EditorSettings::get_singleton()) {
		EditorSettings::get_singleton()->set_setting("blazium/analytics/anonymous", p_anonymous);
	}
#endif
}

String Analytics::get_app_id() const {
#ifdef TOOLS_ENABLED
	if (_is_editor_context()) {
		const String baked = String(ANALYTICS_EDITOR_APP_ID).strip_edges();
		return baked.is_empty() ? AppIdentity::editor_fallback_app_id() : baked;
	}
#endif
	return AppIdentity::resolve_app_id(String(ANALYTICS_TEMPLATE_APP_ID), _setting_string("application/config/name", String()));
}

String Analytics::get_build_id() const {
#ifdef TOOLS_ENABLED
	if (_is_editor_context()) {
		const String baked = String(ANALYTICS_EDITOR_BUILD_ID).strip_edges();
		return baked.is_empty() ? AppIdentity::editor_fallback_build_id() : baked;
	}
#endif
	return AppIdentity::resolve_build_id(String(ANALYTICS_TEMPLATE_BUILD_ID), _setting_string("application/config/version", String()));
}

String Analytics::get_app_version() const {
#ifdef TOOLS_ENABLED
	if (_is_editor_context()) {
		return String(GODOT_VERSION_FULL_NAME);
	}
#endif
	const String project_version = _setting_string("application/analytics/app_version", String());
	if (!project_version.is_empty()) {
		return project_version;
	}
	return _setting_string("application/config/version", String());
}

String Analytics::get_build_channel() const {
#ifdef TOOLS_ENABLED
	if (_is_editor_context()) {
		const String baked = String(ANALYTICS_EDITOR_BUILD_CHANNEL);
		return baked.is_empty() ? String("dev") : baked;
	}
#endif
	return _setting_string("application/analytics/build_channel", "release");
}

String Analytics::get_device_uid() const {
	// Compatibility accessor. Analytics never requests a hardware identifier.
	return String();
}

String Analytics::get_install_id() const {
	if (!_install_health_enabled()) {
		return String();
	}
	const String dir = get_queue_directory();
	if (dir.is_empty()) {
		return String();
	}
	const String path = dir.path_join("install_id");
	if (!FileAccess::exists(path)) {
		return String();
	}
	const String id = FileAccess::get_file_as_string(path).strip_edges();
	if (id.length() == 32 && id.is_valid_hex_number(false) && id.to_lower() == id && id != String("0").repeat(32)) {
		return id;
	}
	return String();
}

bool Analytics::_install_health_enabled() const {
	return _can_queue() && get_consent() == "accepted" && !_is_editor_context() &&
			_setting_bool("application/analytics/install_health", false);
}

String Analytics::_install_id() const {
	if (!_install_health_enabled()) {
		return String();
	}
	const String dir = get_queue_directory();
	if (dir.is_empty()) {
		return String();
	}
	const String path = dir.path_join("install_id");
	if (FileAccess::exists(path)) {
		const String id = FileAccess::get_file_as_string(path).strip_edges();
		if (id.length() == 32 && id.is_valid_hex_number(false) && id.to_lower() == id && id != String("0").repeat(32)) {
			return id;
		}
	}
	// Deleted or damaged identity. Never attach the next install to the
	// previous install's queue or to a crash marker from a different run.
	const TypedArray<Dictionary> pending = AnalyticsQueue::load(dir);
	TypedArray<Dictionary> keep;
	for (int i = 0; i < pending.size(); i++) {
		const Dictionary event = pending[i];
		if (!event.has("_install_health") && !event.has("install_id") && !event.has("device_uid")) {
			keep.push_back(event);
		}
	}
	if (keep.size() != pending.size() && AnalyticsQueue::replace(dir, keep) != OK) {
		return String();
	}
	const String marker = dir.path_join("pending_crash.json");
	if (FileAccess::exists(marker) && DirAccess::remove_absolute(marker) != OK) {
		return String();
	}
	const Error made = DirAccess::make_dir_recursive_absolute(dir);
	if (made != OK && made != ERR_ALREADY_EXISTS) {
		return String();
	}
	const String id = _make_session_id();
	if (id.is_empty()) {
		return String();
	}
	Ref<FileAccess> file = FileAccess::open(path, FileAccess::WRITE);
	if (file.is_null()) {
		return String();
	}
	file->store_string(id);
	file->close();
	return FileAccess::get_file_as_string(path) == id ? id : String();
}

Error Analytics::reset_install_id() {
	const String dir = get_queue_directory();
	if (dir.is_empty()) {
		return ERR_UNCONFIGURED;
	}
#if defined(USE_BREAKPAD) && defined(MODULE_CRASH_REPORTER_ENABLED)
	breakpad_cache_health(nullptr, nullptr);
#endif
	const Error cleared = AnalyticsQueue::clear(dir);
	if (cleared != OK) {
		return cleared;
	}
	for (const char *name : { "pending_crash.json", "install_id" }) {
		const String path = dir.path_join(name);
		if (FileAccess::exists(path)) {
			const Error removed = DirAccess::remove_absolute(path);
			if (removed != OK) {
				return removed;
			}
		}
	}
	session_id = _make_session_id();
	session_start_sent = false;
	return OK;
}

void Analytics::_prepare_crash_event() {
#if defined(USE_BREAKPAD) && defined(MODULE_CRASH_REPORTER_ENABLED)
	breakpad_cache_health(nullptr, nullptr);
	CrashReporter *cr = CrashReporter::get_singleton();
	if (!_install_health_enabled() || !is_category_allowed(TelemetryConsent::CATEGORY_CRASHES) || !_setting_bool("application/analytics/record_crash_events", false) ||
			!cr || !cr->is_enabled() || cr->get_app_id() != get_app_id() || cr->get_build_id() != get_build_id() ||
			session_id.is_empty() || _install_id().is_empty()) {
		return;
	}
	const String dir = get_queue_directory();
	const String path = dir.path_join("pending_crash.json");
	if (FileAccess::exists(path)) {
		const Variant previous = JSON::parse_string(FileAccess::get_file_as_string(path));
		if (previous.get_type() == Variant::DICTIONARY) {
			const Dictionary prior = previous;
			const String before = prior.get("session_id", String());
			const String build = prior.get("build_id", String());
			if (before.length() == 32 && before.is_valid_hex_number(false) && before != session_id &&
					String(prior.get("app_id", String())) == get_app_id() && !build.is_empty() && build.length() <= 64 &&
					!build.contains("\r") && !build.contains("\n") && prior.has("anonymous") && bool(prior["anonymous"]) == is_anonymous()) {
				Dictionary event = _build_event("crash", Dictionary());
				event["session_id"] = before;
				event["build_id"] = build;
				event["properties"] = Dictionary();
				for (const char *key : { "os", "arch", "channel", "app_version", "build_channel", "engine_version" }) {
					if (prior.has(key)) {
						event[key] = String(prior[key]).left(128);
					}
				}
				bool queued = false;
				const TypedArray<Dictionary> pending = AnalyticsQueue::load(dir);
				for (int i = 0; i < pending.size(); i++) {
					const Dictionary row = pending[i];
					if (String(row.get("session_id", String())) == before && String(row.get("event", String())) == "crash") {
						queued = true;
						break;
					}
				}
				if (!queued && AnalyticsQueue::append(dir, event) != OK) {
					return;
				}
			}
		}
		if (DirAccess::remove_absolute(path) != OK) {
			return;
		}
	}
	// Write only the failed session and release identity from the native
	// callback. Neither the install ID nor any user properties go in a dump.
	Dictionary marker = _build_event("crash", Dictionary());
	marker.erase("properties");
	breakpad_cache_health(path.utf8().get_data(), JSON::stringify(marker).utf8().get_data());
#endif
}

String Analytics::get_endpoint() const {
#ifdef TOOLS_ENABLED
	if (_is_editor_context()) {
		return String(ANALYTICS_EDITOR_ENDPOINT);
	}
#endif
	return AppIdentity::resolve_endpoint(String(ANALYTICS_TEMPLATE_ENDPOINT), "application/analytics/endpoint");
}

String Analytics::get_queue_directory() const {
	const String env = _env("BLAZIUM_ANALYTICS_QUEUE_DIR");
	if (!env.is_empty()) {
		return env;
	}
#ifdef TOOLS_ENABLED
	if (_is_editor_context()) {
		String base;
		if (EditorPaths::get_singleton()) {
			base = EditorPaths::get_singleton()->get_data_dir();
		} else if (OS::get_singleton()) {
			base = OS::get_singleton()->get_data_path();
		}
		return base.path_join("analytics");
	}
#endif
	if (OS::get_singleton()) {
		return OS::get_singleton()->get_user_data_dir().path_join("analytics");
	}
	return String();
}

void Analytics::track(const String &p_event, const Dictionary &p_properties) {
	_enqueue(p_event, p_properties, _is_editor_context());
}

void Analytics::identify(const String &p_user_id) {
	if (is_anonymous()) {
		return;
	}
	user_id = p_user_id;
}

void Analytics::set_user_properties(const Dictionary &p_properties) {
	if (is_anonymous()) {
		return;
	}
	user_properties = p_properties.duplicate();
}

void Analytics::flush() {
	const bool can_send = _is_editor_context() ? _can_queue() : (_setting_bool("application/analytics/enabled", false) && !is_restricted_session() && (is_category_allowed(TelemetryConsent::CATEGORY_USAGE) || is_category_allowed(TelemetryConsent::CATEGORY_PERFORMANCE)));
	if (!can_send) {
		emit_signal(SNAME("flush_failed"), "Analytics is not enabled.");
		return;
	}
	const String endpoint = get_endpoint();
	if (endpoint.is_empty()) {
		print_line("Analytics: flush dropped (empty endpoint); events remain queued.");
		emit_signal(SNAME("flush_failed"), "Empty endpoint.");
		return;
	}
	_prepare_crash_event();
	const String dir = get_queue_directory();
	const String install = _install_id();
	TypedArray<Dictionary> events = AnalyticsQueue::load(dir);
	int sent = 0;
	while (!events.is_empty()) {
		const Dictionary first = events[0];
		const String build = first.get("build_id", get_build_id());
		TypedArray<Dictionary> batch;
		int consumed = 0;
		while (consumed < events.size() && batch.size() < 100) {
			const Dictionary row = events[consumed];
			if (String(row.get("build_id", get_build_id())) != build) {
				break;
			}
			consumed++;
			const String event_name = String(row.get("event", String()));
			if (!_can_queue_event(event_name)) {
				continue;
			}
			// Skip a foreign app, a previously identified queue when now
			// anonymous, or a pre-upgrade queue containing a hardware ID.
			if (String(row.get("app_id", get_app_id())) != get_app_id() || row.has("device_uid") ||
					(is_anonymous() && !bool(row.get("anonymous", false)))) {
				continue;
			}
			Dictionary event = row.duplicate(true);
			const bool health = event.get("_install_health", false);
			event.erase("_install_health");
			event.erase("install_id");
			if (health) {
				if (install.is_empty() || (event_name == "crash" && !_setting_bool("application/analytics/record_crash_events", false))) {
					continue;
				}
				event["install_id"] = install;
			}
			batch.push_back(event);
		}
		if (!batch.is_empty()) {
			Dictionary body;
			body["events"] = batch;
			const Vector<uint8_t> bytes = JSON::stringify(body, "", false).to_utf8_buffer();
			const String ua = vformat("BlaziumAnalytics/%s", GODOT_VERSION_FULL_NAME);
			int timeout_sec = 15;
			if (ProjectSettings::get_singleton() && ProjectSettings::get_singleton()->has_setting("application/analytics/timeout_sec")) {
				timeout_sec = MAX((int)GLOBAL_GET("application/analytics/timeout_sec"), 1);
			}
			const bool verify_tls = _setting_bool("application/analytics/verify_tls", true);
			const AnalyticsHTTPResult result = AnalyticsHTTP::post_events(endpoint, get_app_id(), build, ua, bytes, timeout_sec, verify_tls);
			if (result.error != OK) {
				emit_signal(SNAME("flush_failed"), result.message);
				return;
			}
			sent += batch.size();
		}
		events = events.slice(consumed);
		if (AnalyticsQueue::replace(dir, events) != OK) {
			emit_signal(SNAME("flush_failed"), "Could not update the local analytics queue.");
			return;
		}
	}
	emit_signal(SNAME("flush_succeeded"), sent);
}

int Analytics::get_queue_size() const {
	return AnalyticsQueue::size(get_queue_directory());
}

Dictionary Analytics::get_resolved_config() const {
	Dictionary cfg;
	cfg["available"] = is_available();
	cfg["enabled"] = is_enabled();
	cfg["consent"] = get_consent();
	cfg["telemetry_consent"] = get_telemetry_consent();
	cfg["consent_path"] = TelemetryConsent::consent_file_path();
	cfg["restricted_session"] = is_restricted_session();
	cfg["anonymous"] = is_anonymous();
	cfg["app_id"] = get_app_id();
	cfg["build_id"] = get_build_id();
	cfg["app_version"] = get_app_version();
	cfg["build_channel"] = get_build_channel();
	cfg["engine_version"] = String(GODOT_VERSION_FULL_NAME);
	cfg["session_id"] = session_id;
	cfg["device_uid"] = get_device_uid();
	cfg["endpoint"] = get_endpoint();
	cfg["queue_dir"] = get_queue_directory();
	cfg["queue_size"] = get_queue_size();
	cfg["editor_context"] = _is_editor_context();
	return cfg;
}

void Analytics::_bind_methods() {
	ClassDB::bind_method(D_METHOD("is_available"), &Analytics::is_available);
	ClassDB::bind_method(D_METHOD("is_enabled"), &Analytics::is_enabled);
	ClassDB::bind_method(D_METHOD("get_consent"), &Analytics::get_consent);
	ClassDB::bind_method(D_METHOD("set_consent", "accepted"), &Analytics::set_consent);
	ClassDB::bind_method(D_METHOD("get_telemetry_consent"), &Analytics::get_telemetry_consent);
	ClassDB::bind_method(D_METHOD("set_telemetry_consent", "choices"), &Analytics::set_telemetry_consent);
	ClassDB::bind_method(D_METHOD("get_category_consent", "category"), &Analytics::get_category_consent);
	ClassDB::bind_method(D_METHOD("set_category_consent", "category", "accepted"), &Analytics::set_category_consent);
	ClassDB::bind_method(D_METHOD("has_consent_choice"), &Analytics::has_consent_choice);
	ClassDB::bind_method(D_METHOD("is_category_allowed", "category"), &Analytics::is_category_allowed);
	ClassDB::bind_method(D_METHOD("set_restricted_session", "restricted"), &Analytics::set_restricted_session);
	ClassDB::bind_method(D_METHOD("is_restricted_session"), &Analytics::is_restricted_session);
	ClassDB::bind_method(D_METHOD("reload_consent"), &Analytics::reload_consent);
	ClassDB::bind_method(D_METHOD("is_anonymous"), &Analytics::is_anonymous);
	ClassDB::bind_method(D_METHOD("set_anonymous", "anonymous"), &Analytics::set_anonymous);
	ClassDB::bind_method(D_METHOD("get_app_id"), &Analytics::get_app_id);
	ClassDB::bind_method(D_METHOD("get_build_id"), &Analytics::get_build_id);
	ClassDB::bind_method(D_METHOD("get_app_version"), &Analytics::get_app_version);
	ClassDB::bind_method(D_METHOD("get_build_channel"), &Analytics::get_build_channel);
	ClassDB::bind_method(D_METHOD("get_device_uid"), &Analytics::get_device_uid);
	ClassDB::bind_method(D_METHOD("get_install_id"), &Analytics::get_install_id);
	ClassDB::bind_method(D_METHOD("reset_install_id"), &Analytics::reset_install_id);
	ClassDB::bind_method(D_METHOD("track", "event", "properties"), &Analytics::track, DEFVAL(Dictionary()));
	ClassDB::bind_method(D_METHOD("identify", "user_id"), &Analytics::identify);
	ClassDB::bind_method(D_METHOD("set_user_properties", "properties"), &Analytics::set_user_properties);
	ClassDB::bind_method(D_METHOD("flush"), &Analytics::flush);
	ClassDB::bind_method(D_METHOD("get_queue_size"), &Analytics::get_queue_size);
	ClassDB::bind_method(D_METHOD("get_resolved_config"), &Analytics::get_resolved_config);

	ADD_SIGNAL(MethodInfo("consent_changed", PropertyInfo(Variant::DICTIONARY, "choices")));
	ADD_SIGNAL(MethodInfo("flush_succeeded", PropertyInfo(Variant::INT, "count")));
	ADD_SIGNAL(MethodInfo("flush_failed", PropertyInfo(Variant::STRING, "message")));

	BIND_ENUM_CONSTANT(CONSENT_UNSET);
	BIND_ENUM_CONSTANT(CONSENT_ACCEPTED);
	BIND_ENUM_CONSTANT(CONSENT_DECLINED);
}
