/**************************************************************************/
/*  analytics.h                                                           */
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

#include "core/object/class_db.h"
#include "core/object/object.h"
#include "core/templates/vector.h"
#include "core/variant/array.h"
#include "core/variant/dictionary.h"

class AnalyticsHTTP;
class PerformanceMetrics;
class ScriptErrors;

class Analytics : public Object {
	GDCLASS(Analytics, Object);

public:
	enum Consent {
		CONSENT_UNSET = 0,
		CONSENT_ACCEPTED = 1,
		CONSENT_DECLINED = 2,
	};

	enum AdAction {
		AD_ACTION_REQUEST = 0,
		AD_ACTION_LOADED = 1,
		AD_ACTION_SHOWN = 2,
		AD_ACTION_CLICKED = 3,
		AD_ACTION_REWARD_RECEIVED = 4,
		AD_ACTION_FAILED_SHOW = 5,
	};

	enum AdType {
		AD_TYPE_VIDEO = 0,
		AD_TYPE_REWARDED_VIDEO = 1,
		AD_TYPE_PLAYABLE = 2,
		AD_TYPE_INTERSTITIAL = 3,
		AD_TYPE_OFFER_WALL = 4,
		AD_TYPE_BANNER = 5,
		AD_TYPE_APP_OPEN = 6,
	};

	enum ErrorSeverity {
		SEVERITY_DEBUG = 0,
		SEVERITY_INFO = 1,
		SEVERITY_WARNING = 2,
		SEVERITY_ERROR = 3,
		SEVERITY_CRITICAL = 4,
	};

	static constexpr int64_t SESSION_PAUSE_TIMEOUT_SECONDS = 1800;

private:
	static Analytics *singleton;

	String session_id;
	uint64_t session_start_msec = 0;
	int64_t session_start_unix = 0;
	uint64_t last_heartbeat_msec = 0;
	uint64_t next_alive_msec = 0;
	uint64_t errors_before_session = 0;
	bool app_paused = false;
	int64_t paused_at_unix = 0;
	uint64_t paused_at_msec = 0;
	uint64_t paused_accum_msec = 0;

	bool shutdown_notified = false;
	bool frame_loop_started = false;
	bool editor_launched_sent = false;
	bool session_start_sent = false;
	bool session_id_used = false;
	String started_session_id; // The last session that was started, also after the player ended it with a no.
	bool session_active_after_reset = false;
	bool boot_sent = false;
	bool input_pending = false;
	bool first_input_sent = false;
	uint64_t first_input_msec = 0;

	uint64_t next_flush = 0;
	uint64_t next_consent_check = 0;
	int retries = 0;
	int queued_since_flush = 0;
	int max_batch_events_override = 100;
	bool draining = false;
	bool session_halted = false;
	String paused_build_key;
	String queue_dir;

	AnalyticsHTTP *request = nullptr;
	AnalyticsHTTP *delete_request = nullptr;
	PerformanceMetrics *performance = nullptr;
	ScriptErrors *script_errors = nullptr;
	Dictionary sending_ids;
	Vector<String> sending_event_names;
	int sending_count = 0;
	String sending_app;
	String sending_build;
	bool has_consent_override = false;
	Consent consent_override = CONSENT_UNSET;
	bool has_anonymous_override = false;
	bool anonymous_override = true;
	bool test_mode_override = false;
	bool has_test_mode_override = false;
	bool debugger_capture_registered = false;
	bool missing_app_id_warned = false;

	String user_id;
	Dictionary user_properties;
	Dictionary global_fields;
	Dictionary player_groups;
	String config_version;
	String experiment_version;

	Array recent_answers;
	Array recent_refused;

	void _initialize_queue();
	void _cancel_send();
	void _cancel_delete();
	void _retry(const String &p_error, int p_min_delay_sec = 0);
	void _record_answer(int p_http_code, int p_accepted, int p_rejected_count, int p_error_code, const String &p_summary);
	void _emit_refused(const String &p_event_name, const String &p_reason, bool p_print_warning = true);
	void _ensure_debugger_capture();
	void _debugger_push_queue();
	void _debugger_push_answer(const Dictionary &p_record);
	void _debugger_push_refused(const Dictionary &p_record);
	static Error _debugger_capture(void *p_user, const String &p_msg, const Array &p_args, bool &r_captured);

