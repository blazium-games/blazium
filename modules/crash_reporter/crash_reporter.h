/**************************************************************************/
/*  crash_reporter.h                                                      */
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

#include "crash_reporter_http.h"
#include "unclean_exit.h"

#include "core/error/error_macros.h"
#include "core/object/class_db.h"
#include "core/object/object.h"
#include "core/os/mutex.h"
#include "core/os/thread.h"
#include "core/templates/safe_refcount.h"
#include "core/variant/type_info.h"
#include "core/variant/typed_array.h"

class CrashReporter : public Object {
	GDCLASS(CrashReporter, Object);

public:
	enum UploadMode {
		UPLOAD_DISABLED = 0,
		UPLOAD_IN_ENGINE = 1,
		UPLOAD_SIDECAR = 2,
		UPLOAD_BOTH = 3,
	};

private:
	static CrashReporter *singleton;

	bool capture_context = false;
	bool capture_script_errors = false;
	bool preview_consent = false;
	bool problem_handler_added = false;
	bool has_enabled_override = false;
	bool enabled_override = false;
	Dictionary extra_context;
	void _capture_preview();
	void _save_script_report();
	bool include_system = false;
	String log_file;
	bool watch_hangs = false;
	Thread watchdog;
	SafeFlag watch_stop;
	SafeFlag watchdog_stop;
	SafeFlag script_pending;
	SafeNumeric<uint64_t> last_frame_ms;
	SafeNumeric<uint32_t> warning_count;
	SafeNumeric<uint32_t> error_count;
	uint32_t last_warnings = 0;
	uint32_t last_errors = 0;
	uint64_t last_sample_ms = 0;
	uint64_t preview_ms = 0;
	int sample_frames = 0;
	int network_status = -1;
	ErrorHandlerList problem_handler;
	String reporter_language;
	Dictionary context_data;
	Dictionary tags;
	Array breadcrumbs;
	void _begin_context();
	void _publish_context();
	void _get_player_ids(String &r_install, String &r_play_session) const;
	Dictionary _get_player_fields() const;
	void _sample_context(uint64_t p_now);
	void _stop_watchdog();
	void _use_log();
	void _sync_breakpad_handler();

	// Android writes down why a run ended. This run leaves a small file, so that
	// the next start can ask for the end of exactly this run.
	bool user_data_ready = false;
	String run_id;
	Dictionary run_record;
	bool run_changed = false;
	[[maybe_unused]] uint32_t run_hash = 0; // Only Android uses it.
	uint64_t run_saved_ms = 0;
	int freeze_frames = 0;
#ifdef IOS_ENABLED
	static void _main_thread_answers(void *p_data);
#endif
	void _sync_exit_record();
	void _read_last_exit();
	void _save_run_record();
	Dictionary _describe_build() const;
	static void _watchdog(void *p_data);

	// On desktop nothing writes down how a run ended. See UncleanExit.
	String open_run_id;
	String open_run_scene;
	[[maybe_unused]] uint64_t open_run_saved_ms = 0;
	uint64_t exits_tick_ms = 0;
	[[maybe_unused]] uint64_t exits_next_ms = 0; // 0: not started, UINT64_MAX: nothing left to look for.
	[[maybe_unused]] int exits_sent = 0;
	[[maybe_unused]] int exits_retries = 0;
	[[maybe_unused]] bool exits_forgotten = false;
	bool exits_sending = false;
	Thread exits_thread;
	SafeFlag exits_cancel;
	SafeFlag exits_done;
	UncleanExit::Report exits_report;
	UncleanExit::Looks exits_looks;
	CrashReporterHTTPResult exits_result;
	String exits_endpoint;
	String exits_agent;
	int exits_timeout = 30;
	bool exits_verify_tls = true;
	String _get_runs_directory() const;
	bool _may_report_exits() const;
	void _process_exits(uint64_t p_now);
	void _close_run();
	static void _exits_worker(void *p_data);
	static void _on_problem(void *p_userdata, const char *, const char *, int, const char *, const char *, bool, ErrorHandlerType p_type);

