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
#include "performance_metrics.h"
#include "script_errors.h"

#include "core/config/app_identity.h"
#include "core/config/engine.h"
#include "core/config/project_settings.h"
#include "core/config/telemetry_consent.h"
#include "core/crypto/crypto_core.h"
#include "core/debugger/engine_debugger.h"
#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "core/io/json.h"
#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "core/os/os.h"
#include "core/os/thread.h"
#include "core/os/time.h"
#include "core/templates/hash_set.h"
#include "core/version.h"
#include "scene/main/node.h"
#include "scene/main/scene_tree.h"
#include "servers/display/display_server.h"

#include "modules/modules_enabled.gen.h"

#include <cmath>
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

static constexpr int MAX_DEBUGGER_HISTORY = 50;
static constexpr int MAX_TOP_LEVEL_EVENT_FIELDS = 32;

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

static bool _is_performance_event(const String &p_event) {
	return p_event.begins_with("perf_") || p_event == "performance_sample" || p_event == "frame_metrics";
}

static bool _is_builtin_event(const String &p_event) {
	return p_event == "session_start" || p_event == "boot_ok" || p_event == "first_input" ||
			p_event == "session_end" || p_event == "quit" || p_event == "crash" ||
			p_event == "level_start" || p_event == "level_complete" || p_event == "level_fail" ||
			p_event == "currency_earned" || p_event == "currency_spent" ||
			p_event == "item_acquired" || p_event == "item_used" ||
			p_event == "match_start" || p_event == "match_end" ||
			p_event == "tutorial_step" || p_event == "ui_action" ||
			p_event == "purchase" || p_event == "ad_event" || p_event == "error_event";
}

static bool _is_scalar_variant(const Variant &p_val) {
	const Variant::Type t = p_val.get_type();
	return t == Variant::BOOL || t == Variant::INT || t == Variant::FLOAT || t == Variant::STRING || t == Variant::STRING_NAME;
}

Analytics::Analytics() {
	singleton = this;
	session_id = _make_session_id();
	performance = memnew(PerformanceMetrics(this));
	script_errors = memnew(ScriptErrors(this));
	session_start_msec = OS::get_singleton() ? OS::get_singleton()->get_ticks_msec() : 0;
	session_start_unix = Time::get_singleton() ? int64_t(Time::get_singleton()->get_unix_time_from_system()) : 0;
}

Analytics::~Analytics() {
	if (debugger_capture_registered) {
		EngineDebugger::unregister_message_capture(SNAME("analytics"));
		debugger_capture_registered = false;
	}
	_cancel_send();
	_cancel_delete();
	memdelete(performance);
	memdelete(script_errors);
	if (singleton == this) {
		singleton = nullptr;
	}
}