	String _cmdline_value(const String &p_prefix) const;
	String _env(const String &p_name) const;
	Consent _parse_consent(const String &p_value) const;
	bool _parse_bool_env(const String &p_value, bool p_fallback) const;
	String _setting_string(const String &p_key, const String &p_fallback) const;
	bool _setting_bool(const String &p_key, bool p_fallback) const;
	bool _is_editor_context() const;
	bool _can_queue() const;
	bool _can_queue_event(const String &p_event) const;
	bool _can_flush() const;
	bool _install_health_enabled() const;
	void _apply_consent_side_effects();
	void _renew_unstarted_session();
	void _warn_consent_setting_if_needed() const;
	void _warn_missing_app_id_if_needed();
	String _install_id() const;
	void _prepare_crash_event();
	String _iso_timestamp() const;
	String _size_string(const Size2i &p_size) const;
	String _normalized_platform() const;
	String _normalized_channel() const;
	String _normalized_language() const;

	Dictionary _load_counters() const;
	void _save_counters(const Dictionary &p_counters) const;
	void _clear_counters() const;
	int _next_level_attempt(const String &p_level);
	int _current_level_attempt(const String &p_level) const;
	int _increment_session_count();
	int64_t _add_total_playtime(int64_t p_seconds);
	void _save_session_checkpoint(int64_t p_now_unix) const;
	void _clear_session_checkpoint() const;
	void _recover_unclosed_session();

	void _attach_editor_context(Dictionary &r_props) const;
	void _attach_game_context(Dictionary &r_props) const;
	Dictionary _build_event(const String &p_event, const Dictionary &p_properties) const;
	void _enqueue(const String &p_event, const Dictionary &p_properties, bool p_editor_context);

	static bool _is_valid_event_name(const String &p_name);
	static bool _is_valid_iso_currency(const String &p_currency);
	static String _ad_action_name(AdAction p_action);
	static String _ad_type_name(AdType p_ad_type);
	static String _error_severity_name(ErrorSeverity p_severity);
	static bool _is_reserved_envelope_key(const String &p_key);

protected:
	static void _bind_methods();

public:
	static Analytics *get_singleton();

	void report_user_data_dir_ready();
	void notify_editor_ready();
	void notify_shutdown();
	void notify_application_paused(int64_t p_now_unix = 0);
	void notify_application_resumed(int64_t p_now_unix = 0);
	void process_frame();
	void notify_input();
	void notify_background(bool p_background);

	bool is_available() const;
	bool is_enabled() const;
	String get_consent() const;
	void set_consent(const Variant &p_consent);
	Dictionary get_telemetry_consent() const;
	Error set_telemetry_consent(const Dictionary &p_choices);
	Error set_consent_from_window(const Dictionary &p_choices, int p_window_text);
	String get_category_consent(const String &p_category) const;
	Error set_category_consent(const String &p_category, bool p_accepted);
	bool has_consent_choice() const;
	bool is_category_allowed(const String &p_category) const;
	void set_restricted_session(bool p_restricted);
	bool is_restricted_session() const;
	void reload_consent();
	bool is_anonymous() const;
	void set_anonymous(bool p_anonymous);

	String get_app_id() const;
	String get_build_id() const;
	String get_app_version() const;
	String get_build_channel() const;
	String get_release_channel() const;
	String get_device_uid() const;
	String get_install_id() const;
	String get_session_id() const;
	// True after a yes in the window to the text that names play sessions and the random ID. An older yes is not enough.
	bool is_play_session_agreed() const;
	// The running session, or an empty text when the player did not agree to a record of it.
	String get_agreed_session_id() const;
	// The number that performance data shares with p_crash_session, the number in a crash report.
	// Empty when it needs a number of its own.
	String get_performance_session_id(const String &p_crash_session) const;
	Error reset_install_id();
	Error delete_my_data();
	String get_endpoint() const;
	String get_queue_directory() const;