	struct UploadJob {
		String id, dump, app, build, endpoint;
		int64_t max_bytes = 0;
		int64_t total = 0;
		int log_kb = 0;
		int timeout = 0;
		int retries = 0;
		int backoff = 0;
		bool verify_tls = true;
		bool discard = true;
		bool allow_preview = false;
		CrashReporterHTTPResult result;
	} job;
	Mutex sidecar_mutex;
	bool uploading = false;
	int startup_frames = 0;
	Vector<String> queued;
	Thread upload_thread;
	SafeFlag upload_cancel;
	SafeFlag upload_done;
	static void _upload_worker(void *p_data);
	CrashReporterHTTPResult _send_report();
	Error _start_next();
	Error _queue_pending(bool p_automatic);
	void _poll_upload();
	void _startup_actions();
	void _print_console_dump(const String &p_path);
	String _resolve_env_or_baked(const String &p_env, const String &p_baked, const String &p_fallback) const;
	bool _uses_project_settings() const;
	String _setting_string(const String &p_key, const String &p_fallback) const;
	bool _setting_bool(const String &p_key, bool p_fallback) const;
	int _setting_int(const String &p_key, int p_fallback) const;
	mutable String cached_reporter_path;
	mutable bool reporter_path_cached = false;

	String _resolve_reporter_path() const;
	String _compute_reporter_path() const;
	void _cache_breakpad_identity();
	Error _launch_reporter_internal(const String &p_report_id);

protected:
	static void _bind_methods();

public:
	static CrashReporter *get_singleton();
	String get_session_id() const { return context_data.get("session_id", String()); }

	void report_user_data_dir_ready();
	void set_log_path(const String &p_path);
	void set_session_id(const String &p_session);
#ifdef TESTS_ENABLED
	// As with capture_context on. Empty: as with it off.
	void _set_context_session_for_testing(const String &p_session) {
		context_data.erase("session_id");
		if (!p_session.is_empty()) {
			context_data["session_id"] = p_session;
		}
	}
#endif
	void process_frame();
	// The system stops the frames of a healthy game, for example in the background.
	void pause_freeze_check(); // The next frame starts it again.
	void update_reporter_language();
	void shutdown();
	void add_breadcrumb(const String &p_message);
	void set_preview_consent(bool p_accepted);
	void set_tag(const String &p_name, const String &p_value);

	bool is_available() const;
	bool is_breakpad_enabled() const;
	bool is_http_upload_available() const;

	String get_crash_directory() const;
	TypedArray<Dictionary> get_pending_reports() const;
	bool has_pending_reports() const;
	TypedArray<Dictionary> get_freeze_reports() const;

	Error launch_reporter(const String &p_report_id = String());
	Error upload_report(const String &p_id);
	Error upload_pending();
	void cancel_upload();
	bool is_uploading() const;

	Error mark_report_submitted(const String &p_id);
	Error discard_report(const String &p_id);
	Error clear_pending_reports(bool p_include_crashes = true, bool p_include_errors = true);

	Dictionary get_resolved_config() const;

	String get_endpoint() const;
	String get_app_id() const;
	String get_app_name() const;
	String get_app_version() const;
	String get_build_channel() const;
	String get_contact_url() const;
	String get_privacy_policy_url() const;
	String get_reporter_path() const;
	String get_build_id() const;
	int get_upload_mode() const;
	bool is_enabled() const;
	void set_enabled(bool p_enabled);
	bool is_crashes_allowed() const;
	bool is_exit_record_allowed() const;
	bool is_errors_allowed() const;
	bool is_performance_allowed() const;
	void apply_telemetry_consent();
	// Hands the IDs that the player agreed to over to the crash handler.
	void update_player_ids();
	// Takes IDs that the player no longer agrees to out of the reports that wait.
	void clean_player_ids(bool p_forget = false);

	String write_minidump();
	String get_last_dump_path() const;
	void induce_crash();

	CrashReporter();
	~CrashReporter();
};

VARIANT_ENUM_CAST(CrashReporter::UploadMode);