bool Analytics::_is_valid_event_name(const String &p_name) {
	if (p_name.is_empty() || p_name.length() > 64) {
		return false;
	}
	const char32_t first = p_name[0];
	if (first < 'a' || first > 'z') {
		return false;
	}
	for (int i = 1; i < p_name.length(); i++) {
		const char32_t c = p_name[i];
		if (!((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_' || c == '.' || c == '-')) {
			return false;
		}
	}
	return true;
}

bool Analytics::_is_valid_iso_currency(const String &p_currency) {
	if (p_currency.length() != 3) {
		return false;
	}
	for (int i = 0; i < 3; i++) {
		const char32_t c = p_currency[i];
		if (c < 'A' || c > 'Z') {
			return false;
		}
	}
	return true;
}

String Analytics::_ad_action_name(AdAction p_action) {
	switch (p_action) {
		case AD_ACTION_REQUEST:
			return "request";
		case AD_ACTION_LOADED:
			return "loaded";
		case AD_ACTION_SHOWN:
			return "shown";
		case AD_ACTION_CLICKED:
			return "clicked";
		case AD_ACTION_REWARD_RECEIVED:
			return "reward_received";
		case AD_ACTION_FAILED_SHOW:
			return "failed_show";
	}
	return String();
}

String Analytics::_ad_type_name(AdType p_ad_type) {
	switch (p_ad_type) {
		case AD_TYPE_VIDEO:
			return "video";
		case AD_TYPE_REWARDED_VIDEO:
			return "rewarded_video";
		case AD_TYPE_PLAYABLE:
			return "playable";
		case AD_TYPE_INTERSTITIAL:
			return "interstitial";
		case AD_TYPE_OFFER_WALL:
			return "offer_wall";
		case AD_TYPE_BANNER:
			return "banner";
		case AD_TYPE_APP_OPEN:
			return "app_open";
	}
	return String();
}

String Analytics::_error_severity_name(ErrorSeverity p_severity) {
	switch (p_severity) {
		case SEVERITY_DEBUG:
			return "debug";
		case SEVERITY_INFO:
			return "info";
		case SEVERITY_WARNING:
			return "warning";
		case SEVERITY_ERROR:
			return "error";
		case SEVERITY_CRITICAL:
			return "critical";
	}
	return String();
}

bool Analytics::_is_reserved_envelope_key(const String &p_key) {
	return p_key == "event" || p_key == "event_id" || p_key == "session_id" || p_key == "client_time" ||
			p_key == "anonymous" || p_key == "install_id" || p_key == "device_uid" ||
			p_key == "app_id" || p_key == "build_id" || p_key == "app_version" || p_key == "build_channel" ||
			p_key == "platform" || p_key == "os" || p_key == "arch" || p_key == "channel" ||
			p_key == "os_version" || p_key == "sdk_name" || p_key == "sdk_version" || p_key == "engine_version" ||
			p_key == "language" || p_key == "config_version" || p_key == "experiment_version" ||
			p_key == "timestamp" || p_key == "properties" || p_key == "_install_health" || p_key == "_sessions_agreed";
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
	if (p_event == "error_event") {
		return is_category_allowed(TelemetryConsent::CATEGORY_ERRORS);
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

bool Analytics::_can_flush() const {
	if (_is_editor_context()) {
		return _can_queue();
	}
	return _can_queue_event("session_start") || _can_queue_event("perf_sample") || _can_queue_event("error_event");
}

void Analytics::_warn_missing_app_id_if_needed() {
	if (missing_app_id_warned || _is_editor_context()) {
		return;
	}
	if (_setting_bool("application/analytics/enabled", false) && get_app_id().is_empty()) {
		missing_app_id_warned = true;
		WARN_PRINT("Analytics: application/analytics/app_id is missing. Set application/analytics/app_id in Project Settings (or link your game in Blazium Hub); Analytics does not fall back to the project name.");
	}
}

void Analytics::_apply_consent_side_effects() {
	// The requests and the collectors belong to the main thread.
	if (!Thread::is_main_thread()) {
		callable_mp(this, &Analytics::_apply_consent_side_effects).call_deferred();
		return;
	}
	next_consent_check = 0;
	performance->cancel_send();
	performance->refresh(OS::get_singleton()->get_ticks_usec());
	script_errors->cancel_send();
	script_errors->refresh(OS::get_singleton()->get_ticks_usec());
	const bool usage_allowed = _is_editor_context() ? (get_consent() == "accepted") : is_category_allowed(TelemetryConsent::CATEGORY_USAGE);
	const bool perf_allowed = _is_editor_context() ? (get_consent() == "accepted") : is_category_allowed(TelemetryConsent::CATEGORY_PERFORMANCE);
	const bool errors_allowed = _is_editor_context() ? (get_consent() == "accepted") : is_category_allowed(TelemetryConsent::CATEGORY_ERRORS);
	const bool crashes_allowed = _is_editor_context() ? true : is_category_allowed(TelemetryConsent::CATEGORY_CRASHES);
	if (!usage_allowed || !perf_allowed || !crashes_allowed) {
		_cancel_send();
	}
	if (is_restricted_session()) {
		player_groups.clear();
	}
	if (!usage_allowed) {
		_cancel_send();
		user_id = String();
		user_properties.clear();
		player_groups.clear();
		queue_dir = String();
		retries = 0;
		draining = false;
		boot_sent = false;
		input_pending = false;
		first_input_sent = false;
		editor_launched_sent = false;
		_clear_counters();
		_clear_session_checkpoint();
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
			if (!perf_allowed && !errors_allowed) {
				AnalyticsQueue::clear(dir);
				queued_since_flush = 0;
			} else if (FileAccess::exists(AnalyticsQueue::events_path(dir))) {
				const TypedArray<Dictionary> pending = AnalyticsQueue::load(dir);
				TypedArray<Dictionary> keep;
				for (int i = 0; i < pending.size(); i++) {
					const Dictionary row = pending[i];
					const String ev_name = String(row.get("event", String()));
					if ((perf_allowed && _is_performance_event(ev_name)) || (errors_allowed && ev_name == "error_event")) {
						keep.push_back(row);
					}
				}
				AnalyticsQueue::replace(dir, keep);
				queued_since_flush = keep.size();
			} else {
				queued_since_flush = 0;
			}
		}
		session_id = _make_session_id();
		session_id_used = false;
		session_start_sent = false;
		session_active_after_reset = false;
	} else {
		if (!perf_allowed || !errors_allowed) {
			const String dir = get_queue_directory();
			if (!dir.is_empty() && FileAccess::exists(AnalyticsQueue::events_path(dir))) {
				const TypedArray<Dictionary> pending = AnalyticsQueue::load(dir);
				TypedArray<Dictionary> keep;
				for (int i = 0; i < pending.size(); i++) {
					const Dictionary row = pending[i];
					const String ev_name = String(row.get("event", String()));
					if (!perf_allowed && _is_performance_event(ev_name)) {
						continue;
					}
					if (!errors_allowed && ev_name == "error_event") {
						continue;
					}
					keep.push_back(row);
				}
				if (keep.size() != pending.size()) {
					AnalyticsQueue::replace(dir, keep);
					queued_since_flush = keep.size();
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
	_debugger_push_queue();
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

String Analytics::_normalized_platform() const {
	if (!OS::get_singleton()) {
		return "unknown";
	}
	const String name = OS::get_singleton()->get_name().to_lower();
	if (name.contains("windows")) {
		return "windows";
	}
	if (name.contains("macos") || name == "osx") {
		return "macos";
	}
	if (name.contains("android")) {
		return "android";
	}
	if (name == "ios") {
		return "ios";
	}
	if (name == "web" || name == "html5") {
		return "web";
	}
	if (name.contains("linux") || name.contains("bsd")) {
		return "linux";
	}
	return "console";
}

String Analytics::_normalized_channel() const {
	const String channel = get_build_channel().strip_edges().to_lower();
	if (channel == "release") {
		return "stable";
	}
	if (channel == "prerelease") {
		return "beta";
	}
	return channel.is_empty() ? String("stable") : channel;
}

String Analytics::_normalized_language() const {
	if (!OS::get_singleton()) {
		return "en";
	}
	String loc = OS::get_singleton()->get_locale().strip_edges().replace("_", "-");
	if (loc.is_empty()) {
		return "en";
	}
	return loc.left(16);
}

Dictionary Analytics::_load_counters() const {
	Dictionary out;
	if (!_can_queue() || _is_editor_context()) {
		return out;
	}
	const String dir = get_queue_directory();
	if (dir.is_empty()) {
		return out;
	}
	const String path = dir.path_join("counters.json");
	if (!FileAccess::exists(path)) {
		return out;
	}
	const Variant parsed = JSON::parse_string(FileAccess::get_file_as_string(path));
	if (parsed.get_type() == Variant::DICTIONARY) {
		out = parsed;
	}
	return out;
}

void Analytics::_save_counters(const Dictionary &p_counters) const {
	if (!_can_queue() || _is_editor_context()) {
		return;
	}
	const String dir = get_queue_directory();
	if (dir.is_empty()) {
		return;
	}
	const Error made = DirAccess::make_dir_recursive_absolute(dir);
	if (made != OK && made != ERR_ALREADY_EXISTS) {
		return;
	}
	const String path = dir.path_join("counters.json");
	Ref<FileAccess> file = FileAccess::open(path, FileAccess::WRITE);
	if (file.is_valid()) {
		file->store_string(JSON::stringify(p_counters, "", false));
		file->close();
	}
}

void Analytics::_clear_counters() const {
	const String dir = get_queue_directory();
	if (dir.is_empty()) {
		return;
	}
	const String path = dir.path_join("counters.json");
	if (FileAccess::exists(path)) {
		DirAccess::remove_absolute(path);
	}
}

int Analytics::_next_level_attempt(const String &p_level) {
	if (!_can_queue() || _is_editor_context() || p_level.is_empty()) {
		return 1;
	}
	Dictionary counters = _load_counters();
	Dictionary levels = counters.get("level_attempts", Dictionary());
	const int next_attempt = int(levels.get(p_level, 0)) + 1;
	levels[p_level] = next_attempt;
	counters["level_attempts"] = levels;
	_save_counters(counters);
	return next_attempt;
}

int Analytics::_current_level_attempt(const String &p_level) const {
	if (!_can_queue() || _is_editor_context() || p_level.is_empty()) {
		return 0;
	}
	const Dictionary counters = _load_counters();
	const Dictionary levels = counters.get("level_attempts", Dictionary());
	return int(levels.get(p_level, 0));
}

int Analytics::_increment_session_count() {
	if (!_can_queue() || _is_editor_context()) {
		return 1;
	}
	Dictionary counters = _load_counters();
	const int next_count = int(counters.get("session_count", 0)) + 1;
	counters["session_count"] = next_count;
	_save_counters(counters);
	return next_count;
}

int64_t Analytics::_add_total_playtime(int64_t p_seconds) {
	if (!_can_queue() || _is_editor_context()) {
		return MAX<int64_t>(0, p_seconds);
	}
	Dictionary counters = _load_counters();
	const int64_t total = MAX<int64_t>(0, int64_t(counters.get("total_playtime_seconds", 0))) + MAX<int64_t>(0, p_seconds);
	counters["total_playtime_seconds"] = total;
	_save_counters(counters);
	return total;
}

void Analytics::_save_session_checkpoint(int64_t p_now_unix) const {
	if (!_can_queue() || _is_editor_context() || session_id.is_empty()) {
		return;
	}
	const String dir = get_queue_directory();
	if (dir.is_empty()) {
		return;
	}
	const Error made = DirAccess::make_dir_recursive_absolute(dir);
	if (made != OK && made != ERR_ALREADY_EXISTS) {
		return;
	}
	Dictionary state;
	state["session_id"] = session_id;
	state["app_id"] = get_app_id();
	state["started_at"] = session_start_unix > 0 ? session_start_unix : p_now_unix;
	state["last_seen_at"] = p_now_unix;
	const String path = dir.path_join("session_state.json");
	Ref<FileAccess> file = FileAccess::open(path, FileAccess::WRITE);
	if (file.is_valid()) {
		file->store_string(JSON::stringify(state, "", false));
		file->close();
	}
}

void Analytics::_clear_session_checkpoint() const {
	const String dir = get_queue_directory();
	if (dir.is_empty()) {
		return;
	}
	const String path = dir.path_join("session_state.json");
	if (FileAccess::exists(path)) {
		DirAccess::remove_absolute(path);
	}
}

void Analytics::_recover_unclosed_session() {
	if (!_can_queue() || _is_editor_context()) {
		return;
	}
	const String dir = get_queue_directory();
	if (dir.is_empty()) {
		return;
	}
	const String path = dir.path_join("session_state.json");
	if (!FileAccess::exists(path)) {
		return;
	}
	const Variant parsed = JSON::parse_string(FileAccess::get_file_as_string(path));
	DirAccess::remove_absolute(path);
	if (parsed.get_type() != Variant::DICTIONARY) {
		return;
	}
	const Dictionary prior = parsed;
	const String prior_sid = String(prior.get("session_id", String()));
	const String prior_app = String(prior.get("app_id", String()));
	const int64_t started_at = int64_t(prior.get("started_at", 0));
	const int64_t last_seen = int64_t(prior.get("last_seen_at", started_at));
	if (prior_sid.length() != 32 || !prior_sid.is_valid_hex_number(false) || prior_sid == session_id) {
		return;
	}
	if (!prior_app.is_empty() && !get_app_id().is_empty() && prior_app != get_app_id()) {
		return;
	}
	const int64_t elapsed = CLAMP<int64_t>(last_seen - started_at, 0, 86400);
	const int64_t total_playtime = _add_total_playtime(elapsed);
	Dictionary props;
	props["seconds"] = elapsed;
	props["total_playtime_seconds"] = total_playtime;
	props["ending"] = "recovered";
	Dictionary ev = _build_event("session_end", props);
	ev["session_id"] = prior_sid;
	if (last_seen > 0) {
		ev["client_time"] = last_seen;
	}
	if (_install_health_enabled() && _install_id().is_empty()) {
		return;
	}
	if (AnalyticsQueue::append(dir, ev) == OK) {
		queued_since_flush++;
	}
}

void Analytics::_attach_editor_context(Dictionary &r_props) const {
	if (!OS::get_singleton()) {
		return;
	}
	if (!r_props.has("os_name")) {
		r_props["os_name"] = OS::get_singleton()->get_name();
	}
	const String os_version = OS::get_singleton()->get_version();
	if (!os_version.is_empty() && !r_props.has("os_version")) {
		r_props["os_version"] = os_version;
	}
	if (Engine::get_singleton() && !r_props.has("arch")) {
		r_props["arch"] = Engine::get_singleton()->get_architecture_name();
	}
	const String dist = OS::get_singleton()->get_distribution_name();
	if (!dist.is_empty() && !r_props.has("distribution")) {
		r_props["distribution"] = dist;
	}
	if (!r_props.has("locale")) {
		r_props["locale"] = OS::get_singleton()->get_locale();
	}
	if (DisplayServer::get_singleton() && DisplayServer::get_singleton()->get_screen_count() > 0) {
		if (!r_props.has("display_server")) {
			r_props["display_server"] = DisplayServer::get_singleton()->get_name();
		}
		if (!r_props.has("screen_count")) {
			r_props["screen_count"] = DisplayServer::get_singleton()->get_screen_count();
		}
		if (!r_props.has("primary_screen_size")) {
			r_props["primary_screen_size"] = _size_string(DisplayServer::get_singleton()->screen_get_size(0));
		}
		if (!r_props.has("hi_dpi")) {
			r_props["hi_dpi"] = DisplayServer::get_singleton()->screen_get_scale(0) > 1.0f;
		}
	}
	if (!r_props.has("editor_video_driver")) {
		r_props["editor_video_driver"] = OS::get_singleton()->get_current_rendering_driver_name();
	}
	if (!r_props.has("renderer")) {
		r_props["renderer"] = OS::get_singleton()->get_current_rendering_method();
	}
	if (!r_props.has("precision")) {
#ifdef REAL_T_IS_DOUBLE
		r_props["precision"] = "double";
#else
		r_props["precision"] = "float";
#endif
	}
}

void Analytics::_attach_game_context(Dictionary &r_props) const {
	if (!OS::get_singleton()) {
		return;
	}
	if (!r_props.has("os_name")) {
		r_props["os_name"] = OS::get_singleton()->get_name();
	}
	if (Engine::get_singleton() && !r_props.has("arch")) {
		r_props["arch"] = Engine::get_singleton()->get_architecture_name();
	}
	if (!r_props.has("locale")) {
		r_props["locale"] = OS::get_singleton()->get_locale();
	}
	if (DisplayServer::get_singleton()) {
		if (!r_props.has("display_server")) {
			r_props["display_server"] = DisplayServer::get_singleton()->get_name();
		}
		if (DisplayServer::get_singleton()->get_screen_count() > 0 && !r_props.has("screen_size")) {
			r_props["screen_size"] = _size_string(DisplayServer::get_singleton()->screen_get_size(0));
		}
		if (DisplayServer::get_singleton()->get_window_list().size() > 0 && !r_props.has("window_size")) {
			r_props["window_size"] = _size_string(DisplayServer::get_singleton()->window_get_size());
		}
	}
	const String renderer = OS::get_singleton()->get_current_rendering_method();
	if (!renderer.is_empty() && !r_props.has("renderer")) {
		r_props["renderer"] = renderer;
	}
}

Dictionary Analytics::_build_event(const String &p_event, const Dictionary &p_properties) const {
	Dictionary ev;
	ev["app_id"] = get_app_id();
	ev["build_id"] = get_build_id();
	ev["app_version"] = get_app_version();
	ev["build_channel"] = get_build_channel();
	ev["platform"] = _normalized_platform();
	ev["sdk_name"] = "blazium-engine";
	ev["sdk_version"] = String(GODOT_VERSION_NUMBER);
	ev["engine_version"] = String(GODOT_VERSION_FULL_NAME);
	ev["language"] = _normalized_language();
	if (OS::get_singleton()) {
		const String os_ver = OS::get_singleton()->get_version().strip_edges();
		ev["os_version"] = os_ver.is_empty() ? OS::get_singleton()->get_name() : os_ver.left(64);
	}
	if (!config_version.is_empty()) {
		ev["config_version"] = config_version;
	}
	if (!experiment_version.is_empty()) {
		ev["experiment_version"] = experiment_version;
	}
	ev["session_id"] = session_id;
	ev["client_time"] = Time::get_singleton() ? int64_t(Time::get_singleton()->get_unix_time_from_system()) : int64_t(0);
	String ev_id = _make_session_id();
	if (ev_id == session_id) {
		ev_id = _make_session_id();
	}
	ev["event_id"] = ev_id;
	const bool anonymous = is_anonymous();
	ev["anonymous"] = anonymous;
	if (!_is_editor_context()) {
		ev["os"] = _normalized_platform();
		if (Engine::get_singleton()) {
			ev["arch"] = Engine::get_singleton()->get_architecture_name();
		}
		ev["channel"] = get_release_channel();
	}
	if (_install_health_enabled()) {
		// The raw install ID is added only to the outgoing request, never
		// stored in the queue or included in a crash report.
		ev["_install_health"] = true;
	}
	if (is_play_session_agreed()) {
		// Kept with each event: one from before the yes never makes a record.
		ev["_sessions_agreed"] = true;
	}
	if (p_event == "session_end") {
		ev["seconds"] = CLAMP(int(p_properties.get("seconds", p_properties.get("session_sec", 0))), 0, 86400);
		if (p_properties.has("total_playtime_seconds")) {
			ev["total_playtime_seconds"] = MAX<int64_t>(0, int64_t(p_properties["total_playtime_seconds"]));
		}
		if (p_properties.has("ending")) {
			ev["ending"] = String(p_properties["ending"]);
		}
	} else if ((p_event == "boot_ok" || p_event == "first_input") && p_properties.has("ms")) {
		ev["ms"] = CLAMP(int(p_properties["ms"]), 0, 600000);
	} else if (p_event == "session_start" && p_properties.has("session_count")) {
		ev["session_count"] = MAX(1, int(p_properties["session_count"]));
	}
	ev["event"] = p_event;
	ev["timestamp"] = _iso_timestamp();

	// Merge event fields with global fields, player groups, and user properties.
	// Precedence: event's own fields > global fields > player groups > user properties.
	// Global and user properties NEVER overwrite an event's own field, and nothing
	// overwrites reserved envelope keys.
	Dictionary merged_caller;
	const Array event_keys = p_properties.keys();
	for (int i = 0; i < event_keys.size(); i++) {
		const String key = String(event_keys[i]);
		if (key == "install_id" || key == "device_uid") {
			continue;
		}
		merged_caller[key] = p_properties[event_keys[i]];
	}
	const Array g_keys = global_fields.keys();
	for (int i = 0; i < g_keys.size(); i++) {
		const String key = String(g_keys[i]);
		if (key == "install_id" || key == "device_uid" || _is_reserved_envelope_key(key)) {
			continue;
		}
		if (!merged_caller.has(key)) {
			merged_caller[key] = global_fields[g_keys[i]];
		}
	}
	if (!is_restricted_session()) {
		const Array pg_keys = player_groups.keys();
		for (int i = 0; i < pg_keys.size(); i++) {
			const String key = String(pg_keys[i]);
			if (key == "install_id" || key == "device_uid" || _is_reserved_envelope_key(key)) {
				continue;
			}
			if (!merged_caller.has(key)) {
				merged_caller[key] = player_groups[pg_keys[i]];
			}
		}
	}
	if (!anonymous) {
		if (!user_id.is_empty() && !merged_caller.has("user_id")) {
			merged_caller["user_id"] = user_id;
		}
		const Array u_keys = user_properties.keys();
		for (int i = 0; i < u_keys.size(); i++) {
			const String key = String(u_keys[i]);
			if (key == "install_id" || key == "device_uid" || _is_reserved_envelope_key(key)) {
				continue;
			}
			if (!merged_caller.has(key)) {
				merged_caller[key] = user_properties[u_keys[i]];
			}
		}
	} else {
		merged_caller.erase("user_id");
	}

	// Promote caller & global fields to top level (matching the unified SDK contract)
	// while keeping the event object within the 32-field server cap and depth <= 2.
	Dictionary props;
	const Array m_keys = merged_caller.keys();
	for (int i = 0; i < m_keys.size(); i++) {
		const String key = String(m_keys[i]);
		const Variant val = merged_caller[m_keys[i]];
		if (_is_scalar_variant(val)) {
			props[key] = val;
		} else if (val.get_type() != Variant::NIL) {
			props[key] = JSON::stringify(val, "", false);
		}
		if (!_is_reserved_envelope_key(key) && !ev.has(key) && ev.size() < MAX_TOP_LEVEL_EVENT_FIELDS - 1) {
			// Skip automatic context keys from top level unless explicitly provided;
			// promote gameplay/typed/global fields directly to top level.
			if (key != "os_name" && key != "locale" && key != "display_server" &&
					key != "screen_size" && key != "window_size" && key != "renderer" &&
					key != "screen_count" && key != "primary_screen_size" && key != "hi_dpi" &&
					key != "editor_video_driver" && key != "distribution" && key != "precision" &&
					key != "session_sec") {
				if (_is_scalar_variant(val)) {
					ev[key] = val;
				}
			}
		}
	}
	ev["properties"] = props;
	return ev;
}

void Analytics::_enqueue(const String &p_event, const Dictionary &p_properties, bool p_editor_context) {
	if (!_can_queue_event(p_event)) {
		return;
	}
	_warn_missing_app_id_if_needed();
	Dictionary props = p_properties.duplicate();
	if (p_editor_context) {
		_attach_editor_context(props);
	} else {
		_attach_game_context(props);
	}
	if (!_is_performance_event(p_event) && p_event != "error_event" && _install_health_enabled() && _install_id().is_empty()) {
		return;
	}
	const Error err = AnalyticsQueue::append(get_queue_directory(), _build_event(p_event, props));
	if (err == OK) {
		queued_since_flush++;
		_debugger_push_queue();
		if (is_test_mode() && !shutdown_notified) {
			if (frame_loop_started) {
				flush();
			} else {
				next_flush = 0;
			}
		}
	} else {
		WARN_PRINT(vformat("Analytics: failed to queue event '%s' (%d).", p_event, err));
	}
}

void Analytics::_record_answer(int p_http_code, int p_accepted, int p_rejected_count, int p_error_code, const String &p_summary) {
	Dictionary rec;
	rec["timestamp"] = _iso_timestamp();
	rec["http_code"] = p_http_code;
	rec["accepted"] = p_accepted;
	rec["rejected"] = p_rejected_count;
	rec["error_code"] = p_error_code;
	rec["message"] = p_summary;
	recent_answers.push_back(rec);
	while (recent_answers.size() > MAX_DEBUGGER_HISTORY) {
		recent_answers.pop_front();
	}
	_debugger_push_answer(rec);
}

void Analytics::_emit_refused(const String &p_event_name, const String &p_reason, bool p_print_warning) {
	if (p_print_warning) {
		const String lower = p_reason.to_lower();
		if (!p_event_name.is_empty() && !_is_builtin_event(p_event_name) && (lower.contains("unknown event") || lower.contains("not a standard") || lower.contains("not registered"))) {
			WARN_PRINT(vformat("Analytics: event '%s' was refused (%s). Register '%s' in your Blazium Games analytics schemas, or use a built-in typed method such as Analytics.level_complete().", p_event_name, p_reason, p_event_name));
		} else {
			WARN_PRINT(vformat("Analytics: event '%s' was refused (%s). Check the event name and field values against the Blazium SDK event schema.", p_event_name, p_reason));
		}
	}
	Dictionary rec;
	rec["timestamp"] = _iso_timestamp();
	rec["event"] = p_event_name;
	rec["reason"] = p_reason;
	recent_refused.push_back(rec);
	while (recent_refused.size() > MAX_DEBUGGER_HISTORY) {
		recent_refused.pop_front();
	}
	_debugger_push_refused(rec);
	emit_signal(SNAME("event_refused"), p_event_name, p_reason);
}

void Analytics::_ensure_debugger_capture() {
	if (debugger_capture_registered || _is_editor_context() || !EngineDebugger::is_active()) {
		return;
	}
	EngineDebugger::register_message_capture(SNAME("analytics"), EngineDebugger::Capture(this, _debugger_capture));
	debugger_capture_registered = true;
}

Error Analytics::_debugger_capture(void *p_user, const String &p_msg, const Array &p_args, bool &r_captured) {
	Analytics *self = static_cast<Analytics *>(p_user);
	if (!self) {
		return OK;
	}
	if (p_msg == "refresh") {
		r_captured = true;
		self->_debugger_push_queue();
		for (int i = 0; i < self->recent_answers.size(); i++) {
			self->_debugger_push_answer(self->recent_answers[i]);
		}
		for (int i = 0; i < self->recent_refused.size(); i++) {
			self->_debugger_push_refused(self->recent_refused[i]);
		}
		return OK;
	}
	if (p_msg == "flush") {
		r_captured = true;
		self->flush();
		return OK;
	}
	return OK;
}

void Analytics::_debugger_push_queue() {
	if (_is_editor_context() || !EngineDebugger::is_active()) {
		return;
	}
	_ensure_debugger_capture();
	Array data;
	data.push_back(get_queue_size());
	data.push_back(is_enabled());
	data.push_back(get_consent());
	data.push_back(get_app_id());
	data.push_back(get_build_id());
	data.push_back(session_id);
	String state = "active";
	if (is_restricted_session()) {
		state = "restricted";
	} else if (session_halted) {
		state = "halted";
	} else if (is_build_paused()) {
		state = "paused_403";
	}
	data.push_back(state);
	data.push_back(get_queued_events_preview(50));
	EngineDebugger::get_singleton()->send_message("analytics:queue", data);
}

void Analytics::_debugger_push_answer(const Dictionary &p_record) {
	if (_is_editor_context() || !EngineDebugger::is_active()) {
		return;
	}
	_ensure_debugger_capture();
	Array data;
	data.push_back(p_record.get("timestamp", String()));
	data.push_back(p_record.get("http_code", 0));
	data.push_back(p_record.get("accepted", 0));
	data.push_back(p_record.get("rejected", 0));
	data.push_back(p_record.get("error_code", 0));
	data.push_back(p_record.get("message", String()));
	EngineDebugger::get_singleton()->send_message("analytics:answer", data);
}

void Analytics::_debugger_push_refused(const Dictionary &p_record) {
	if (_is_editor_context() || !EngineDebugger::is_active()) {
		return;
	}
	_ensure_debugger_capture();
	Array data;
	data.push_back(p_record.get("timestamp", String()));
	data.push_back(p_record.get("event", String()));
	data.push_back(p_record.get("reason", String()));
	EngineDebugger::get_singleton()->send_message("analytics:refused", data);
}

void Analytics::start_session() {
	if (shutdown_notified || _is_editor_context()) {
		return;
	}
	if (session_start_sent) {
		end_session();
	}
	if (!_can_queue()) {
		return;
	}
	_initialize_queue();
	_recover_unclosed_session();
	// The first session keeps the id that events and the crash report already have.
	if (session_id_used) {
		session_id = _make_session_id();
	}
	session_id_used = true;
#ifdef MODULE_CRASH_REPORTER_ENABLED
	if (CrashReporter::get_singleton()) {
		CrashReporter::get_singleton()->set_session_id(session_id);
	}
#endif
	started_session_id = session_id;
	session_start_msec = OS::get_singleton() ? OS::get_singleton()->get_ticks_msec() : 0;
	session_start_unix = Time::get_singleton() ? int64_t(Time::get_singleton()->get_unix_time_from_system()) : 0;
	last_heartbeat_msec = session_start_msec;
	next_alive_msec = session_start_msec + 60000;
	errors_before_session = script_errors->get_log() ? script_errors->get_log()->get_total() : 0;
	paused_accum_msec = 0;
	app_paused = false;
	session_halted = false;
	const int count = _increment_session_count();
	Dictionary props;
	props["session_count"] = count;
	_enqueue("session_start", props, false);
	session_start_sent = true;
	session_active_after_reset = false;
	_save_session_checkpoint(session_start_unix);
	_prepare_crash_event();
	if (Thread::is_main_thread()) {
		performance->refresh_session(OS::get_singleton()->get_ticks_usec());
	}
	emit_signal(SNAME("session_started"), session_id);
}

void Analytics::_renew_unstarted_session() {
	// Before a yes to usage events, crash reports and performance data can already have
	// the number of this run. The play session that starts now must not get the same one.
	if (_is_editor_context() || session_start_sent || is_category_allowed(TelemetryConsent::CATEGORY_USAGE)) {
		return;
	}
	session_id = _make_session_id();
	session_id_used = false;
#ifdef MODULE_CRASH_REPORTER_ENABLED
	if (CrashReporter::get_singleton()) {
		CrashReporter::get_singleton()->set_session_id(session_id);
	}
#endif
}

void Analytics::end_session() {
	if (_is_editor_context() || (!session_start_sent && !session_active_after_reset)) {
		return;
	}
	const uint64_t now_msec = OS::get_singleton() ? OS::get_singleton()->get_ticks_msec() : session_start_msec;
	uint64_t active_msec = now_msec > session_start_msec ? (now_msec - session_start_msec) : 0;
	if (app_paused && now_msec > paused_at_msec) {
		const uint64_t current_pause = now_msec - paused_at_msec;
		active_msec = active_msec > current_pause ? (active_msec - current_pause) : 0;
	}
	active_msec = active_msec > paused_accum_msec ? (active_msec - paused_accum_msec) : 0;
	const int64_t elapsed_sec = CLAMP<int64_t>(int64_t(active_msec / 1000), 0, 86400);
	const int64_t total_playtime = _add_total_playtime(elapsed_sec);
	Dictionary props;
	props["seconds"] = elapsed_sec;
	props["session_sec"] = double(active_msec) / 1000.0;
	props["total_playtime_seconds"] = total_playtime;
	props["ending"] = "clean";
	if (_can_queue()) {
		_enqueue("session_end", props, false);
	}
	_clear_session_checkpoint();
	session_start_sent = false;
	session_active_after_reset = false;
#ifdef MODULE_CRASH_REPORTER_ENABLED
	if (CrashReporter::get_singleton()) {
		CrashReporter::get_singleton()->update_player_ids();
	}
#endif
}

void Analytics::report_user_data_dir_ready() {
	script_errors->install();
	if (shutdown_notified || session_start_sent || _is_editor_context()) {
		return;
	}
	TelemetryConsent::reload();
	_prepare_crash_event();
	_warn_missing_app_id_if_needed();
	if (_can_queue()) {
		start_session();
	}
}

void Analytics::notify_editor_ready() {
#ifdef TOOLS_ENABLED
	if (shutdown_notified || editor_launched_sent || !_is_editor_context()) {
		return;
	}
	_warn_consent_setting_if_needed();
	if (_can_queue()) {
		_initialize_queue();
		_enqueue("editor_launched", Dictionary(), true);
		editor_launched_sent = true;
	}
#endif
}

void Analytics::notify_application_paused(int64_t p_now_unix) {
	if (shutdown_notified || _is_editor_context() || app_paused) {
		return;
	}
	const int64_t now_unix = p_now_unix > 0 ? p_now_unix : (Time::get_singleton() ? int64_t(Time::get_singleton()->get_unix_time_from_system()) : 0);
	app_paused = true;
	paused_at_unix = now_unix;
	paused_at_msec = OS::get_singleton() ? OS::get_singleton()->get_ticks_msec() : 0;
	if (session_start_sent) {
		_save_session_checkpoint(now_unix);
	}
	if (_can_queue() && get_queue_size() > 0) {
		flush();
	}
}

void Analytics::notify_application_resumed(int64_t p_now_unix) {
	if (shutdown_notified || _is_editor_context() || !app_paused) {
		return;
	}
	const int64_t now_unix = p_now_unix > 0 ? p_now_unix : (Time::get_singleton() ? int64_t(Time::get_singleton()->get_unix_time_from_system()) : 0);
	const uint64_t now_msec = OS::get_singleton() ? OS::get_singleton()->get_ticks_msec() : paused_at_msec;
	const int64_t pause_seconds = now_unix > paused_at_unix ? (now_unix - paused_at_unix) : 0;
	const uint64_t pause_msec = now_msec > paused_at_msec ? (now_msec - paused_at_msec) : 0;
	app_paused = false;

	if (session_start_sent && pause_seconds >= SESSION_PAUSE_TIMEOUT_SECONDS) {
		// Split session after >= 30 minutes paused. Close the old session at paused_at_unix.
		const int64_t prior_elapsed = CLAMP<int64_t>(paused_at_unix > session_start_unix ? (paused_at_unix - session_start_unix - int64_t(paused_accum_msec / 1000)) : 0, 0, 86400);
		const int64_t total_playtime = _add_total_playtime(prior_elapsed);
		Dictionary props;
		props["seconds"] = prior_elapsed;
		props["total_playtime_seconds"] = total_playtime;
		props["ending"] = "clean";
		if (_can_queue()) {
			Dictionary ev = _build_event("session_end", props);
			if (paused_at_unix > 0) {
				ev["client_time"] = paused_at_unix;
			}
			if (!_install_health_enabled() || !_install_id().is_empty()) {
				if (AnalyticsQueue::append(get_queue_directory(), ev) == OK) {
					queued_since_flush++;
				}
			}
		}
		_clear_session_checkpoint();
		session_start_sent = false;
		session_active_after_reset = false;
		start_session();
	} else {
		paused_accum_msec += pause_msec;
		if (session_start_sent) {
			_save_session_checkpoint(now_unix);
		}
	}
}

void Analytics::notify_shutdown() {
	if (shutdown_notified) {
		return;
	}
	shutdown_notified = true;
	_cancel_send();
	_cancel_delete();
	performance->shutdown(OS::get_singleton() ? OS::get_singleton()->get_ticks_usec() : 0);
	script_errors->shutdown();
	if (debugger_capture_registered) {
		EngineDebugger::unregister_message_capture(SNAME("analytics"));
		debugger_capture_registered = false;
	}
	// This singleton survives ScriptServer. Release signal lambdas before
	// their script language and captures are destroyed.
	for (const StringName &signal : { SNAME("flush_failed"), SNAME("flush_succeeded"), SNAME("event_refused"), SNAME("session_started"), SNAME("consent_changed") }) {
		List<Object::Connection> subscriptions;
		get_signal_connection_list(signal, &subscriptions);
		for (const Object::Connection &connection : subscriptions) {
			disconnect(signal, connection.callable);
		}
	}
	const uint64_t now_msec = OS::get_singleton() ? OS::get_singleton()->get_ticks_msec() : session_start_msec;
	uint64_t active_msec = now_msec > session_start_msec ? (now_msec - session_start_msec) : 0;
	active_msec = active_msec > paused_accum_msec ? (active_msec - paused_accum_msec) : 0;
	const double session_sec = double(active_msec) / 1000.0;
	if (editor_launched_sent) {
		Dictionary props;
		props["session_sec"] = session_sec;
		_enqueue("editor_session_ended", props, true);
	}
	if ((session_start_sent || session_active_after_reset) && _can_queue()) {
		const int64_t elapsed_sec = CLAMP<int64_t>(int64_t(active_msec / 1000), 0, 86400);
		const int64_t total_playtime = _add_total_playtime(elapsed_sec);
		Dictionary props;
		props["seconds"] = elapsed_sec;
		props["session_sec"] = session_sec;
		props["total_playtime_seconds"] = total_playtime;
		props["ending"] = "clean";
		_enqueue("session_end", props, false);
		_enqueue("quit", Dictionary(), false);
		_clear_session_checkpoint();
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

void Analytics::set_consent(const Variant &p_consent) {
	if (p_consent.get_type() == Variant::DICTIONARY) {
		set_telemetry_consent(Dictionary(p_consent));
		return;
	}
	const bool accepted = bool(p_consent);
#ifdef TOOLS_ENABLED
	if (_is_editor_context()) {
		has_consent_override = true;
		consent_override = accepted ? CONSENT_ACCEPTED : CONSENT_DECLINED;
		if (EditorSettings::get_singleton()) {
			EditorSettings::get_singleton()->set_setting("blazium/analytics/consent", accepted ? "accepted" : "declined");
		}
		_apply_consent_side_effects();
		emit_signal(SNAME("consent_changed"), get_telemetry_consent());
		return;
	}
#endif
	has_consent_override = false;
	if (accepted) {
		_renew_unstarted_session();
	}
	const Error err = TelemetryConsent::set_category(TelemetryConsent::CATEGORY_USAGE, accepted ? TelemetryConsent::STATE_ACCEPTED : TelemetryConsent::STATE_DECLINED);
	if (err != OK) {
		has_consent_override = true;
		consent_override = accepted ? CONSENT_ACCEPTED : CONSENT_DECLINED;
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
	return set_consent_from_window(p_choices, 0);
}

// Not for scripts: only TelemetryConsentDialog knows which words the player read.
Error Analytics::set_consent_from_window(const Dictionary &p_choices, int p_window_text) {
	has_consent_override = false;
	// The record of a play session starts with the yes to it, not before. So close
	// the run that began under the older words and start a new session.
	const bool renew = p_window_text >= 2 && session_start_sent && !is_play_session_agreed() && bool(p_choices.get(TelemetryConsent::CATEGORY_USAGE, false));
	if (renew) {
		end_session();
	} else if (bool(p_choices.get(TelemetryConsent::CATEGORY_USAGE, false))) {
		_renew_unstarted_session();
	}
	const Error err = TelemetryConsent::set_choices(p_choices, p_window_text);
	if (err != OK) {
		// The choice already counts for this run, even if it could not be saved.
		_apply_consent_side_effects();
		if (renew) {
			start_session(); // Now, because a later start reads the old answer from the file again.
		}
		return err;
	}
#ifdef TOOLS_ENABLED
	if (_is_editor_context() && p_choices.has(TelemetryConsent::CATEGORY_USAGE) && EditorSettings::get_singleton()) {
		EditorSettings::get_singleton()->set_setting("blazium/analytics/consent", TelemetryConsent::get_category_string(TelemetryConsent::CATEGORY_USAGE));
	}
#endif
	_apply_consent_side_effects();
	if (renew) {
		start_session();
	}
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
	if (p_anonymous && !is_anonymous()) {
		_cancel_send();
	}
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
	// Never fall back to the project display name when app_id is unconfigured.
	return AppIdentity::resolve_app_id(String(ANALYTICS_TEMPLATE_APP_ID), String());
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

String Analytics::get_release_channel() const {
	const String channel = get_build_channel();
	return channel == "release" ? String("stable") : (channel == "prerelease" ? String("beta") : channel);
}

String Analytics::get_device_uid() const {
	// Compatibility accessor. Analytics never requests a hardware identifier.
	return String();
}

String Analytics::get_session_id() const {
	return session_id;
}

bool Analytics::is_play_session_agreed() const {
	return !_is_editor_context() && _can_queue() && get_consent() == "accepted" && TelemetryConsent::get_window_text(TelemetryConsent::CATEGORY_USAGE) >= 2;
}

String Analytics::get_agreed_session_id() const {
	return session_start_sent && is_play_session_agreed() ? session_id : String();
}

String Analytics::get_performance_session_id(const String &p_crash_session) const {
	// Text 3 is the first that names the play session in performance data.
	if (TelemetryConsent::get_category(TelemetryConsent::CATEGORY_PERFORMANCE) != TelemetryConsent::STATE_ACCEPTED ||
			TelemetryConsent::get_window_text(TelemetryConsent::CATEGORY_PERFORMANCE) < 3) {
		return String();
	}
	if (get_consent() == "accepted") {
		if (!is_play_session_agreed()) {
			return String();
		}
		// A crash report has a number of the run only with capture_context.
		return p_crash_session.is_empty() ? get_agreed_session_id() : p_crash_session;
	}
	// Without usage events it is only the number of this run. After a no, the crash
	// report still has the number of the session that ended.
	return p_crash_session == started_session_id ? String() : p_crash_session;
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
	const bool had_active_session = session_start_sent || session_active_after_reset;
	_cancel_send();
	performance->cancel_send();
	queue_dir = String();
	queued_since_flush = 0;
	retries = 0;
	max_batch_events_override = 100;
	draining = false;
	session_halted = false;
	paused_build_key = String();
	next_consent_check = 0;
	boot_sent = false;
	input_pending = false;
	first_input_sent = false;
	editor_launched_sent = false;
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
	// The install ID goes last: if a file before it can't be deleted, the old ID
	// stays, and nothing that is still waiting gets a new one.
	for (const char *name : { "pending_crash.json", "counters.json", "session_state.json", "install_id" }) {
		const String path = dir.path_join(name);
		if (FileAccess::exists(path)) {
			const Error removed = DirAccess::remove_absolute(path);
			if (removed != OK) {
				return removed;
			}
		}
	}
	session_id = _make_session_id();
	session_id_used = false;
	session_start_msec = OS::get_singleton() ? OS::get_singleton()->get_ticks_msec() : 0;
	session_start_unix = Time::get_singleton() ? int64_t(Time::get_singleton()->get_unix_time_from_system()) : 0;
	paused_accum_msec = 0;
	session_start_sent = false;
	// Preserve session_end delivery on shutdown if this run already had an active
	// session and consent remains active, without eagerly recreating install_id.
	session_active_after_reset = had_active_session && _can_queue();
#ifdef MODULE_CRASH_REPORTER_ENABLED
	if (CrashReporter::get_singleton()) {
		CrashReporter::get_singleton()->set_session_id(session_id); // It must not keep the old number.
		CrashReporter::get_singleton()->clean_player_ids(true);
	}
#endif
	performance->forget_unsent(OS::get_singleton()->get_ticks_usec());
	_debugger_push_queue();
	return OK;
}

Error Analytics::delete_my_data() {
	const String raw_install_id = get_install_id();
	const String app = get_app_id();
	const String endpoint = get_endpoint();

	_cancel_send();
	_cancel_delete();
	user_id = String();
	user_properties.clear();
	global_fields.clear();
	player_groups.clear();

	const String dir = get_queue_directory();
	if (!dir.is_empty()) {
#if defined(USE_BREAKPAD) && defined(MODULE_CRASH_REPORTER_ENABLED)
		breakpad_cache_health(nullptr, nullptr);
#endif
		AnalyticsQueue::clear(dir);
		for (const char *name : { "pending_crash.json", "install_id", "counters.json", "session_state.json" }) {
			const String path = dir.path_join(name);
			if (FileAccess::exists(path)) {
				DirAccess::remove_absolute(path);
			}
		}
	}
	queue_dir = String();
	queued_since_flush = 0;
	retries = 0;
	draining = false;
	session_id = _make_session_id();
	session_id_used = false;
	session_start_sent = false;
	session_active_after_reset = false;
#ifdef MODULE_CRASH_REPORTER_ENABLED
	if (CrashReporter::get_singleton()) {
		CrashReporter::get_singleton()->set_session_id(session_id); // It must not keep the old number.
		CrashReporter::get_singleton()->clean_player_ids(true);
	}
#endif
	// Bug reports of the player that wait on this device. In the editor they belong to the open project, so they stay.
	if (!_is_editor_context() && Engine::get_singleton()->has_singleton("BlaziumGames")) {
		if (Object *games = Engine::get_singleton()->get_singleton_object("BlaziumGames")) {
			games->call("clear_saved_bug_reports");
		}
	}
	performance->forget_unsent(OS::get_singleton()->get_ticks_usec());
	_debugger_push_queue();

	if (!raw_install_id.is_empty() && !app.is_empty() && !endpoint.is_empty() &&
			!app.contains("\r") && !app.contains("\n")) {
		Dictionary payload;
		payload["install_id"] = raw_install_id;
		const Vector<uint8_t> body_bytes = JSON::stringify(payload, "", false).to_utf8_buffer();
		int timeout_sec = 15;
		if (ProjectSettings::get_singleton() && ProjectSettings::get_singleton()->has_setting("application/analytics/timeout_sec")) {
			timeout_sec = MAX((int)GLOBAL_GET("application/analytics/timeout_sec"), 1);
		}
		delete_request = memnew(AnalyticsHTTP);
		delete_request->start_delete(endpoint, app, body_bytes, timeout_sec, _setting_bool("application/analytics/verify_tls", true));
	}
	return OK;
}

void Analytics::_prepare_crash_event() {
#ifdef MODULE_CRASH_REPORTER_ENABLED
	CrashReporter *cr = CrashReporter::get_singleton();
	if (cr) {
		cr->update_player_ids();
	}
#endif
#if defined(USE_BREAKPAD) && defined(MODULE_CRASH_REPORTER_ENABLED)
	breakpad_cache_health(nullptr, nullptr);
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
				event["client_time"] = int64_t(FileAccess::get_modified_time(path));
				if (prior.has("event_id")) {
					event["event_id"] = prior["event_id"];
				}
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

void Analytics::set_test_mode(bool p_enabled) {
	has_test_mode_override = true;
	test_mode_override = p_enabled;
}

bool Analytics::is_test_mode() const {
	if (has_test_mode_override) {
		return test_mode_override;
	}
	// The events of the editor itself are no tests of the project.
	if (_is_editor_context()) {
		return false;
	}
	if (_setting_bool("application/analytics/test_mode", false)) {
		return true;
	}
#ifdef TOOLS_ENABLED
	// A game that was started with Play in the editor. It is connected to the editor's debugger.
	return EngineDebugger::is_active() && _setting_bool("application/analytics/test_mode_in_editor", true);
#else
	return false;
#endif
}

void Analytics::set_config_version(const String &p_version) {
	config_version = p_version.strip_edges().left(64);
}

String Analytics::get_config_version() const {
	return config_version;
}

void Analytics::set_experiment_version(const String &p_version) {
	experiment_version = p_version.strip_edges().left(64);
}

String Analytics::get_experiment_version() const {
	return experiment_version;
}

void Analytics::track(const String &p_event, const Dictionary &p_properties) {
	const String name = p_event.strip_edges();
	if (!_is_valid_event_name(name)) {
		_emit_refused(name, "event name must match ^[a-z][a-z0-9_.-]{0,63}$");
		return;
	}
	_enqueue(name, p_properties, _is_editor_context());
}

void Analytics::level_start(const String &p_level, const Dictionary &p_fields) {
	const String level = p_level.strip_edges();
	if (level.is_empty() || level.length() > 128) {
		_emit_refused("level_start", "level_start.level must be 1 to 128 characters");
		return;
	}
	Dictionary fields = p_fields.duplicate();
	fields["level"] = level;
	if (!fields.has("attempt")) {
		fields["attempt"] = _next_level_attempt(level);
	}
	_enqueue("level_start", fields, _is_editor_context());
}

void Analytics::level_complete(const String &p_level, const Dictionary &p_fields) {
	const String level = p_level.strip_edges();
	if (level.is_empty() || level.length() > 128) {
		_emit_refused("level_complete", "level_complete.level must be 1 to 128 characters");
		return;
	}
	Dictionary fields = p_fields.duplicate();
	fields["level"] = level;
	if (!fields.has("attempt")) {
		const int current = _current_level_attempt(level);
		if (current > 0) {
			fields["attempt"] = current;
		}
	}
	_enqueue("level_complete", fields, _is_editor_context());
}

void Analytics::level_fail(const String &p_level, const Dictionary &p_fields) {
	const String level = p_level.strip_edges();
	if (level.is_empty() || level.length() > 128) {
		_emit_refused("level_fail", "level_fail.level must be 1 to 128 characters");
		return;
	}
	Dictionary fields = p_fields.duplicate();
	fields["level"] = level;
	if (!fields.has("attempt")) {
		const int current = _current_level_attempt(level);
		if (current > 0) {
			fields["attempt"] = current;
		}
	}
	_enqueue("level_fail", fields, _is_editor_context());
}

void Analytics::currency_earned(const String &p_currency, double p_amount, const Dictionary &p_fields) {
	const String currency = p_currency.strip_edges();
	if (currency.is_empty() || currency.length() > 64) {
		_emit_refused("currency_earned", "currency_earned.currency must be 1 to 64 characters");
		return;
	}
	if (!std::isfinite(p_amount) || p_amount <= 0.0) {
		_emit_refused("currency_earned", "currency_earned.amount must be greater than 0");
		return;
	}
	Dictionary fields = p_fields.duplicate();
	fields["currency"] = currency;
	if (std::floor(p_amount) == p_amount && p_amount <= double(INT64_MAX)) {
		fields["amount"] = int64_t(p_amount);
	} else {
		fields["amount"] = p_amount;
	}
	_enqueue("currency_earned", fields, _is_editor_context());
}

void Analytics::currency_spent(const String &p_currency, double p_amount, const Dictionary &p_fields) {
	const String currency = p_currency.strip_edges();
	if (currency.is_empty() || currency.length() > 64) {
		_emit_refused("currency_spent", "currency_spent.currency must be 1 to 64 characters");
		return;
	}
	if (!std::isfinite(p_amount) || p_amount <= 0.0) {
		_emit_refused("currency_spent", "currency_spent.amount must be greater than 0");
		return;
	}
	Dictionary fields = p_fields.duplicate();
	fields["currency"] = currency;
	if (std::floor(p_amount) == p_amount && p_amount <= double(INT64_MAX)) {
		fields["amount"] = int64_t(p_amount);
	} else {
		fields["amount"] = p_amount;
	}
	_enqueue("currency_spent", fields, _is_editor_context());
}

void Analytics::item_acquired(const String &p_item_id, const Dictionary &p_fields) {
	const String item_id = p_item_id.strip_edges();
	if (item_id.is_empty() || item_id.length() > 128) {
		_emit_refused("item_acquired", "item_acquired.item_id must be 1 to 128 characters");
		return;
	}
	Dictionary fields = p_fields.duplicate();
	fields["item_id"] = item_id;
	_enqueue("item_acquired", fields, _is_editor_context());
}

void Analytics::item_used(const String &p_item_id, const Dictionary &p_fields) {
	const String item_id = p_item_id.strip_edges();
	if (item_id.is_empty() || item_id.length() > 128) {
		_emit_refused("item_used", "item_used.item_id must be 1 to 128 characters");
		return;
	}
	Dictionary fields = p_fields.duplicate();
	fields["item_id"] = item_id;
	_enqueue("item_used", fields, _is_editor_context());
}

void Analytics::purchase(const String &p_currency, int64_t p_amount_cents, const String &p_item_id, const Dictionary &p_fields) {
	const String currency = p_currency.strip_edges();
	if (!_is_valid_iso_currency(currency)) {
		_emit_refused("purchase", "purchase.currency must be an uppercase 3-letter ISO 4217 code (such as USD)");
		return;
	}
	if (p_amount_cents < 0) {
		_emit_refused("purchase", "purchase.amount must be a non-negative integer in cents");
		return;
	}
	const String item_id = p_item_id.strip_edges();
	if (item_id.is_empty() || item_id.length() > 128) {
		_emit_refused("purchase", "purchase.item_id must be 1 to 128 characters");
		return;
	}
	Dictionary fields = p_fields.duplicate();
	fields["currency"] = currency;
	fields["amount"] = p_amount_cents;
	fields["item_id"] = item_id;
	_enqueue("purchase", fields, _is_editor_context());
}

void Analytics::ad_event(AdAction p_action, AdType p_ad_type, const Dictionary &p_fields) {
	const String action = _ad_action_name(p_action);
	if (action.is_empty()) {
		_emit_refused("ad_event", "ad_event.action must be a valid Analytics.AdAction value");
		return;
	}
	const String ad_type = _ad_type_name(p_ad_type);
	if (ad_type.is_empty()) {
		_emit_refused("ad_event", "ad_event.ad_type must be a valid Analytics.AdType value");
		return;
	}
	Dictionary fields = p_fields.duplicate();
	fields["action"] = action;
	fields["ad_type"] = ad_type;
	_enqueue("ad_event", fields, _is_editor_context());
}

void Analytics::error_event(ErrorSeverity p_severity, const String &p_message, const Dictionary &p_fields) {
	const String severity = _error_severity_name(p_severity);
	if (severity.is_empty()) {
		_emit_refused("error_event", "error_event.severity must be a valid Analytics.ErrorSeverity value");
		return;
	}
	if (p_message.strip_edges().is_empty()) {
		_emit_refused("error_event", "error_event.message must not be empty");
		return;
	}
	Dictionary fields = p_fields.duplicate();
	fields["severity"] = severity;
	fields["message"] = p_message;
	_enqueue("error_event", fields, _is_editor_context());
}

void Analytics::screen(const String &p_screen_name, const Dictionary &p_fields) {
	const String screen_name = p_screen_name.strip_edges();
	if (screen_name.is_empty() || screen_name.length() > 128) {
		_emit_refused("ui_action", "screen name must be 1 to 128 characters");
		return;
	}
	Dictionary fields = p_fields.duplicate();
	if (!fields.has("name")) {
		fields["name"] = "screen_view";
	}
	fields["screen"] = screen_name;
	_enqueue("ui_action", fields, _is_editor_context());
}

void Analytics::match_start(const Dictionary &p_fields) {
	_enqueue("match_start", p_fields, _is_editor_context());
}

void Analytics::match_end(const Dictionary &p_fields) {
	_enqueue("match_end", p_fields, _is_editor_context());
}

void Analytics::tutorial_step(int p_step, const Dictionary &p_fields) {
	if (p_step < 0) {
		_emit_refused("tutorial_step", "tutorial_step.step must be 0 or greater");
		return;
	}
	Dictionary fields = p_fields.duplicate();
	fields["step"] = p_step;
	_enqueue("tutorial_step", fields, _is_editor_context());
}

void Analytics::ui_action(const String &p_name, const Dictionary &p_fields) {
	const String action_name = p_name.strip_edges();
	if (action_name.is_empty() || action_name.length() > 128) {
		_emit_refused("ui_action", "ui_action.name must be 1 to 128 characters");
		return;
	}
	Dictionary fields = p_fields.duplicate();
	fields["name"] = action_name;
	_enqueue("ui_action", fields, _is_editor_context());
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
	// Merge into existing user properties instead of wiping prior keys.
	const Array keys = p_properties.keys();
	for (int i = 0; i < keys.size(); i++) {
		const Variant &key = keys[i];
		const Variant &val = p_properties[key];
		if (val.get_type() == Variant::NIL) {
			user_properties.erase(key);
		} else {
			user_properties[key] = val;
		}
	}
}

void Analytics::set_global_fields(const Dictionary &p_fields) {
	const Array keys = p_fields.keys();
	for (int i = 0; i < keys.size(); i++) {
		const String key = String(keys[i]);
		if (key.is_empty() || _is_reserved_envelope_key(key)) {
			continue;
		}
		const Variant &val = p_fields[keys[i]];
		if (val.get_type() == Variant::NIL || (val.get_type() == Variant::STRING && String(val).is_empty())) {
			global_fields.erase(key);
		} else {
			global_fields[key] = val;
		}
	}
}

Dictionary Analytics::get_global_fields() const {
	return global_fields.duplicate();
}

void Analytics::clear_global_fields() {
	global_fields.clear();
}

void Analytics::set_player_group(const String &p_group, const String &p_value) {
	if (is_restricted_session()) {
		return;
	}
	const String key = p_group.strip_edges();
	if (key.is_empty() || _is_reserved_envelope_key(key)) {
		return;
	}
	const String val = p_value.strip_edges();
	if (val.is_empty()) {
		player_groups.erase(key);
	} else {
		player_groups[key] = val;
	}
}

Dictionary Analytics::get_player_groups() const {
	return player_groups.duplicate();
}

void Analytics::_initialize_queue() {
	const String dir = get_queue_directory();
	if (dir == queue_dir) {
		return;
	}
	const TypedArray<Dictionary> existing = AnalyticsQueue::load(dir);
	TypedArray<Dictionary> keep;
	const String current_app = get_app_id();
	for (int i = 0; i < existing.size(); i++) {
		Dictionary event = existing[i];
		// Never send a pre-upgrade hardware identifier or another app's queue.
		if (event.has("device_uid") || event.has("install_id")) {
			continue;
		}
		if (!current_app.is_empty() && String(event.get("app_id", String())) != current_app) {
			continue;
		}
		if (!event.has("event_id")) {
			event["event_id"] = _make_session_id();
		}
		if (!event.has("client_time") && event.has("timestamp")) {
			event["client_time"] = Time::get_singleton()->get_unix_time_from_datetime_string(event["timestamp"]);
		}
		if (String(event.get("event", String())) == "session_end" && !event.has("seconds")) {
			const Dictionary props = event.get("properties", Dictionary());
			event["seconds"] = CLAMP(int(props.get("session_sec", 0)), 0, 86400);
		}
		keep.push_back(event);
	}
	if (AnalyticsQueue::replace(dir, keep) == OK) {
		queue_dir = dir;
		queued_since_flush = keep.size();
		draining = !keep.is_empty();
		next_flush = (OS::get_singleton() ? OS::get_singleton()->get_ticks_msec() : 0) + 30000;
	}
}

void Analytics::_cancel_send() {
	if (request) {
		memdelete(request);
		request = nullptr;
	}
	sending_ids.clear();
	sending_event_names.clear();
	sending_count = 0;
	sending_app = String();
	sending_build = String();
}

void Analytics::_cancel_delete() {
	if (delete_request) {
		memdelete(delete_request);
		delete_request = nullptr;
	}
}

void Analytics::_retry(const String &p_error, int p_min_delay_sec) {
	// Exponential backoff: 2s initial, multiplier 2, cap 300s, +/-25% jitter.
	const uint64_t base_sec = MIN<uint64_t>(300, uint64_t(2) << MIN(retries, 8));
	retries = MIN(retries + 1, 8);
	const uint64_t base_ms = base_sec * 1000;
	const uint64_t jitter_span = MAX<uint64_t>(1, base_ms / 2);
	const uint64_t jittered = (base_ms * 3) / 4 + (Math::rand() % jitter_span);
	const uint64_t min_ms = p_min_delay_sec > 0 ? uint64_t(p_min_delay_sec) * 1000 : 0;
	const uint64_t delay_ms = MAX(jittered, min_ms);
	const uint64_t now = OS::get_singleton() ? OS::get_singleton()->get_ticks_msec() : 0;
	next_flush = now + delay_ms;
	draining = false;
	emit_signal(SNAME("flush_failed"), p_error);
}

void Analytics::notify_background(bool p_background) {
	performance->set_background(p_background, OS::get_singleton()->get_ticks_usec());
	if (p_background) {
		script_errors->store(); // A phone may end the game at any moment.
	}
}

void Analytics::set_performance_quality(const String &p_quality) {
	ERR_FAIL_COND_MSG(!Thread::is_main_thread(), "Call set_performance_quality() on the main thread.");
	performance->set_quality(p_quality);
}

void Analytics::set_performance_filter(const Callable &p_filter) {
	ERR_FAIL_COND_MSG(!Thread::is_main_thread(), "Call set_performance_filter() on the main thread.");
	performance->set_filter(p_filter);
}

bool Analytics::count(const String &p_metric, double p_value, const String &p_unit, const Dictionary &p_attributes) {
	ERR_FAIL_COND_V_MSG(!Thread::is_main_thread(), false, "Call count() on the main thread.");
	return performance->add_custom(OS::get_singleton()->get_ticks_usec(), PerformanceMetrics::CUSTOM_COUNTER, p_metric, p_value, p_unit, p_attributes);
}

bool Analytics::gauge(const String &p_metric, double p_value, const String &p_unit, const Dictionary &p_attributes) {
	ERR_FAIL_COND_V_MSG(!Thread::is_main_thread(), false, "Call gauge() on the main thread.");
	return performance->add_custom(OS::get_singleton()->get_ticks_usec(), PerformanceMetrics::CUSTOM_GAUGE, p_metric, p_value, p_unit, p_attributes);
}

bool Analytics::distribution(const String &p_metric, double p_value, const String &p_unit, const Dictionary &p_attributes) {
	ERR_FAIL_COND_V_MSG(!Thread::is_main_thread(), false, "Call distribution() on the main thread.");
	return performance->add_custom(OS::get_singleton()->get_ticks_usec(), PerformanceMetrics::CUSTOM_DISTRIBUTION, p_metric, p_value, p_unit, p_attributes);
}

bool Analytics::set_metric_attributes(const Dictionary &p_attributes) {
	ERR_FAIL_COND_V_MSG(!Thread::is_main_thread(), false, "Call set_metric_attributes() on the main thread.");
	return performance->set_custom_attributes(p_attributes);
}

void Analytics::notify_input() {
	if (!first_input_sent && !input_pending && session_start_sent) {
		input_pending = true;
		first_input_msec = OS::get_singleton()->get_ticks_msec() - session_start_msec;
	}
}

void Analytics::process_frame() {
#ifdef ANALYTICS_ENABLED
	if (shutdown_notified) {
		return;
	}
	frame_loop_started = true;
	const Node *scene = SceneTree::get_singleton() ? SceneTree::get_singleton()->get_current_scene() : nullptr;
	const uint64_t scene_id = scene ? uint64_t(scene->get_instance_id()) : 0;
	performance->process(OS::get_singleton()->get_ticks_usec(), scene_id);
	script_errors->process(OS::get_singleton()->get_ticks_usec(), scene_id);
	_ensure_debugger_capture();
	if (delete_request && delete_request->poll()) {
		const int http_code = delete_request->get_response_code();
		const int err_code = delete_request->get_error_code();
		const String msg = delete_request->get_accepted() > 0 ? String("Telemetry data deleted.") : delete_request->get_error();
		_record_answer(http_code, delete_request->get_accepted() > 0 ? 1 : 0, 0, err_code, msg);
		_cancel_delete();
	}
	const uint64_t now = OS::get_singleton()->get_ticks_msec();
	if (!session_start_sent && !editor_launched_sent) {
		if (now < next_consent_check) {
			return;
		}
		next_consent_check = now + 1000;
		if (!_can_queue()) {
			if (!_can_flush()) {
				return;
			}
		} else if (_is_editor_context()) {
			notify_editor_ready();
		} else {
			report_user_data_dir_ready();
		}
	}
	if (session_start_sent && !boot_sent) {
		Dictionary props;
		// The session can start in this very call, after now was read.
		props["ms"] = OS::get_singleton()->get_ticks_msec() - session_start_msec;
		_enqueue("boot_ok", props, false);
		boot_sent = true;
	}
	if (session_start_sent && input_pending && !first_input_sent) {
		Dictionary props;
		props["ms"] = first_input_msec;
		_enqueue("first_input", props, false);
		first_input_sent = true;
		input_pending = false;
	}
	if (session_start_sent && !app_paused && now >= last_heartbeat_msec + 60000) {
		last_heartbeat_msec = now;
		if (Time::get_singleton()) {
			_save_session_checkpoint(int64_t(Time::get_singleton()->get_unix_time_from_system()));
		}
	}
	if (request) {
		if (!request->poll()) {
			return;
		}
		const int accepted = request->get_accepted();
		const int http_code = request->get_response_code();
		const int err_code = request->get_error_code();
		const int retry_after = request->get_retry_after_sec();
		const Array rejected = request->get_rejected();
		const Dictionary hints = request->get_hints();
		const String message = request->get_error();
		const Dictionary completed = sending_ids.duplicate();
		const Vector<String> sent_names = sending_event_names;
		const int sent_count = sending_count;
		const String sent_app = sending_app;
		const String sent_build = sending_build;
		_cancel_send();

		if (http_code == 202 && accepted >= 0) {
			HashSet<int> refused_rows;
			for (int i = 0; i < rejected.size(); i++) {
				const Dictionary rej = rejected[i];
				refused_rows.insert(int(rej.get("index", -1)));
				const int idx = int(rej.get("index", -1));
				const int rcode = int(rej.get("code", 0));
				const String rmsg = String(rej.get("message", String()));
				const String ev_name = (idx >= 0 && idx < sent_names.size()) ? sent_names[idx] : String("unknown");
				const String reason = rcode > 0 ? vformat("%d: %s", rcode, rmsg) : rmsg;
				_emit_refused(ev_name, reason, true);
			}
			if (is_test_mode()) {
				for (int i = 0; i < sent_names.size(); i++) {
					if (refused_rows.has(i)) {
						continue; // Said above.
					}
					if (hints.has(i)) {
						WARN_PRINT(vformat("[Blazium test] %s: accepted, but %s", sent_names[i], String(hints[i])));
					} else {
						print_line(vformat("[Blazium test] %s: accepted.", sent_names[i]));
					}
				}
			}
			_record_answer(202, accepted, rejected.size(), 0, rejected.is_empty() ? vformat("Accepted %d event(s).", accepted) : vformat("Accepted %d, rejected %d.", accepted, rejected.size()));
			if (AnalyticsQueue::acknowledge(queue_dir, completed) != OK) {
				_retry("Could not update the local analytics queue.");
				return;
			}
			retries = 0;
			max_batch_events_override = 100;
			next_flush = now + 30000;
			_debugger_push_queue();
			emit_signal(SNAME("flush_succeeded"), accepted);
			return;
		}

		// Permanent 403 build/app/project errors MUST NOT retry indefinitely.
		if (http_code == 403) {
			draining = false;
			next_flush = UINT64_MAX;
			_record_answer(403, 0, sent_count, err_code, message);
			if (err_code == 4033) {
				session_halted = true;
				WARN_PRINT(vformat("Analytics: reporting is disabled or paused for this project (%s). Halting analytics for the current session.", message));
			} else {
				paused_build_key = sent_app + "|" + sent_build;
				WARN_PRINT(vformat("Analytics: server rejected app_id='%s' build_id='%s' (%s). Automatic retries are paused for this build. Check application/analytics/app_id, application/analytics/build_id, and build registration.", sent_app, sent_build, message));
			}
			_debugger_push_queue();
			emit_signal(SNAME("flush_failed"), message);
			return;
		}

		if (http_code == 401) {
			session_halted = true;
			draining = false;
			next_flush = UINT64_MAX;
			_record_answer(401, 0, sent_count, err_code, message);
			WARN_PRINT(vformat("Analytics: authentication failed (%s). Stopping retries for the current session.", message));
			_debugger_push_queue();
			emit_signal(SNAME("flush_failed"), message);
			return;
		}

		if (http_code == 400) {
			// Drop malformed batch so it cannot poison the queue indefinitely.
			_record_answer(400, 0, sent_count, err_code, message);
			WARN_PRINT(vformat("Analytics: dropping malformed batch (%s).", message));
			AnalyticsQueue::acknowledge(queue_dir, completed);
			retries = 0;
			next_flush = now + 30000;
			_debugger_push_queue();
			emit_signal(SNAME("flush_failed"), message);
			return;
		}

		if (http_code == 413) {
			_record_answer(413, 0, sent_count, err_code > 0 ? err_code : 4130, message);
			if (sent_count > 1) {
				max_batch_events_override = MAX(1, sent_count / 2);
				draining = true;
				next_flush = now + 1000;
				emit_signal(SNAME("flush_failed"), message);
			} else {
				const String ev_name = sent_names.is_empty() ? String("unknown") : sent_names[0];
				_emit_refused(ev_name, "4130: larger than 4 KiB", true);
				AnalyticsQueue::acknowledge(queue_dir, completed);
				retries = 0;
				next_flush = now + 30000;
				_debugger_push_queue();
				emit_signal(SNAME("flush_failed"), message);
			}
			return;
		}

		if (http_code == 429) {
			_record_answer(429, 0, 0, err_code > 0 ? err_code : 4290, message);
			_retry(message, retry_after);
			return;
		}

		if (is_test_mode() && retries == 0) {
			WARN_PRINT(vformat("[Blazium test] %s: not sent. %s", sent_names.is_empty() ? String("events") : sent_names[0], message));
		}
		// 5xx, network errors, or incomplete 202 acknowledgments retain the queue
		// with unchanged event_id values and retry with exponential backoff.
		_record_answer(http_code, 0, 0, err_code, message);
		_retry(message);
		return;
	}
	if (session_halted || is_build_paused()) {
		return;
	}
	if (now >= next_flush || (retries == 0 && (draining || queued_since_flush >= 50 || (is_test_mode() && queued_since_flush > 0)))) {
		next_flush = now + 30000;
		if (_can_flush()) {
			flush();
		}
	}
#endif
}

void Analytics::flush() {
	if (shutdown_notified || request) {
		return;
	}
	if (!_can_flush()) {
		emit_signal(SNAME("flush_failed"), "Analytics is not enabled.");
		return;
	}
	performance->send(OS::get_singleton()->get_ticks_usec());
	if (session_halted) {
		emit_signal(SNAME("flush_failed"), "Analytics reporting is halted for the current session.");
		return;
	}
	const String app = get_app_id();
	if (app.is_empty()) {
		_warn_missing_app_id_if_needed();
		emit_signal(SNAME("flush_failed"), "Analytics app_id is missing. Set application/analytics/app_id in Project Settings.");
		return;
	}
	if (is_build_paused()) {
		emit_signal(SNAME("flush_failed"), "Analytics retries are paused for this app/build after HTTP 403.");
		return;
	}
	_initialize_queue();
	if (queue_dir.is_empty()) {
		_retry("Could not open the analytics queue.");
		return;
	}
	const String endpoint = get_endpoint();
	if (endpoint.is_empty()) {
		_retry("Empty analytics endpoint.");
		return;
	}
	const String install = _install_id();
	const bool anonymous = is_anonymous();
	const bool crashes = _setting_bool("application/analytics/record_crash_events", false) && is_category_allowed(TelemetryConsent::CATEGORY_CRASHES);
	const int batch_cap = CLAMP(max_batch_events_override, 1, 100);
	const TypedArray<Dictionary> events = AnalyticsQueue::load(queue_dir, batch_cap + 1);
	const bool sessions_agreed = is_play_session_agreed();
	bool batch_agreed = false;
	String build;
	String batch_os = _normalized_platform();
	String batch_arch = Engine::get_singleton() ? Engine::get_singleton()->get_architecture_name() : String();
	String batch_channel = get_release_channel();

	String body = "{";
	if (!_is_editor_context()) {
		body += "\"os\":" + JSON::stringify(batch_os) + ",";
		if (!batch_arch.is_empty()) {
			body += "\"arch\":" + JSON::stringify(batch_arch) + ",";
		}
		body += "\"channel\":" + JSON::stringify(batch_channel) + ",";
	}
	if (_is_editor_context()) {
		body += "\"editor\":true,";
	}
#ifdef DEBUG_ENABLED
	body += "\"debug_build\":true,";
#endif
	if (AppIdentity::is_own_computer(get_app_id())) {
		body += "\"origin\":\"developer\",";
	}
	if (is_test_mode()) {
		body += "\"editor_test\":true,";
	}
	// The service corrects the event times when this clock is wrong. Each attempt builds a new body.
	body += "\"sent_at\":" + itos(int64_t(Time::get_singleton()->get_unix_time_from_system())) + ",";
	body += "\"partial\":true,\"events\":[";
	int bytes = body.utf8().length() + 2;
	int count = 0;
	sending_ids.clear();
	sending_event_names.clear();
	for (int i = 0; i < events.size() && i < batch_cap; i++) {
		const Dictionary row = events[i];
		const String id = row.get("event_id", String());
		const String row_build = row.get("build_id", get_build_id());
		const String ev_name = String(row.get("event", String()));
		const bool row_agreed = sessions_agreed && bool(row.get("_sessions_agreed", false));
		if (count && (row_build != build || row_agreed != batch_agreed)) {
			break;
		}
		Dictionary event = row.duplicate(true);
		const bool health = event.get("_install_health", false);
		event.erase("_install_health");
		event.erase("_sessions_agreed");
		// A privacy setting may have changed after the row was written.
		if (!_can_queue_event(ev_name) || (anonymous && !bool(row.get("anonymous", false))) || row.has("device_uid") || row.has("install_id") ||
				String(row.get("app_id", String())) != app ||
				(health && (install.is_empty() || (!crashes && ev_name == "crash")))) {
			sending_ids[id] = true;
			continue;
		}
		if (health) {
			event["install_id"] = install;
		}
		const String line = JSON::stringify(event, "", false);
		const int size = line.utf8().length() + (count ? 1 : 0);
		if (size + bytes > AnalyticsQueue::MAX_BATCH_BYTES) {
			if (!count) {
				sending_ids[id] = true; // A single oversize event cannot be sent.
				_emit_refused(ev_name, "4130: larger than 256 KiB batch limit", true);
			}
			break;
		}
		sending_ids[id] = true;
		sending_event_names.push_back(ev_name);
		build = row_build;
		batch_agreed = row_agreed;
		if (count > 0) {
			body += ",";
		}
		body += line;
		bytes += size;
		count++;
	}
	queued_since_flush = 0;
	draining = events.size() > sending_ids.size();
	// A sign of life is made only when it is sent. It never waits in the queue.
	const uint64_t alive_now = OS::get_singleton()->get_ticks_msec();
	if (!draining && session_start_sent && !app_paused && alive_now >= next_alive_msec && sessions_agreed && !install.is_empty() &&
			(!count || (batch_agreed && build == get_build_id()))) {
		Dictionary alive;
		alive["event"] = "session_alive";
		alive["session_id"] = session_id;
		alive["client_time"] = int64_t(Time::get_singleton()->get_unix_time_from_system());
		Dictionary fields;
		const Node *scene = SceneTree::get_singleton() ? SceneTree::get_singleton()->get_current_scene() : nullptr;
		if (scene) {
			fields["scene"] = scene->get_scene_file_path().is_empty() ? String(scene->get_name()) : scene->get_scene_file_path();
		}
		if (script_errors->get_log() && is_category_allowed(TelemetryConsent::CATEGORY_ERRORS)) {
			fields["errors"] = int64_t(script_errors->get_log()->get_total() - errors_before_session);
		}
		alive["properties"] = fields;
		body += (count ? "," : "") + JSON::stringify(alive, "", false);
		sending_event_names.push_back("session_alive");
		build = get_build_id();
		batch_agreed = true;
		count++;
		next_alive_msec = alive_now + 60000;
	}
	if (!count) {
		const Error status = AnalyticsQueue::acknowledge(queue_dir, sending_ids);
		sending_ids.clear();
		sending_event_names.clear();
		if (status != OK) {
			_retry("Could not update the local analytics queue.");
			return;
		}
		retries = 0;
		next_flush = OS::get_singleton()->get_ticks_msec() + 30000;
		_debugger_push_queue();
		return;
	}
	if (build.is_empty() || app.contains("\r") || app.contains("\n") || build.contains("\r") || build.contains("\n")) {
		sending_ids.clear();
		sending_event_names.clear();
		emit_signal(SNAME("flush_failed"), "Check the analytics app and build IDs.");
		return;
	}
	if (!paused_build_key.is_empty() && paused_build_key == (app + "|" + build)) {
		sending_ids.clear();
		sending_event_names.clear();
		emit_signal(SNAME("flush_failed"), "Analytics retries are paused for this app/build after HTTP 403.");
		return;
	}
	body += batch_agreed ? "],\"sessions_agreed\":true}" : "]}";
	sending_count = count;
	sending_app = app;
	sending_build = build;
	int timeout_sec = 15;
	if (ProjectSettings::get_singleton() && ProjectSettings::get_singleton()->has_setting("application/analytics/timeout_sec")) {
		timeout_sec = MAX((int)GLOBAL_GET("application/analytics/timeout_sec"), 1);
	}
	request = memnew(AnalyticsHTTP);
	request->start(AnalyticsHTTP::normalize_endpoint(endpoint), app, build, body.to_utf8_buffer(), count, timeout_sec, _setting_bool("application/analytics/verify_tls", true));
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
	cfg["platform"] = _normalized_platform();
	cfg["sdk_name"] = "blazium-engine";
	cfg["sdk_version"] = String(GODOT_VERSION_NUMBER);
	cfg["engine_version"] = String(GODOT_VERSION_FULL_NAME);
	cfg["session_id"] = session_id;
	cfg["device_uid"] = get_device_uid();
	cfg["endpoint"] = get_endpoint();
	cfg["queue_dir"] = get_queue_directory();
	cfg["queue_size"] = get_queue_size();
	cfg["editor_context"] = _is_editor_context();
	cfg["test_mode"] = is_test_mode();
	cfg["build_paused"] = is_build_paused();
	cfg["session_halted"] = is_session_halted();
	return cfg;
}

Array Analytics::get_recent_answers() const {
	return recent_answers.duplicate(true);
}

Array Analytics::get_recent_refused_events() const {
	return recent_refused.duplicate(true);
}

Array Analytics::get_queued_events_preview(int p_limit) const {
	Array out;
	const int limit = CLAMP(p_limit, 1, 100);
	const TypedArray<Dictionary> rows = AnalyticsQueue::load(get_queue_directory(), limit);
	for (int i = 0; i < rows.size(); i++) {
		const Dictionary row = rows[i];
		Dictionary item;
		item["event"] = row.get("event", String());
		item["event_id"] = row.get("event_id", String());
		item["session_id"] = row.get("session_id", String());
		item["timestamp"] = row.get("timestamp", String());
		item["client_time"] = row.get("client_time", 0);
		item["properties"] = row.get("properties", Dictionary());
		out.push_back(item);
	}
	return out;
}

#ifdef TESTS_ENABLED
void Analytics::_reset_for_testing() {
	_cancel_send();
	_cancel_delete();
	shutdown_notified = false;
	editor_launched_sent = false;
	session_start_sent = false;
	session_active_after_reset = false;
	boot_sent = false;
	input_pending = false;
	first_input_sent = false;
	first_input_msec = 0;
	next_flush = 0;
	next_consent_check = 0;
	retries = 0;
	queued_since_flush = 0;
	max_batch_events_override = 100;
	draining = false;
	session_halted = false;
	paused_build_key = String();
	queue_dir = String();
	app_paused = false;
	paused_at_unix = 0;
	paused_at_msec = 0;
	paused_accum_msec = 0;
	has_consent_override = false;
	consent_override = CONSENT_UNSET;
	has_anonymous_override = false;
	anonymous_override = true;
	has_test_mode_override = false;
	test_mode_override = false;
	missing_app_id_warned = false;
	user_id = String();
	user_properties.clear();
	global_fields.clear();
	player_groups.clear();
	config_version = String();
	experiment_version = String();
	recent_answers.clear();
	recent_refused.clear();
	session_id = _make_session_id();
	session_id_used = false;
	started_session_id = String();
	session_start_msec = OS::get_singleton() ? OS::get_singleton()->get_ticks_msec() : 0;
	session_start_unix = Time::get_singleton() ? int64_t(Time::get_singleton()->get_unix_time_from_system()) : 0;
}
#endif

void Analytics::_bind_methods() {
	ClassDB::bind_method(D_METHOD("is_available"), &Analytics::is_available);
	ClassDB::bind_method(D_METHOD("is_enabled"), &Analytics::is_enabled);
	ClassDB::bind_method(D_METHOD("get_consent"), &Analytics::get_consent);
	ClassDB::bind_method(D_METHOD("set_consent", "consent"), &Analytics::set_consent);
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
	ClassDB::bind_method(D_METHOD("get_session_id"), &Analytics::get_session_id);
	ClassDB::bind_method(D_METHOD("reset_install_id"), &Analytics::reset_install_id);
	ClassDB::bind_method(D_METHOD("delete_my_data"), &Analytics::delete_my_data);

	ClassDB::bind_method(D_METHOD("set_test_mode", "enabled"), &Analytics::set_test_mode);
	ClassDB::bind_method(D_METHOD("is_test_mode"), &Analytics::is_test_mode);
	ClassDB::bind_method(D_METHOD("set_config_version", "version"), &Analytics::set_config_version);
	ClassDB::bind_method(D_METHOD("get_config_version"), &Analytics::get_config_version);
	ClassDB::bind_method(D_METHOD("set_experiment_version", "version"), &Analytics::set_experiment_version);
	ClassDB::bind_method(D_METHOD("get_experiment_version"), &Analytics::get_experiment_version);

	ClassDB::bind_method(D_METHOD("track", "event", "properties"), &Analytics::track, DEFVAL(Dictionary()));
	ClassDB::bind_method(D_METHOD("level_start", "level", "fields"), &Analytics::level_start, DEFVAL(Dictionary()));
	ClassDB::bind_method(D_METHOD("level_complete", "level", "fields"), &Analytics::level_complete, DEFVAL(Dictionary()));
	ClassDB::bind_method(D_METHOD("level_fail", "level", "fields"), &Analytics::level_fail, DEFVAL(Dictionary()));
	ClassDB::bind_method(D_METHOD("currency_earned", "currency", "amount", "fields"), &Analytics::currency_earned, DEFVAL(Dictionary()));
	ClassDB::bind_method(D_METHOD("currency_spent", "currency", "amount", "fields"), &Analytics::currency_spent, DEFVAL(Dictionary()));
	ClassDB::bind_method(D_METHOD("item_acquired", "item_id", "fields"), &Analytics::item_acquired, DEFVAL(Dictionary()));
	ClassDB::bind_method(D_METHOD("item_used", "item_id", "fields"), &Analytics::item_used, DEFVAL(Dictionary()));
	ClassDB::bind_method(D_METHOD("purchase", "currency", "amount_cents", "item_id", "fields"), &Analytics::purchase, DEFVAL(Dictionary()));
	ClassDB::bind_method(D_METHOD("ad_event", "action", "ad_type", "fields"), &Analytics::ad_event, DEFVAL(Dictionary()));
	ClassDB::bind_method(D_METHOD("error_event", "severity", "message", "fields"), &Analytics::error_event, DEFVAL(Dictionary()));
	ClassDB::bind_method(D_METHOD("screen", "screen_name", "fields"), &Analytics::screen, DEFVAL(Dictionary()));
	ClassDB::bind_method(D_METHOD("match_start", "fields"), &Analytics::match_start, DEFVAL(Dictionary()));
	ClassDB::bind_method(D_METHOD("match_end", "fields"), &Analytics::match_end, DEFVAL(Dictionary()));
	ClassDB::bind_method(D_METHOD("tutorial_step", "step", "fields"), &Analytics::tutorial_step, DEFVAL(Dictionary()));
	ClassDB::bind_method(D_METHOD("ui_action", "name", "fields"), &Analytics::ui_action, DEFVAL(Dictionary()));

	ClassDB::bind_method(D_METHOD("identify", "user_id"), &Analytics::identify);
	ClassDB::bind_method(D_METHOD("set_user_properties", "properties"), &Analytics::set_user_properties);
	ClassDB::bind_method(D_METHOD("set_performance_quality", "quality"), &Analytics::set_performance_quality);
	ClassDB::bind_method(D_METHOD("set_performance_filter", "filter"), &Analytics::set_performance_filter);
	ClassDB::bind_method(D_METHOD("count", "metric", "value", "unit", "attributes"), &Analytics::count, DEFVAL(1.0), DEFVAL("count"), DEFVAL(Dictionary()));
	ClassDB::bind_method(D_METHOD("gauge", "metric", "value", "unit", "attributes"), &Analytics::gauge, DEFVAL("count"), DEFVAL(Dictionary()));
	ClassDB::bind_method(D_METHOD("distribution", "metric", "value", "unit", "attributes"), &Analytics::distribution, DEFVAL(Dictionary()));
	ClassDB::bind_method(D_METHOD("set_metric_attributes", "attributes"), &Analytics::set_metric_attributes);
	ClassDB::bind_method(D_METHOD("set_global_fields", "fields"), &Analytics::set_global_fields);
	ClassDB::bind_method(D_METHOD("get_global_fields"), &Analytics::get_global_fields);
	ClassDB::bind_method(D_METHOD("clear_global_fields"), &Analytics::clear_global_fields);
	ClassDB::bind_method(D_METHOD("set_player_group", "group", "value"), &Analytics::set_player_group);
	ClassDB::bind_method(D_METHOD("get_player_groups"), &Analytics::get_player_groups);
	ClassDB::bind_method(D_METHOD("start_session"), &Analytics::start_session);
	ClassDB::bind_method(D_METHOD("end_session"), &Analytics::end_session);
	ClassDB::bind_method(D_METHOD("flush"), &Analytics::flush);
	ClassDB::bind_method(D_METHOD("get_queue_size"), &Analytics::get_queue_size);
	ClassDB::bind_method(D_METHOD("get_resolved_config"), &Analytics::get_resolved_config);
	ClassDB::bind_method(D_METHOD("get_recent_answers"), &Analytics::get_recent_answers);
	ClassDB::bind_method(D_METHOD("get_recent_refused_events"), &Analytics::get_recent_refused_events);
	ClassDB::bind_method(D_METHOD("get_queued_events_preview", "limit"), &Analytics::get_queued_events_preview, DEFVAL(50));

	ADD_SIGNAL(MethodInfo("event_refused", PropertyInfo(Variant::STRING, "name"), PropertyInfo(Variant::STRING, "reason")));
	ADD_SIGNAL(MethodInfo("session_started", PropertyInfo(Variant::STRING, "session_id")));
	ADD_SIGNAL(MethodInfo("consent_changed", PropertyInfo(Variant::DICTIONARY, "choices")));
	ADD_SIGNAL(MethodInfo("flush_succeeded", PropertyInfo(Variant::INT, "count")));
	ADD_SIGNAL(MethodInfo("flush_failed", PropertyInfo(Variant::STRING, "message")));

	BIND_ENUM_CONSTANT(CONSENT_UNSET);
	BIND_ENUM_CONSTANT(CONSENT_ACCEPTED);
	BIND_ENUM_CONSTANT(CONSENT_DECLINED);

	BIND_ENUM_CONSTANT(AD_ACTION_REQUEST);
	BIND_ENUM_CONSTANT(AD_ACTION_LOADED);
	BIND_ENUM_CONSTANT(AD_ACTION_SHOWN);
	BIND_ENUM_CONSTANT(AD_ACTION_CLICKED);
	BIND_ENUM_CONSTANT(AD_ACTION_REWARD_RECEIVED);
	BIND_ENUM_CONSTANT(AD_ACTION_FAILED_SHOW);

	BIND_ENUM_CONSTANT(AD_TYPE_VIDEO);
	BIND_ENUM_CONSTANT(AD_TYPE_REWARDED_VIDEO);
	BIND_ENUM_CONSTANT(AD_TYPE_PLAYABLE);
	BIND_ENUM_CONSTANT(AD_TYPE_INTERSTITIAL);
	BIND_ENUM_CONSTANT(AD_TYPE_OFFER_WALL);
	BIND_ENUM_CONSTANT(AD_TYPE_BANNER);
	BIND_ENUM_CONSTANT(AD_TYPE_APP_OPEN);

	BIND_ENUM_CONSTANT(SEVERITY_DEBUG);
	BIND_ENUM_CONSTANT(SEVERITY_INFO);
	BIND_ENUM_CONSTANT(SEVERITY_WARNING);
	BIND_ENUM_CONSTANT(SEVERITY_ERROR);
	BIND_ENUM_CONSTANT(SEVERITY_CRITICAL);
}