	void set_test_mode(bool p_enabled);
	bool is_test_mode() const;
	void set_config_version(const String &p_version);
	String get_config_version() const;
	void set_experiment_version(const String &p_version);
	String get_experiment_version() const;

	void track(const String &p_event, const Dictionary &p_properties = Dictionary());
	void level_start(const String &p_level, const Dictionary &p_fields = Dictionary());
	void level_complete(const String &p_level, const Dictionary &p_fields = Dictionary());
	void level_fail(const String &p_level, const Dictionary &p_fields = Dictionary());
	void currency_earned(const String &p_currency, double p_amount, const Dictionary &p_fields = Dictionary());
	void currency_spent(const String &p_currency, double p_amount, const Dictionary &p_fields = Dictionary());
	void item_acquired(const String &p_item_id, const Dictionary &p_fields = Dictionary());
	void item_used(const String &p_item_id, const Dictionary &p_fields = Dictionary());
	void purchase(const String &p_currency, int64_t p_amount_cents, const String &p_item_id, const Dictionary &p_fields = Dictionary());
	void ad_event(AdAction p_action, AdType p_ad_type, const Dictionary &p_fields = Dictionary());
	void error_event(ErrorSeverity p_severity, const String &p_message, const Dictionary &p_fields = Dictionary());
	void screen(const String &p_screen_name, const Dictionary &p_fields = Dictionary());
	void match_start(const Dictionary &p_fields = Dictionary());
	void match_end(const Dictionary &p_fields = Dictionary());
	void tutorial_step(int p_step, const Dictionary &p_fields = Dictionary());
	void ui_action(const String &p_name, const Dictionary &p_fields = Dictionary());

	void identify(const String &p_user_id);
	void set_user_properties(const Dictionary &p_properties);
	void set_performance_quality(const String &p_quality);
	void set_performance_filter(const Callable &p_filter);
	bool count(const String &p_metric, double p_value = 1.0, const String &p_unit = "count", const Dictionary &p_attributes = Dictionary());
	bool gauge(const String &p_metric, double p_value, const String &p_unit = "count", const Dictionary &p_attributes = Dictionary());
	bool distribution(const String &p_metric, double p_value, const String &p_unit, const Dictionary &p_attributes = Dictionary());
	bool set_metric_attributes(const Dictionary &p_attributes);
	PerformanceMetrics *get_performance() const { return performance; }
	ScriptErrors *get_script_errors() const { return script_errors; }
	void set_global_fields(const Dictionary &p_fields);
	Dictionary get_global_fields() const;
	void clear_global_fields();
	void set_player_group(const String &p_group, const String &p_value);
	Dictionary get_player_groups() const;
	void start_session();
	void end_session();
	void flush();
	int get_queue_size() const;
	Dictionary get_resolved_config() const;
	Array get_recent_answers() const;
	Array get_recent_refused_events() const;
	Array get_queued_events_preview(int p_limit = 50) const;
	bool is_build_paused() const { return !paused_build_key.is_empty() && paused_build_key == (get_app_id() + "|" + get_build_id()); }
	bool is_session_halted() const { return session_halted; }

#ifdef TESTS_ENABLED
	void _reset_for_testing();
	// Returns the one that was there, which the caller has to put back.
	PerformanceMetrics *_swap_performance_for_testing(PerformanceMetrics *p_performance) {
		PerformanceMetrics *before = performance;
		performance = p_performance;
		return before;
	}
	void _alive_due_for_testing() { next_alive_msec = 0; }
	uint64_t _get_next_flush_msec() const { return next_flush; }
	int _get_max_batch_events_override() const { return max_batch_events_override; }
#endif

	Analytics();
	~Analytics();
};

VARIANT_ENUM_CAST(Analytics::Consent);
VARIANT_ENUM_CAST(Analytics::AdAction);
VARIANT_ENUM_CAST(Analytics::AdType);
VARIANT_ENUM_CAST(Analytics::ErrorSeverity);
