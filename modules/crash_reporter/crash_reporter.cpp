/**************************************************************************/
/*  crash_reporter.cpp                                                    */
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

#include "crash_reporter.h"

#include "android_exit_record.h"
#include "breakpad_linuxbsd_windows.h"
#include "crash_reporter_http.h"
#include "crash_reporter_project_settings.h"
#include "crash_reporter_util.h"

#include "core/config/app_identity.h"
#include "core/config/engine.h"
#include "core/config/project_settings.h"
#include "core/config/telemetry_consent.h"
#include "core/crypto/crypto_core.h"
#include "core/debugger/engine_debugger.h"
#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "core/io/image.h"
#include "core/io/json.h"
#include "core/io/logger.h"
#include "core/object/script_language.h"
#include "core/os/memory.h"
#include "core/os/os.h"
#include "core/os/time.h"
#include "core/string/print_string.h"
#include "core/string/translation_server.h"
#include "core/version.h"
#include "scene/main/multiplayer_api.h"
#include "scene/main/multiplayer_peer.h"
#include "scene/main/node.h"
#include "scene/main/scene_tree.h"
#include "scene/main/window.h"
#include "servers/display_server.h"
#include "servers/rendering_server.h"

#include "modules/modules_enabled.gen.h"

#ifdef MODULE_ANALYTICS_ENABLED
#include "modules/analytics/analytics.h"
#endif

#ifdef TOOLS_ENABLED
#include "editor/editor_paths.h"
#endif

#ifdef ANDROID_ENABLED
#include "platform/android/os_android.h"

#include <android/api-level.h>
#endif

#ifdef IOS_ENABLED
#include <CoreFoundation/CoreFoundation.h>
#include <dispatch/dispatch.h>
#endif

// Where a report can carry what the game was doing.
#if defined(USE_BREAKPAD) || defined(ANDROID_ENABLED)
#define CRASH_CONTEXT_ENABLED
#endif

CrashReporter *CrashReporter::singleton = nullptr;

#ifdef IOS_ENABLED
// The user folder is part of the device backup. A memory dump must not leave the
// device that way, or come back on another one.
static void _exclude_from_backup(const String &p_dir) {
	const CharString path = p_dir.utf8();
	CFURLRef url = CFURLCreateFromFileSystemRepresentation(kCFAllocatorDefault, reinterpret_cast<const UInt8 *>(path.get_data()), path.length(), true);
	if (url) {
		CFURLSetResourcePropertyForKey(url, kCFURLIsExcludedFromBackupKey, kCFBooleanTrue, nullptr);
		CFRelease(url);
	}
}
#endif

CrashReporter *CrashReporter::get_singleton() {
	return singleton;
}

CrashReporter::CrashReporter() {
	ERR_FAIL_COND(singleton != nullptr);
	singleton = this;
}

CrashReporter::~CrashReporter() {
	shutdown();
	CrashReporterUtil::free_redact_rules();
	if (singleton == this) {
		singleton = nullptr;
	}
}

void CrashReporter::_stop_watchdog() {
	watchdog_stop.set();
	if (watchdog.is_started()) {
		watchdog.wait_to_finish();
	}
#ifdef USE_BREAKPAD
	breakpad_watchdog_enable(false);
#endif
	watch_hangs = false;
}

void CrashReporter::shutdown() {
	if (watch_stop.is_set()) {
		return;
	}
	watch_stop.set();
	_stop_watchdog();
	exits_cancel.set();
	if (exits_thread.is_started()) {
		exits_thread.wait_to_finish();
	}
	exits_sending = false;
	_close_run();
	_sync_exit_record(); // The run ends in the normal way.
	if (problem_handler_added) {
		remove_error_handler(&problem_handler);
		problem_handler_added = false;
	}
	cancel_upload();
	if (upload_thread.is_started()) {
		upload_thread.wait_to_finish();
	}
	uploading = false;
}

void CrashReporter::_bind_methods() {
	ClassDB::bind_method(D_METHOD("add_breadcrumb", "message"), &CrashReporter::add_breadcrumb);
	ClassDB::bind_method(D_METHOD("set_preview_consent", "accepted"), &CrashReporter::set_preview_consent);
	ClassDB::bind_method(D_METHOD("set_tag", "name", "value"), &CrashReporter::set_tag);
	ClassDB::bind_method(D_METHOD("is_available"), &CrashReporter::is_available);
	ClassDB::bind_method(D_METHOD("is_breakpad_enabled"), &CrashReporter::is_breakpad_enabled);
	ClassDB::bind_method(D_METHOD("is_http_upload_available"), &CrashReporter::is_http_upload_available);
	ClassDB::bind_method(D_METHOD("get_crash_directory"), &CrashReporter::get_crash_directory);
	ClassDB::bind_method(D_METHOD("get_pending_reports"), &CrashReporter::get_pending_reports);
	ClassDB::bind_method(D_METHOD("has_pending_reports"), &CrashReporter::has_pending_reports);
	ClassDB::bind_method(D_METHOD("get_freeze_reports"), &CrashReporter::get_freeze_reports);
	ClassDB::bind_method(D_METHOD("launch_reporter", "report_id"), &CrashReporter::launch_reporter, DEFVAL(String()));
	ClassDB::bind_method(D_METHOD("upload_report", "id"), &CrashReporter::upload_report);
	ClassDB::bind_method(D_METHOD("upload_pending"), &CrashReporter::upload_pending);
	ClassDB::bind_method(D_METHOD("cancel_upload"), &CrashReporter::cancel_upload);
	ClassDB::bind_method(D_METHOD("is_uploading"), &CrashReporter::is_uploading);
	ClassDB::bind_method(D_METHOD("mark_report_submitted", "id"), &CrashReporter::mark_report_submitted);
	ClassDB::bind_method(D_METHOD("discard_report", "id"), &CrashReporter::discard_report);
	ClassDB::bind_method(D_METHOD("clear_pending_reports", "include_crashes", "include_errors"), &CrashReporter::clear_pending_reports, DEFVAL(true), DEFVAL(true));
	ClassDB::bind_method(D_METHOD("get_resolved_config"), &CrashReporter::get_resolved_config);
	ClassDB::bind_method(D_METHOD("get_endpoint"), &CrashReporter::get_endpoint);
	ClassDB::bind_method(D_METHOD("get_app_id"), &CrashReporter::get_app_id);
	ClassDB::bind_method(D_METHOD("get_app_name"), &CrashReporter::get_app_name);
	ClassDB::bind_method(D_METHOD("get_app_version"), &CrashReporter::get_app_version);
	ClassDB::bind_method(D_METHOD("get_build_channel"), &CrashReporter::get_build_channel);
	ClassDB::bind_method(D_METHOD("get_contact_url"), &CrashReporter::get_contact_url);
	ClassDB::bind_method(D_METHOD("get_privacy_policy_url"), &CrashReporter::get_privacy_policy_url);
	ClassDB::bind_method(D_METHOD("get_reporter_path"), &CrashReporter::get_reporter_path);
	ClassDB::bind_method(D_METHOD("get_build_id"), &CrashReporter::get_build_id);
	ClassDB::bind_method(D_METHOD("get_upload_mode"), &CrashReporter::get_upload_mode);
	ClassDB::bind_method(D_METHOD("is_enabled"), &CrashReporter::is_enabled);
	ClassDB::bind_method(D_METHOD("set_enabled", "enabled"), &CrashReporter::set_enabled);
	ClassDB::bind_method(D_METHOD("is_crashes_allowed"), &CrashReporter::is_crashes_allowed);
	ClassDB::bind_method(D_METHOD("is_errors_allowed"), &CrashReporter::is_errors_allowed);
	ClassDB::bind_method(D_METHOD("is_performance_allowed"), &CrashReporter::is_performance_allowed);
	ClassDB::bind_method(D_METHOD("apply_telemetry_consent"), &CrashReporter::apply_telemetry_consent);
	ClassDB::bind_method(D_METHOD("write_minidump"), &CrashReporter::write_minidump);
	ClassDB::bind_method(D_METHOD("get_last_dump_path"), &CrashReporter::get_last_dump_path);
	ClassDB::bind_method(D_METHOD("induce_crash"), &CrashReporter::induce_crash);

	ADD_SIGNAL(MethodInfo("freeze_report_ready", PropertyInfo(Variant::STRING, "id")));
	ADD_SIGNAL(MethodInfo("upload_started", PropertyInfo(Variant::STRING, "id")));
	ADD_SIGNAL(MethodInfo("upload_progress", PropertyInfo(Variant::STRING, "id"), PropertyInfo(Variant::INT, "sent"), PropertyInfo(Variant::INT, "total")));
	ADD_SIGNAL(MethodInfo("upload_succeeded", PropertyInfo(Variant::STRING, "id"), PropertyInfo(Variant::INT, "response_code")));
	ADD_SIGNAL(MethodInfo("upload_failed", PropertyInfo(Variant::STRING, "id"), PropertyInfo(Variant::STRING, "error"), PropertyInfo(Variant::INT, "response_code")));

	BIND_ENUM_CONSTANT(UPLOAD_DISABLED);
	BIND_ENUM_CONSTANT(UPLOAD_IN_ENGINE);
	BIND_ENUM_CONSTANT(UPLOAD_SIDECAR);
	BIND_ENUM_CONSTANT(UPLOAD_BOTH);
}

String CrashReporter::_resolve_env_or_baked(const String &p_env, const String &p_baked, const String &p_fallback) const {
#ifdef TOOLS_ENABLED
	if (!p_env.is_empty() && OS::get_singleton() && OS::get_singleton()->has_environment(p_env)) {
		return OS::get_singleton()->get_environment(p_env);
	}
	if (!p_baked.is_empty()) {
		return p_baked;
	}
	return p_fallback;
#else
	(void)p_env;
	(void)p_baked;
	return p_fallback;
#endif
}

bool CrashReporter::_uses_project_settings() const {
#ifdef TOOLS_ENABLED
	// The editor also runs the project when somebody presses Play. That process
	// is the game: it uses the game's settings, ID and folder, not the editor's.
	const Engine *engine = Engine::get_singleton();
	return engine && !engine->is_editor_hint() && !engine->is_project_manager_hint() && ProjectSettings::get_singleton() && !ProjectSettings::get_singleton()->get_resource_path().is_empty();
#else
	return true;
#endif
}

String CrashReporter::_setting_string(const String &p_key, const String &p_fallback) const {
	if (!_uses_project_settings()) {
		return p_fallback;
	}
	if (ProjectSettings::get_singleton() && ProjectSettings::get_singleton()->has_setting(p_key)) {
		const String v = ProjectSettings::get_singleton()->get_setting_with_override(p_key);
		if (!v.is_empty()) {
			return v;
		}
	}
	return p_fallback;
}

bool CrashReporter::_setting_bool(const String &p_key, bool p_fallback) const {
	if (!_uses_project_settings()) {
		return p_fallback;
	}
	if (ProjectSettings::get_singleton() && ProjectSettings::get_singleton()->has_setting(p_key)) {
		return ProjectSettings::get_singleton()->get_setting_with_override(p_key);
	}
	return p_fallback;
}

int CrashReporter::_setting_int(const String &p_key, int p_fallback) const {
	if (!_uses_project_settings()) {
		return p_fallback;
	}
	if (ProjectSettings::get_singleton() && ProjectSettings::get_singleton()->has_setting(p_key)) {
		return ProjectSettings::get_singleton()->get_setting_with_override(p_key);
	}
	return p_fallback;
}

#ifdef TOOLS_ENABLED
#define CR_BAKED(name) (String(CRASH_REPORTER_EDITOR_##name))
#else
#define CR_BAKED(name) String()
#endif

#ifndef CRASH_REPORTER_EDITOR_APP_ID
#define CRASH_REPORTER_EDITOR_APP_ID ""
#endif
#ifndef CRASH_REPORTER_EDITOR_APP_NAME
#define CRASH_REPORTER_EDITOR_APP_NAME ""
#endif
#ifndef CRASH_REPORTER_EDITOR_BUILD_ID
#define CRASH_REPORTER_EDITOR_BUILD_ID ""
#endif
#ifndef CRASH_REPORTER_EDITOR_BUILD_CHANNEL
#define CRASH_REPORTER_EDITOR_BUILD_CHANNEL ""
#endif
#ifndef CRASH_REPORTER_EDITOR_ENDPOINT
#define CRASH_REPORTER_EDITOR_ENDPOINT ""
#endif
#ifndef CRASH_REPORTER_EDITOR_CONTACT_URL
#define CRASH_REPORTER_EDITOR_CONTACT_URL ""
#endif
#ifndef CRASH_REPORTER_TEMPLATE_APP_ID
#define CRASH_REPORTER_TEMPLATE_APP_ID ""
#endif
#ifndef CRASH_REPORTER_TEMPLATE_BUILD_ID
#define CRASH_REPORTER_TEMPLATE_BUILD_ID ""
#endif
#ifndef CRASH_REPORTER_TEMPLATE_ENDPOINT
#define CRASH_REPORTER_TEMPLATE_ENDPOINT ""
#endif

bool CrashReporter::is_available() const {
	return true;
}

bool CrashReporter::is_breakpad_enabled() const {
#ifdef USE_BREAKPAD
	return true;
#else
	return false;
#endif
}

bool CrashReporter::is_http_upload_available() const {
#if defined(CRASH_REPORTER_ENABLED) && !defined(TOOLS_ENABLED)
	return true;
#else
	return false;
#endif
}

bool CrashReporter::is_enabled() const {
	if (TelemetryConsent::is_restricted_session()) {
		return false;
	}
	if (has_enabled_override) {
		return enabled_override;
	}
#ifdef TOOLS_ENABLED
	if (OS::get_singleton() && OS::get_singleton()->has_environment("BLAZIUM_CRASH_REPORTER_ENABLED")) {
		const String choice = OS::get_singleton()->get_environment("BLAZIUM_CRASH_REPORTER_ENABLED").to_lower();
		const bool on = choice == "1" || choice == "true";
		// A project started with Play inherits this. "Off" counts for it as well, but only the project turns reports on.
		if (!on || !_uses_project_settings()) {
			return on;
		}
	}
	if (!_uses_project_settings()) {
		return true;
	}
#endif
	return _setting_bool("application/crash_reporter/enabled", false);
}

void CrashReporter::set_enabled(bool p_enabled) {
	has_enabled_override = true;
	enabled_override = p_enabled;
	apply_telemetry_consent();
}

bool CrashReporter::is_crashes_allowed() const {
	if (TelemetryConsent::is_restricted_session()) {
		return false;
	}
	if (!_uses_project_settings()) {
		return TelemetryConsent::get_category(TelemetryConsent::CATEGORY_CRASHES) != TelemetryConsent::STATE_DECLINED;
	}
	return TelemetryConsent::is_category_allowed(TelemetryConsent::CATEGORY_CRASHES, _setting_bool("application/crash_reporter/require_user_consent", true));
}

// Android's record of the last run always needs the player's yes, also when the
// project does not ask for one before a crash report.
bool CrashReporter::is_exit_record_allowed() const {
	return is_enabled() && is_crashes_allowed() && TelemetryConsent::is_category_allowed(TelemetryConsent::CATEGORY_CRASHES, true);
}

bool CrashReporter::is_errors_allowed() const {
	if (TelemetryConsent::is_restricted_session()) {
		return false;
	}
	if (!_uses_project_settings()) {
		return TelemetryConsent::get_category(TelemetryConsent::CATEGORY_ERRORS) != TelemetryConsent::STATE_DECLINED;
	}
	return TelemetryConsent::is_category_allowed(TelemetryConsent::CATEGORY_ERRORS, _setting_bool("application/crash_reporter/require_user_consent", true));
}

bool CrashReporter::is_performance_allowed() const {
	if (TelemetryConsent::is_restricted_session()) {
		return false;
	}
	if (!_uses_project_settings()) {
		return TelemetryConsent::get_category(TelemetryConsent::CATEGORY_PERFORMANCE) != TelemetryConsent::STATE_DECLINED;
	}
	return TelemetryConsent::is_category_allowed(TelemetryConsent::CATEGORY_PERFORMANCE, _setting_bool("application/analytics/require_user_consent", true));
}

Error CrashReporter::clear_pending_reports(bool p_include_crashes, bool p_include_errors) {
	if (!p_include_crashes && !p_include_errors) {
		return OK;
	}
	const String crash_dir = get_crash_directory();
	if (crash_dir.is_empty()) {
		return OK;
	}
	MutexLock lock(sidecar_mutex);
	Ref<DirAccess> dir = DirAccess::open(crash_dir);
	if (dir.is_null()) {
		return OK;
	}
	Vector<String> to_remove;
	dir->list_dir_begin();
	String fname = dir->get_next();
	while (!fname.is_empty()) {
		if (!dir->current_is_dir()) {
			const bool is_script_marker = fname.begins_with("script-") && fname.get_extension().to_lower() == "script";
			const bool is_crash_dump = fname.get_extension().to_lower() == "dmp";
			if ((p_include_crashes && (is_crash_dump || CrashReporterUtil::is_exit_marker(fname))) || (p_include_errors && is_script_marker)) {
				to_remove.push_back(crash_dir.path_join(fname));
			}
		}
		fname = dir->get_next();
	}
	dir->list_dir_end();
	Error result = OK;
	for (int i = 0; i < to_remove.size(); i++) {
		const Error err = CrashReporterUtil::discard_report_files(to_remove[i]);
		if (err != OK && result == OK) {
			result = err;
		}
	}
	return result;
}

void CrashReporter::_sync_breakpad_handler() {
#ifdef USE_BREAKPAD
	// Install only after project settings, explicit opt-in and the report
	// directory are known. A disabled or declined handler must stay off.
	if (is_enabled() && is_crashes_allowed() && OS::get_singleton() && !OS::get_singleton()->is_disable_crash_handler()) {
		Ref<DirAccess> da = DirAccess::create(DirAccess::ACCESS_FILESYSTEM);
		if (da.is_valid()) {
			da->make_dir_recursive(get_crash_directory());
		}
#ifdef IOS_ENABLED
		_exclude_from_backup(get_crash_directory());
#endif
		_cache_breakpad_identity();
		breakpad_set_dump_path(get_crash_directory().utf8().get_data());
#if defined(WINDOWS_ENABLED) && defined(_MSC_VER) && !defined(TOOLS_ENABLED)
		// The exception handler around main cannot see unhandled exceptions on other threads.
		initialize_breakpad(true);
#elif defined(MACOS_ENABLED) || defined(IOS_ENABLED)
		// Mach exceptions arrive before signals, so the engine's own signal
		// handler still prints its trace afterwards.
		initialize_breakpad(true);
#elif !defined(WINDOWS_ENABLED) && (!defined(DEBUG_ENABLED) || !defined(CRASH_HANDLER_ENABLED))
		// Linux release templates omit the engine's debug signal handler.
		initialize_breakpad(true);
#else
		initialize_breakpad(false);
#endif
	} else {
		_stop_watchdog();
		disable_breakpad();
	}
#endif
}

// Both need a yes to the text that names them. A setting that asks nobody is not
// an agreement. They go only to Blazium Games, never to an address of the developer.
void CrashReporter::_get_player_ids(String &r_install, String &r_play_session) const {
#ifdef MODULE_ANALYTICS_ENABLED
	const Analytics *analytics = Analytics::get_singleton();
	if (!analytics || !is_enabled() || analytics->get_app_id() != get_app_id() ||
			get_endpoint() != "https://api.blazium.online/api/v1/public/crashes" || !analytics->is_play_session_agreed()) {
		return;
	}
	r_install = analytics->get_install_id();
	r_play_session = analytics->get_agreed_session_id();
#endif
}

// The content of the file that lies beside a report.
Dictionary CrashReporter::_get_player_fields() const {
	String install;
	String play_session;
	_get_player_ids(install, play_session);
	Dictionary fields;
	if (!install.is_empty()) {
		fields["install_id"] = install;
	}
	if (!play_session.is_empty()) {
		fields["play_session_id"] = play_session;
	}
	return fields;
}

void CrashReporter::update_player_ids() {
#ifdef USE_BREAKPAD
	String install;
	String play_session;
	_get_player_ids(install, play_session);
	breakpad_cache_player(install.utf8().get_data(), play_session.utf8().get_data());
#endif
#ifdef ANDROID_ENABLED
	// Android ends a run without a word to the engine. The file about the run has
	// to hold the IDs before that, and has to lose them as soon as the player says no.
	if (!run_id.is_empty()) {
		run_record["player"] = _get_player_fields();
		_save_run_record();
	}
#endif
}

void CrashReporter::clean_player_ids(bool p_forget) {
	update_player_ids();
	bool agreed = false;
	bool ids_agreed = false;
	String install;
#ifdef MODULE_ANALYTICS_ENABLED
	const Analytics *analytics = Analytics::get_singleton();
	if (analytics && !p_forget && !TelemetryConsent::is_restricted_session()) {
		agreed = analytics->get_consent() == "accepted";
		ids_agreed = analytics->is_play_session_agreed();
		install = ids_agreed ? analytics->get_install_id() : String();
	}
#endif
	bool changed = false;
	{
		MutexLock lock(sidecar_mutex);
		const String crash_dir = get_crash_directory();
		Ref<DirAccess> dir = DirAccess::open(crash_dir);
		if (dir.is_null()) {
			return;
		}
		for (const String &name : dir->get_files()) {
			const String path = crash_dir.path_join(name);
			const String extension = name.get_extension().to_lower();
			if (extension == "json" && !agreed) {
				Dictionary report = CrashReporterUtil::parse_metadata_json(CrashReporterUtil::read_text_file(path));
				const Dictionary details = report.get("metadata", Dictionary());
				Dictionary context = details.get("context", Dictionary());
				if (context.erase("session_id")) {
					changed = true;
					CrashReporterUtil::write_text_file(path, CrashReporterUtil::metadata_to_json(report));
				}
			} else if (extension == "player") {
				Dictionary ids = CrashReporterUtil::parse_metadata_json(CrashReporterUtil::read_text_file(path));
				bool erased = false;
				if (ids.has("install_id") && (install.is_empty() || String(ids["install_id"]) != install)) {
					erased = ids.erase("install_id");
				}
				if (!ids_agreed) {
					erased = ids.erase("play_session_id") || erased;
				}
				// An older crash window removes a report without knowing this file.
				// A report that was sent does not need it any more.
				if ((!ids.has("install_id") && !ids.has("play_session_id")) || !FileAccess::exists(path.get_basename() + ".json") ||
						CrashReporterUtil::read_state(path) == CrashReporterUtil::STATE_SUBMITTED) {
					changed = true;
					dir->remove(name);
				} else if (erased) {
					changed = true;
					CrashReporterUtil::write_text_file(path, CrashReporterUtil::metadata_to_json(ids));
				}
			}
		}
	}
	if (changed && uploading) {
		cancel_upload(); // The next start sends it without the IDs.
	}
}

void CrashReporter::apply_telemetry_consent() {
	clean_player_ids();
	const bool restricted = TelemetryConsent::is_restricted_session();
	const bool crashes_declined = restricted || (has_enabled_override && !enabled_override) ||
			TelemetryConsent::get_category(TelemetryConsent::CATEGORY_CRASHES) == TelemetryConsent::STATE_DECLINED;
	const bool errors_declined = restricted || (has_enabled_override && !enabled_override) ||
			TelemetryConsent::get_category(TelemetryConsent::CATEGORY_ERRORS) == TelemetryConsent::STATE_DECLINED;
	const bool crashes_ok = is_enabled() && is_crashes_allowed();
	const bool errors_ok = is_enabled() && is_errors_allowed();
	const bool perf_ok = is_enabled() && is_performance_allowed();

	if (!crashes_ok) {
		_stop_watchdog();
		if (uploading && !job.id.begins_with("script-")) {
			cancel_upload();
		}
		if (crashes_declined) {
			clear_pending_reports(true, false);
		}
	}
	if (uploading && job.id.begins_with("exit-") && !is_exit_record_allowed()) {
		cancel_upload();
	}
	if (!errors_ok) {
		capture_script_errors = false;
		script_pending.clear();
		if (uploading && job.id.begins_with("script-")) {
			cancel_upload();
		}
		if (errors_declined) {
			clear_pending_reports(false, true);
		}
	}
	if (!perf_ok) {
		context_data.erase("metrics");
		_publish_context();
		// The file about this run must lose the numbers now, and not with the next step.
		// Without a yes to crash reports the file goes as a whole, further down.
		if (crashes_ok) {
			run_hash = 0;
			_save_run_record();
		}
	}
	exits_tick_ms = 0; // The next frame closes or opens the file about this run.
	if (exits_sending && !_may_report_exits()) {
		exits_cancel.set();
	}
	_sync_breakpad_handler();
	if (crashes_ok || errors_ok) {
		_begin_context();
	}
	_sync_exit_record();
	_use_log();
}

String CrashReporter::get_app_id() const {
#ifdef TOOLS_ENABLED
	if (!_uses_project_settings()) {
		const String baked = CR_BAKED(APP_ID).strip_edges();
		return baked.is_empty() ? AppIdentity::editor_fallback_app_id() : baked;
	}
#endif
	return AppIdentity::resolve_app_id(String(CRASH_REPORTER_TEMPLATE_APP_ID), String());
}

String CrashReporter::get_build_id() const {
#ifdef TOOLS_ENABLED
	if (!_uses_project_settings()) {
		const String baked = CR_BAKED(BUILD_ID).strip_edges();
		return baked.is_empty() ? AppIdentity::editor_fallback_build_id() : baked;
	}
#endif
	return AppIdentity::resolve_build_id(String(CRASH_REPORTER_TEMPLATE_BUILD_ID), _setting_string("application/config/version", String()));
}

String CrashReporter::get_app_name() const {
#ifdef TOOLS_ENABLED
	if (!_uses_project_settings()) {
		const String from_env = _resolve_env_or_baked("BLAZIUM_CRASH_REPORTER_APP_NAME", CR_BAKED(APP_NAME), String());
		return from_env.is_empty() ? String("Blazium Editor") : from_env;
	}
#endif
	const String setting = _setting_string("application/crash_reporter/app_name", String());
	if (!setting.is_empty()) {
		return setting;
	}
	return _setting_string("application/config/name", String());
}

String CrashReporter::get_app_version() const {
#ifdef TOOLS_ENABLED
	if (!_uses_project_settings()) {
		const String from_env = _resolve_env_or_baked("BLAZIUM_CRASH_REPORTER_APP_VERSION", String(), String());
		return from_env.is_empty() ? String(VERSION_FULL_NAME) : from_env;
	}
#endif
	const String setting = _setting_string("application/crash_reporter/app_version", String());
	if (!setting.is_empty()) {
		return setting;
	}
	return _setting_string("application/config/version", String());
}

String CrashReporter::get_build_channel() const {
#ifdef TOOLS_ENABLED
	if (!_uses_project_settings()) {
		const String from_env = _resolve_env_or_baked("BLAZIUM_CRASH_REPORTER_BUILD_CHANNEL", CR_BAKED(BUILD_CHANNEL), String());
		return from_env.is_empty() ? String("dev") : from_env;
	}
	// The service files these reports as the developer's own.
	return "editor";
#else
	return _setting_string("application/crash_reporter/build_channel", "release");
#endif
}

String CrashReporter::get_contact_url() const {
#ifdef TOOLS_ENABLED
	if (!_uses_project_settings()) {
		const String from_env = _resolve_env_or_baked("BLAZIUM_CRASH_REPORTER_CONTACT_URL", CR_BAKED(CONTACT_URL), String());
		return from_env.is_empty() ? String("https://github.com/blazium-games/blazium/issues") : from_env;
	}
#endif
	return _setting_string("application/crash_reporter/contact_url", String());
}

String CrashReporter::get_privacy_policy_url() const {
	return _setting_string("application/crash_reporter/privacy_policy_url", String());
}

String CrashReporter::get_endpoint() const {
#ifdef TOOLS_ENABLED
	if (!_uses_project_settings()) {
		return _resolve_env_or_baked("BLAZIUM_CRASH_REPORTER_ENDPOINT", CR_BAKED(ENDPOINT), String());
	}
#endif
	const String baked = String(CRASH_REPORTER_TEMPLATE_ENDPOINT).strip_edges();
	if (!baked.is_empty()) {
		return baked;
	}
	return _setting_string("application/crash_reporter/endpoint", String());
}

String CrashReporter::get_crash_directory() const {
#ifdef TOOLS_ENABLED
	if (!_uses_project_settings()) {
		if (OS::get_singleton() && OS::get_singleton()->has_environment("BLAZIUM_CRASH_REPORTER_CRASH_DIR")) {
			return OS::get_singleton()->get_environment("BLAZIUM_CRASH_REPORTER_CRASH_DIR");
		}
		String base;
		if (EditorPaths::get_singleton()) {
			base = EditorPaths::get_singleton()->get_data_dir();
		} else if (OS::get_singleton()) {
			base = OS::get_singleton()->get_data_path();
		}
		return base.path_join("crashes");
	}
#endif
	String dir_name = _setting_string("application/crash_reporter/crash_dir_name", "crashes");
	if (dir_name.is_empty()) {
		dir_name = "crashes";
	}
	return OS::get_singleton()->get_user_data_dir().path_join(dir_name);
}

String CrashReporter::_resolve_reporter_path() const {
	if (reporter_path_cached) {
		return cached_reporter_path;
	}
	reporter_path_cached = true;
	cached_reporter_path = _compute_reporter_path();
	return cached_reporter_path;
}

String CrashReporter::_compute_reporter_path() const {
#ifdef IOS_ENABLED
	return String(); // An app cannot start another program.
#elif defined(TOOLS_ENABLED)
	const String window_env = "BLAZIUM_CRASH_REPORTER_WINDOW";
	String path = AppIdentity::cmdline_flag_value("crash-reporter");
	if (path.is_empty()) {
		// A game started with Play gets no arguments of the editor.
		return _uses_project_settings() ? OS::get_singleton()->get_environment(window_env) : String();
	}
	if (!path.is_absolute_path()) {
		path = OS::get_singleton()->get_executable_path().get_base_dir().path_join(path);
	}
	OS::get_singleton()->set_environment(window_env, path);
	return path;
#else
	String filename = _setting_string("application/crash_reporter/reporter_filename", String()).strip_edges();
	const String path_setting = _setting_string("application/crash_reporter/reporter_path", String()).strip_edges();
	String rel;
	if (!filename.is_empty()) {
		rel = filename;
	} else if (!path_setting.is_empty()) {
		rel = path_setting;
	} else {
#ifdef WINDOWS_ENABLED
		rel = "crash_reporter.exe";
#else
		rel = "crash_reporter";
#endif
	}
	String path = rel;
	if (!path.is_absolute_path() && OS::get_singleton()) {
		path = OS::get_singleton()->get_executable_path().get_base_dir().path_join(rel);
	}
	const String expected_sha = _setting_string("application/crash_reporter/reporter_sha256", String());
	if (!CrashReporterUtil::sidecar_sha256_matches(path, expected_sha)) {
		ERR_PRINT(vformat("Crash reporter sidecar SHA-256 mismatch or missing file, skip spawn: %s", path));
		return String();
	}
	return path;
#endif
}

String CrashReporter::get_reporter_path() const {
	return _resolve_reporter_path();
}

int CrashReporter::get_upload_mode() const {
#ifdef TOOLS_ENABLED
	if (!_resolve_reporter_path().is_empty()) {
		return UPLOAD_SIDECAR;
	}
	return UPLOAD_DISABLED;
#else
	return _setting_int("application/crash_reporter/upload_mode", UPLOAD_DISABLED);
#endif
}

TypedArray<Dictionary> CrashReporter::get_pending_reports() const {
	return CrashReporterUtil::scan_pending_reports(get_crash_directory(), _setting_int("application/crash_reporter/max_pending", 10), _setting_int("application/crash_reporter/retain_days", 30));
}

bool CrashReporter::has_pending_reports() const {
	return get_pending_reports().size() > 0;
}

Dictionary CrashReporter::get_resolved_config() const {
	Dictionary d;
	d["enabled"] = is_enabled();
	d["app_id"] = get_app_id();
	d["app_name"] = get_app_name();
	d["app_version"] = get_app_version();
	d["build_id"] = get_build_id();
	d["build_channel"] = get_build_channel();
	d["contact_url"] = get_contact_url();
	d["privacy_policy_url"] = get_privacy_policy_url();
	d["endpoint"] = get_endpoint();
	d["reporter_path"] = get_reporter_path();
	d["crash_directory"] = get_crash_directory();
	d["upload_mode"] = get_upload_mode();
	d["breakpad_enabled"] = is_breakpad_enabled();
	d["http_upload_available"] = is_http_upload_available();
	d["crashes_allowed"] = is_crashes_allowed();
	d["errors_allowed"] = is_errors_allowed();
	d["performance_allowed"] = is_performance_allowed();
	d["restricted_session"] = TelemetryConsent::is_restricted_session();
	return d;
}

void CrashReporter::_cache_breakpad_identity() {
#ifdef USE_BREAKPAD
	const CharString app_id = get_app_id().utf8();
	const CharString app_name = get_app_name().utf8();
	const CharString app_version = get_app_version().utf8();
	const CharString engine_version = String(VERSION_FULL_NAME).utf8();
	const CharString engine_hash = String(VERSION_HASH).utf8();
	const CharString os_name = OS::get_singleton()->get_name().utf8();
	const CharString arch = Engine::get_singleton()->get_architecture_name().utf8();
	const CharString channel = get_build_channel().utf8();
	const CharString contact = get_contact_url().utf8();
	const CharString build_id = get_build_id().utf8();
	breakpad_cache_identity(app_id.get_data(), app_name.get_data(), app_version.get_data(), engine_version.get_data(), engine_hash.get_data(), os_name.get_data(), arch.get_data(), channel.get_data(), contact.get_data(), build_id.get_data(), get_endpoint() == "https://api.blazium.online/api/v1/public/crashes");

	String flags;
	if (_uses_project_settings()) {
#ifdef DEBUG_ENABLED
		flags += ", \"debug_build\": true";
#endif
		if (AppIdentity::is_own_computer(get_app_id())) {
			flags += ", \"own_computer\": true";
		}
	}
	breakpad_cache_run_flags(flags.utf8().get_data());

	const int mode = get_upload_mode();
	const bool spawn = is_enabled() && is_crashes_allowed() && _setting_bool("application/crash_reporter/spawn_on_crash", true) && (mode == UPLOAD_SIDECAR || mode == UPLOAD_BOTH);
	const CharString reporter = _resolve_reporter_path().utf8();
	const CharString game = _uses_project_settings() ? OS::get_singleton()->get_executable_path().utf8() : CharString();
	breakpad_cache_spawn(reporter.get_data(), game.get_data(), spawn);
#endif
}

void CrashReporter::_print_console_dump(const String &p_path) {
	String msg = _setting_string("application/crash_reporter/console_message", "Crash dump created at: {path}\nPlease attach this file when reporting issues.");
	msg = msg.replace("{path}", p_path);
	print_error(msg);
	if (!get_app_id().is_empty()) {
		print_error(vformat("Crash reporter app_id: %s", get_app_id()));
	}
	if (!get_build_id().is_empty()) {
		print_error(vformat("Crash reporter build_id: %s", get_build_id()));
	}
	if (!get_endpoint().is_empty()) {
		print_error(vformat("Crash reporter endpoint: %s", get_endpoint()));
	}
}

Error CrashReporter::_launch_reporter_internal(const String &p_report_id) {
	const String path = _resolve_reporter_path();
	if (path.is_empty() || !FileAccess::exists(path)) {
		return ERR_FILE_NOT_FOUND;
	}
	List<String> args;
	args.push_back("--crash-dir");
	args.push_back(get_crash_directory());
	if (!p_report_id.is_empty()) {
		args.push_back("--report-id");
		args.push_back(p_report_id);
	}
	if (!get_endpoint().is_empty()) {
		args.push_back("--endpoint");
		args.push_back(get_endpoint());
	}
	if (!get_app_id().is_empty()) {
		args.push_back("--app-id");
		args.push_back(get_app_id());
	}
	if (!get_build_id().is_empty()) {
		args.push_back("--build-id");
		args.push_back(get_build_id());
	}
	if (!get_contact_url().is_empty()) {
		args.push_back("--contact-url");
		args.push_back(get_contact_url());
	}
	if (!get_privacy_policy_url().is_empty()) {
		args.push_back("--privacy-url");
		args.push_back(get_privacy_policy_url());
	}
	if (TranslationServer::get_singleton()) {
		args.push_back("--language");
		args.push_back(TranslationServer::get_singleton()->get_locale());
	}
	if (ProjectSettings::get_singleton() && ProjectSettings::get_singleton()->has_setting("application/crash_reporter/reporter_args")) {
		const PackedStringArray extra = ProjectSettings::get_singleton()->get_setting_with_override("application/crash_reporter/reporter_args");
		for (int i = 0; i < extra.size(); i++) {
			args.push_back(extra[i]);
		}
	}
	const bool open_console = _setting_bool("application/crash_reporter/spawn_open_console", false);
	return OS::get_singleton()->create_process(path, args, nullptr, open_console);
}

Error CrashReporter::launch_reporter(const String &p_report_id) {
	return _launch_reporter_internal(p_report_id);
}

// Capture only small, explicitly opted-in previews on the main thread.
// A native crash never requests a render or a scene traversal.
static void _collect_scene(Node *p_node, Array &r_nodes) {
	if (!p_node || r_nodes.size() >= 20) {
		return;
	}
	Dictionary entry;
	entry["name"] = String(p_node->get_name()).left(40);
	entry["type"] = p_node->get_class().left(40);
	const Ref<Script> script = p_node->get_script();
	if (script.is_valid()) {
		entry["script"] = script->get_path().get_file().left(48);
	}
	r_nodes.push_back(entry);
	for (int i = 0; i < p_node->get_child_count() && r_nodes.size() < 20; i++) {
		_collect_scene(p_node->get_child(i), r_nodes);
	}
}

void CrashReporter::set_preview_consent(bool p_accepted) {
	ERR_FAIL_COND(!Thread::is_main_thread());
	preview_consent = p_accepted;
	if (!p_accepted) {
		extra_context.clear();
		preview_ms = 0;
		_publish_context();
		if (uploading && job.allow_preview) {
			cancel_upload();
		}
		// Only serialize file access, never network waits or the crash callback.
		MutexLock lock(sidecar_mutex);
		// Revocation also removes optional previews from unsent sidecars.
		const TypedArray<Dictionary> pending = get_pending_reports();
		for (int i = 0; i < pending.size(); i++) {
			const Dictionary row = pending[i];
			Dictionary meta = row.get("metadata", Dictionary());
			Dictionary details = meta.get("metadata", Dictionary());
			if (details.has("preview_jpeg") || details.has("scene_tree")) {
				details.erase("preview_jpeg");
				details.erase("scene_tree");
				const String path = row.get("metadata_path", String());
				CrashReporterUtil::write_text_file(path, CrashReporterUtil::metadata_to_json(meta));
			}
		}
	}
}

void CrashReporter::_capture_preview() {
	extra_context.clear();
	SceneTree *tree = SceneTree::get_singleton();
	if (!tree || !preview_consent || !_setting_bool("application/crash_reporter/require_user_consent", true)) {
		return;
	}
	if (_setting_bool("application/crash_reporter/include_scene_tree", false)) {
		Array entries;
		_collect_scene(tree->get_current_scene(), entries);
		extra_context["scene_tree"] = entries;
	}
	if (!_setting_bool("application/crash_reporter/include_screenshot", false) ||
			!DisplayServer::get_singleton() || DisplayServer::get_singleton()->get_name() == "headless" ||
			DisplayServer::get_singleton()->window_get_mode() == DisplayServer::WINDOW_MODE_MINIMIZED ||
			!tree->get_root() || !tree->get_root()->get_texture().is_valid() || !Image::save_jpg_buffer_func) {
		return;
	}
	Ref<Image> image = tree->get_root()->get_texture()->get_image();
	if (image.is_null() || image->is_empty()) {
		return;
	}
	// Fit a single small game viewport preview in a bounded metadata field.
	const double scale = MIN(1.0, 144.0 / MAX(image->get_width(), image->get_height()));
	image->resize(MAX(1, int(image->get_width() * scale)), MAX(1, int(image->get_height() * scale)));
	image->convert(Image::FORMAT_RGB8);
	const Vector<uint8_t> jpeg = image->save_jpg_to_buffer(0.55);
	if (!jpeg.is_empty() && jpeg.size() <= 3000) {
		extra_context["preview_jpeg"] = CryptoCore::b64_encode_str(jpeg.ptr(), jpeg.size());
	}
}

Dictionary CrashReporter::_describe_build() const {
	Dictionary details;
	if (_uses_project_settings()) {
#ifdef DEBUG_ENABLED
		details["debug_build"] = true;
#endif
		if (AppIdentity::is_own_computer(get_app_id())) {
			details["own_computer"] = true;
		}
	}
	Dictionary data;
	data["metadata"] = details;
	data["app_id"] = get_app_id();
	data["app_name"] = get_app_name();
	data["app_version"] = get_app_version();
	data["build_id"] = get_build_id();
	data["build_channel"] = get_build_channel();
	data["os"] = OS::get_singleton()->get_name();
	data["arch"] = Engine::get_singleton()->get_architecture_name();
	data["engine_version"] = String(VERSION_FULL_NAME);
	data["engine_hash"] = String(VERSION_HASH);
	return data;
}

void CrashReporter::_save_script_report() {
	if (!is_enabled() || !is_errors_allowed()) {
		return;
	}
	// A script error needs no process minidump. A zero-byte marker identifies
	// the local report type and lets it use the same retention/consent queue.
	const String id = "script-" + String(context_data.get("session_id", String()));
	if (id.length() <= 7) {
		return;
	}
	Ref<DirAccess> da = DirAccess::create(DirAccess::ACCESS_FILESYSTEM);
	if (da.is_valid()) {
		da->make_dir_recursive(get_crash_directory());
	}
	Dictionary data = _describe_build();
	Dictionary details = data["metadata"];
	details.merge(extra_context.duplicate(true));
	details["kind"] = "script_error";
	details["context"] = context_data;
	data["id"] = id;
	data["crashed_at"] = Time::get_singleton()->get_datetime_string_from_system(true) + "Z";
	const String base = get_crash_directory().path_join(id);
	const Dictionary ids = _get_player_fields();
	const String ids_path = CrashReporterUtil::player_path_for_dump(base + ".script");
	if (!ids.is_empty()) {
		CrashReporterUtil::write_text_file(ids_path, CrashReporterUtil::metadata_to_json(ids));
	} else if (FileAccess::exists(ids_path)) {
		DirAccess::remove_absolute(ids_path);
	}
	if (CrashReporterUtil::write_text_file(base + ".json", CrashReporterUtil::metadata_to_json(data)) == OK) {
		CrashReporterUtil::write_text_file(base + ".script", String());
	}
}

static String _report_path(const String &p_dir, const String &p_id) {
	if (p_id.is_empty() || p_id != p_id.get_file() || p_id.contains(":")) {
		return String();
	}
	const String path = p_dir.path_join(p_id);
	if (p_id.begins_with("script-") && FileAccess::exists(path + ".script")) {
		return path + ".script";
	}
	if (p_id.begins_with("exit-") && FileAccess::exists(path + ".exit")) {
		return path + ".exit";
	}
	return path + ".dmp";
}

Error CrashReporter::mark_report_submitted(const String &p_id) {
	const String dump = _report_path(get_crash_directory(), p_id);
	if (dump.is_empty() || !FileAccess::exists(dump)) {
		return ERR_FILE_NOT_FOUND;
	}
	return CrashReporterUtil::write_state(dump, CrashReporterUtil::STATE_SUBMITTED);
}

Error CrashReporter::discard_report(const String &p_id) {
	const String dump = _report_path(get_crash_directory(), p_id);
	if (dump.is_empty() || !FileAccess::exists(dump)) {
		return ERR_FILE_NOT_FOUND;
	}
	return CrashReporterUtil::discard_report_files(dump);
}

Error CrashReporter::upload_report(const String &p_id) {
	if (watch_stop.is_set() || !is_http_upload_available()) {
		return ERR_UNAVAILABLE;
	}
	if (!is_enabled()) {
		return ERR_UNAUTHORIZED;
	}
	const bool is_script = p_id.begins_with("script-");
	if (is_script ? !is_errors_allowed() : !is_crashes_allowed()) {
		return ERR_UNAUTHORIZED;
	}
	if (p_id.begins_with("exit-") && !is_exit_record_allowed()) {
		return ERR_UNAUTHORIZED;
	}
	if (get_endpoint().is_empty()) {
		return ERR_UNCONFIGURED;
	}
	if (p_id.is_empty() || p_id != p_id.get_file() || p_id.contains(":")) {
		return ERR_INVALID_PARAMETER;
	}
	if (uploading) {
		return ERR_BUSY;
	}
	startup_frames = 0;
	const String dump = _report_path(get_crash_directory(), p_id);
	if (dump.is_empty() || !FileAccess::exists(dump)) {
		return ERR_FILE_NOT_FOUND;
	}
	if (CrashReporterUtil::read_state(dump) == CrashReporterUtil::STATE_SUBMITTED) {
		return ERR_ALREADY_EXISTS;
	}
	if (CrashReporterUtil::is_unfinished_report(dump)) {
		return ERR_FILE_CORRUPT;
	}
	// Resolve configuration on the main thread. The worker only handles files
	// and HTTP, and never touches the scene tree, project settings or signals.
	job.id = p_id;
	job.dump = dump;
	job.app = get_app_id();
	job.build = get_build_id();
	job.endpoint = get_endpoint();
	job.max_bytes = int64_t(_setting_int("application/crash_reporter/max_upload_mb", 32)) * 1024 * 1024;
	// The text of an Android report is its call stack and not the game's log.
	job.log_kb = CrashReporterUtil::is_exit_marker(dump.get_file()) || _setting_bool("application/crash_reporter/include_logs", true) ? _setting_int("application/crash_reporter/log_tail_kb", 64) : 0;
	job.timeout = _setting_int("application/crash_reporter/timeout_sec", 30);
	job.verify_tls = _setting_bool("application/crash_reporter/verify_tls", true);
	job.retries = _setting_int("application/crash_reporter/retry_count", 3);
	job.backoff = _setting_int("application/crash_reporter/retry_backoff_sec", 5);
	job.discard = _setting_bool("application/crash_reporter/delete_after_upload", true);
	job.total = 0;
	job.allow_preview = preview_consent && _setting_bool("application/crash_reporter/require_user_consent", true);
	upload_cancel.clear();
	upload_done.clear();
	uploading = true;
	upload_thread.start(_upload_worker, this);
	if (!upload_thread.is_started()) {
		uploading = false;
		return ERR_UNAVAILABLE;
	}
	emit_signal(SNAME("upload_started"), p_id);
	return OK;
}

void CrashReporter::_upload_worker(void *p_data) {
	CrashReporter *self = static_cast<CrashReporter *>(p_data);
	UploadJob &task = self->job;
	CrashReporterUtil::write_state(task.dump, CrashReporterUtil::STATE_UPLOADING);
	task.result = self->_send_report();
	if (task.result.error == OK) {
		CrashReporterUtil::write_state(task.dump, CrashReporterUtil::STATE_SUBMITTED);
		if (task.discard) {
			CrashReporterUtil::discard_report_files(task.dump);
		}
	} else {
		const bool refused = CrashReporterHTTP::is_report_refused(task.result);
		CrashReporterUtil::write_state(task.dump, refused ? CrashReporterUtil::STATE_REFUSED : CrashReporterUtil::STATE_FAILED, task.result.message);
	}
	self->upload_done.set();
}

CrashReporterHTTPResult CrashReporter::_send_report() {
	CrashReporterHTTPResult failure;
	Ref<FileAccess> f = FileAccess::open(job.dump, FileAccess::READ);
	if (f.is_null() || int64_t(f->get_length()) > job.max_bytes) {
		failure.error = f.is_null() ? ERR_FILE_CANT_READ : ERR_OUT_OF_MEMORY;
		failure.message = "The dump is missing or exceeds the upload limit.";
		return failure;
	}
	const Vector<uint8_t> dump_bytes = f->get_length() ? f->get_buffer(f->get_length()) : Vector<uint8_t>();
	if (int64_t(dump_bytes.size()) != int64_t(f->get_length())) {
		failure.error = ERR_FILE_CANT_READ;
		failure.message = "Could not read the complete dump.";
		return failure;
	}
	f.unref();
	const String meta_path = CrashReporterUtil::sidecar_path_for_dump(job.dump);
	Dictionary meta;
	{
		MutexLock lock(sidecar_mutex);
		meta = CrashReporterUtil::parse_metadata_json(CrashReporterUtil::read_text_file(meta_path));
		const String ids_path = CrashReporterUtil::player_path_for_dump(job.dump);
		if (FileAccess::exists(ids_path)) {
			const Dictionary ids = CrashReporterUtil::parse_metadata_json(CrashReporterUtil::read_text_file(ids_path));
			for (const char *key : { "install_id", "play_session_id" }) {
				if (ids.has(key)) {
					meta[key] = ids[key];
				}
			}
		}
	}
	meta.erase("dump_path");
	if (meta.has("metadata")) {
		Dictionary info = meta["metadata"];
		const String kind = info.get("kind", String());
		if (!job.allow_preview || (kind != "hang" && kind != "script_error")) {
			info.erase("scene_tree");
			info.erase("preview_jpeg");
		}
		// Also clean what an older version of the game left on the device. The
		// values that the engine writes, such as the driver version, stay.
		Dictionary context = info.get("context", Dictionary());
		for (const char *key : { "breadcrumbs", "tags", "custom" }) {
			if (context.has(key)) {
				context[key] = CrashReporterUtil::redact_value(context[key]);
			}
		}
	}
	meta["id"] = job.id;
	const String original_app = meta.get("app_id", String());
	if (!original_app.is_empty() && original_app != job.app) {
		failure.error = ERR_INVALID_DATA;
		failure.message = "This report belongs to a different application.";
		return failure;
	}
	meta["app_id"] = job.app;
	const String original_build = meta.get("build_id", String());
	if (!original_build.is_empty()) {
		job.build = original_build;
	}
	meta["build_id"] = job.build;
	Vector<uint8_t> log_bytes;
	const String log_path = job.dump.get_basename() + ".log";
	if (job.log_kb > 0 && FileAccess::exists(log_path)) {
		log_bytes = CrashReporterUtil::redact_log(CrashReporterUtil::read_log_tail(log_path, job.log_kb));
	}
	meta["has_log"] = !log_bytes.is_empty();
	meta["has_dump"] = !dump_bytes.is_empty();
	// Both times come from this computer's clock, so their distance is right even
	// when the clock is wrong. Reports of older versions have only the file's time.
	if (!meta.has("crashed_at")) {
		meta["crashed_at"] = Time::get_singleton()->get_datetime_string_from_unix_time(FileAccess::get_modified_time(job.dump)) + "Z";
	}
	meta["sent_at"] = Time::get_singleton()->get_datetime_string_from_system(true) + "Z";
	const String report_json = CrashReporterUtil::metadata_to_json(meta);
	const String ua = vformat("BlaziumCrashReporter/%s", VERSION_FULL_NAME);
	if (CrashReporterHTTP::is_blazium_games_endpoint(job.endpoint)) {
		const Vector<uint8_t> bytes = report_json.to_utf8_buffer();
		job.total = bytes.size() + dump_bytes.size() + log_bytes.size();
		return CrashReporterHTTP::upload_report_two_step(job.endpoint, job.app, job.build, ua, bytes, dump_bytes, log_bytes, job.timeout, job.verify_tls, job.retries, job.backoff, &upload_cancel);
	}
	const CrashReporterUtil::MultipartBody body = CrashReporterUtil::build_multipart(dump_bytes, job.id + ".dmp", report_json, log_bytes, job.id + ".log", "----BlaziumCrashBoundary");
	job.total = body.data.size();
	return CrashReporterHTTP::upload_report(job.endpoint, job.app, job.build, ua, body.data, body.content_type, job.timeout, job.verify_tls, job.retries, job.backoff, &upload_cancel);
}

Error CrashReporter::upload_pending() {
	return _queue_pending(false);
}

Error CrashReporter::_queue_pending(bool p_automatic) {
	if (!is_http_upload_available()) {
		return ERR_UNAVAILABLE;
	}
	if (uploading) {
		return ERR_BUSY;
	}
	const TypedArray<Dictionary> pending = get_pending_reports();
	for (int i = 0; i < pending.size(); i++) {
		const Dictionary row = pending[i];
		if (p_automatic) {
			// The game can still send a refused report again with upload_report().
			if (String(row.get("state", String())) == "refused") {
				continue;
			}
			const Dictionary meta = row.get("metadata", Dictionary());
			const Dictionary details = meta.get("metadata", Dictionary());
			const String kind = details.get("kind", String());
			if (kind == "script_error" || kind == "hang") {
				continue;
			}
		}
		queued.push_back(row.get("id", String()));
	}
	return _start_next();
}

Error CrashReporter::_start_next() {
	Error result = ERR_DOES_NOT_EXIST;
	while (!queued.is_empty()) {
		const String id = queued[0];
		queued.remove_at(0);
		result = upload_report(id);
		if (result == OK) {
			break;
		}
	}
	return result;
}

void CrashReporter::cancel_upload() {
	startup_frames = 0;
	upload_cancel.set();
	queued.clear();
}

bool CrashReporter::is_uploading() const {
	return uploading;
}

void CrashReporter::_poll_upload() {
	if (!uploading || !upload_done.is_set()) {
		return;
	}
	upload_thread.wait_to_finish();
	const CrashReporterHTTPResult result = job.result;
	const String id = job.id;
	const int64_t total = job.total;
	uploading = false;
	if (result.error == OK) {
		emit_signal(SNAME("upload_progress"), id, total, total);
		print_line(vformat("Crash report %s was sent.", id));
		emit_signal(SNAME("upload_succeeded"), id, result.response_code);
	} else {
		if (CrashReporterHTTP::is_report_refused(result)) {
			print_line(vformat("Crash report %s was refused (%s). It is kept and not sent again by itself.", id, result.message));
		} else {
			print_line(vformat("Crash report %s was not sent (%s). It is kept for the next try.", id, result.message));
		}
		if (result.response_code == 429) {
			// The other reports would be turned away as well.
			queued.clear();
		}
		emit_signal(SNAME("upload_failed"), id, result.message, result.response_code);
	}
	if (!uploading) {
		_start_next();
	}
}

void CrashReporter::_on_problem(void *p_userdata, const char *, const char *, int, const char *, const char *, bool, ErrorHandlerType p_type) {
	// Errors can originate on foreign threads. Keep descriptions, paths,
	// player text, server addresses and stack contents out of breadcrumbs.
	CrashReporter *self = static_cast<CrashReporter *>(p_userdata);
	if (p_type == ERR_HANDLER_WARNING) {
		self->warning_count.increment();
	} else {
		self->error_count.increment();
		if (p_type == ERR_HANDLER_SCRIPT) {
			self->script_pending.set();
		}
	}
}

void CrashReporter::add_breadcrumb(const String &p_message) {
	if (!capture_context || p_message.is_empty() || !Thread::is_main_thread()) {
		return;
	}
	Dictionary entry;
	entry["at_ms"] = OS::get_singleton()->get_ticks_msec();
	// Cleaned before it is cut, so that no half of an address stays.
	entry["message"] = CrashReporterUtil::redact_text(p_message.left(4096)).left(120);
	if (breadcrumbs.size() == 50) {
		breadcrumbs.pop_front();
	}
	breadcrumbs.push_back(entry);
	_publish_context();
}

void CrashReporter::set_tag(const String &p_name, const String &p_value) {
	if (!capture_context || !Thread::is_main_thread() || p_name.is_empty() || p_name.length() > 48) {
		return;
	}
	const String name = CrashReporterUtil::redact_text(p_name);
	if (p_value.is_empty()) {
		tags.erase(name);
	} else if (tags.size() < 24 || tags.has(name)) {
		tags[name] = CrashReporterUtil::redact_field(p_name, p_value.left(4096)).left(128);
	}
	_publish_context();
}

void CrashReporter::_publish_context() {
#ifdef CRASH_CONTEXT_ENABLED
	if (capture_context) {
		context_data["breadcrumbs"] = breadcrumbs;
		context_data["tags"] = tags;
	}
#endif
#ifdef ANDROID_ENABLED
	run_changed = true; // process_frame() saves it.
#endif
#ifdef USE_BREAKPAD
	const String json = JSON::stringify(context_data);
	const String extra = extra_context.is_empty() ? String() : JSON::stringify(extra_context);
	const String fields = extra.is_empty() ? String() : extra.substr(1, extra.length() - 2);
	breakpad_cache_context(json.utf8().get_data(), fields.utf8().get_data());
#endif
}

void CrashReporter::_begin_context() {
#ifdef CRASH_CONTEXT_ENABLED
	if (!is_enabled() || (!is_crashes_allowed() && !is_errors_allowed())) {
		return;
	}
	capture_context = _setting_bool("application/crash_reporter/capture_context", false);
	include_system = _setting_bool("application/crash_reporter/include_system_info", true);
	watch_hangs = is_crashes_allowed() && _setting_bool("application/crash_reporter/detect_hangs", false) &&
			_setting_bool("application/crash_reporter/require_user_consent", true);
#ifdef MACOS_ENABLED
	// An open menu, a system dialog and a covered window can stop the frames of a
	// healthy game. Off until each of them is checked on a real Mac.
	watch_hangs = false;
#endif
	// With the analytics setting on, script errors are counted and sent in batches
	// without a report the player has to look at.
	capture_script_errors = is_errors_allowed() && !_setting_bool("application/analytics/script_errors", false) && capture_context && _setting_bool("application/crash_reporter/capture_script_errors", false) && _setting_bool("application/crash_reporter/require_user_consent", true);
#ifndef USE_BREAKPAD
	watch_hangs = false; // Android notices a freeze by itself.
	capture_script_errors = false;
#endif
	if (include_system) {
		context_data["locale"] = OS::get_singleton()->get_locale();
		context_data["cpu"] = OS::get_singleton()->get_processor_name();
	}
	if (include_system && _setting_bool("application/crash_reporter/include_project_settings_dump", false)) {
		Dictionary settings;
		settings["name"] = _setting_string("application/config/name", "");
		settings["version"] = _setting_string("application/config/version", "");
		context_data["project_settings"] = settings;
	}
	if (include_system && ProjectSettings::get_singleton()) {
		const Dictionary custom = GLOBAL_GET("application/crash_reporter/custom_metadata");
		if (!custom.is_empty()) {
			context_data["custom"] = CrashReporterUtil::redact_value(custom);
		}
	}
	if (capture_context) {
		if (!context_data.has("session_id")) {
#ifdef MODULE_ANALYTICS_ENABLED
			if (Analytics::get_singleton() && !Analytics::get_singleton()->get_session_id().is_empty()) {
				context_data["session_id"] = Analytics::get_singleton()->get_session_id();
			}
#endif
		}
		if (!context_data.has("session_id")) {
			CryptoCore::RandomGenerator rng;
			uint8_t session[16];
			if (rng.init() == OK && rng.get_random_bytes(session, sizeof(session)) == OK) {
				context_data["session_id"] = String::hex_encode_buffer(session, sizeof(session));
			}
		}
		if (!problem_handler_added) {
			problem_handler.errfunc = _on_problem;
			problem_handler.userdata = this;
			add_error_handler(&problem_handler);
			problem_handler_added = true;
		}
	}
	_publish_context();
#endif
}

#ifdef IOS_ENABLED
static SafeFlag main_thread_asked;

void CrashReporter::_main_thread_answers(void *p_data) {
	main_thread_asked.clear();
	if (singleton && singleton->last_frame_ms.get()) {
		singleton->last_frame_ms.set(OS::get_singleton()->get_ticks_msec());
	}
}
#endif

void CrashReporter::_watchdog(void *p_data) {
#ifdef USE_BREAKPAD
	CrashReporter *self = static_cast<CrashReporter *>(p_data);
	uint64_t last_report = 0;
#ifdef IOS_ENABLED
	uint64_t last_heartbeat = 0;
	uint64_t last_look = OS::get_singleton()->get_ticks_msec();
	uint64_t silent = 0;
#endif
	while (!self->watch_stop.is_set() && !self->watchdog_stop.is_set()) {
		OS::get_singleton()->delay_usec(100000);
		const uint64_t heartbeat = self->last_frame_ms.get();
		const uint64_t now = OS::get_singleton()->get_ticks_msec();
#ifdef IOS_ENABLED
		// iOS stops the frames of a healthy game, for example when it goes to the
		// background. So ask the main thread itself. The time in which iOS suspends
		// the whole game does not count.
		silent = heartbeat == last_heartbeat ? silent + MIN(now - last_look, uint64_t(200)) : 0;
		last_heartbeat = heartbeat;
		last_look = now;
		if (heartbeat && silent >= 1000 && !main_thread_asked.is_set()) {
			main_thread_asked.set();
			dispatch_async_f(dispatch_get_main_queue(), nullptr, _main_thread_answers);
		}
		const bool frozen = silent > 5000;
#else
		const bool frozen = now > heartbeat + 5000;
#endif
		if (heartbeat && heartbeat != last_report && frozen && !self->watch_stop.is_set() && !self->watchdog_stop.is_set()) {
			// Never call the renderer, SceneTree or a script on this thread.
			last_report = heartbeat;
			breakpad_write_hang();
		}
	}
#endif
}

void CrashReporter::_sample_context(uint64_t p_now) {
#ifdef CRASH_CONTEXT_ENABLED
	DisplayServer *display = DisplayServer::get_singleton();
	if (include_system && !context_data.has("gpu") && RenderingServer::get_singleton()) {
		context_data["gpu"] = RenderingServer::get_singleton()->get_video_adapter_name();
		context_data["driver"] = OS::get_singleton()->get_video_adapter_driver_info();
	}
	if (display && display->get_window_list().size() > 0 && include_system) {
		const Size2i size = display->window_get_size();
		const bool focused = display->window_is_focused();
		const String resolution = vformat("%dx%d", size.x, size.y);
		if (context_data.has("window_size") && String(context_data["window_size"]) != resolution) {
			add_breadcrumb("Window resized");
		}
		if (context_data.has("focused") && bool(context_data["focused"]) != focused) {
			add_breadcrumb(focused ? "Window focused" : "Window unfocused");
		}
		context_data["window_size"] = resolution;
		context_data["focused"] = focused;
	}
	if (!capture_context) {
		_publish_context();
		return;
	}
	SceneTree *tree = SceneTree::get_singleton();
	Node *scene = tree ? tree->get_current_scene() : nullptr;
	const String name = scene ? String(scene->get_name()).left(100) : String();
	if (String(context_data.get("scene", "")) != name) {
		context_data["scene"] = name;
		preview_ms = 0;
		add_breadcrumb("Scene: " + name);
	}
	if (tree) {
		const Ref<MultiplayerAPI> multiplayer = tree->get_multiplayer();
		const Ref<MultiplayerPeer> peer = multiplayer.is_valid() ? multiplayer->get_multiplayer_peer() : Ref<MultiplayerPeer>();
		const int status = peer.is_valid() ? int(peer->get_connection_status()) : int(MultiplayerPeer::CONNECTION_DISCONNECTED);
		if (status != network_status) {
			if (network_status >= 0) {
				add_breadcrumb(status == MultiplayerPeer::CONNECTION_CONNECTED ? "Network connected" : (status == MultiplayerPeer::CONNECTION_CONNECTING ? "Network connecting" : "Network disconnected"));
			}
			network_status = status;
		}
	}
	if (warning_count.get() != last_warnings) {
		last_warnings = warning_count.get();
		add_breadcrumb("Warning");
	}
	if (error_count.get() != last_errors) {
		last_errors = error_count.get();
		add_breadcrumb("Error");
	}
	context_data["uptime_ms"] = p_now;
	if (is_performance_allowed()) {
		Dictionary metrics;
		metrics["window_ms"] = p_now - last_sample_ms;
		metrics["frames"] = sample_frames;
		metrics["fps"] = Engine::get_singleton()->get_frames_per_second();
		metrics["memory_bytes"] = Memory::get_mem_usage();
		metrics["warnings"] = last_warnings;
		metrics["errors"] = last_errors;
		context_data["metrics"] = metrics;
	} else {
		context_data.erase("metrics");
	}
	const bool report_script = is_errors_allowed() && capture_script_errors && script_pending.is_set();
	// A viewport readback can stall rendering. Only refresh the cached
	// preview on a scene change or once every ten seconds.
	if (preview_consent && (report_script || (watch_hangs && (preview_ms == 0 || p_now - preview_ms >= 10000)))) {
		preview_ms = p_now;
		_capture_preview();
	}
	_publish_context();
	if (report_script) {
		// At most one script error per process. Avoid storms in a failing loop.
		capture_script_errors = false;
		_save_script_report();
	}
#endif
}

void CrashReporter::update_reporter_language() {
#ifdef USE_BREAKPAD
	const String locale = TranslationServer::get_singleton() ? TranslationServer::get_singleton()->get_locale() : String();
	if (locale != reporter_language) {
		reporter_language = locale;
		breakpad_cache_language(locale.utf8().get_data());
	}
#endif
}

void CrashReporter::pause_freeze_check() {
	last_frame_ms.set(0);
}

void CrashReporter::process_frame() {
	if (watch_stop.is_set()) {
		return;
	}
	_poll_upload();
	_process_exits(OS::get_singleton()->get_ticks_msec());
	update_reporter_language(); // The player can change it at any time.
	// Let the game finish its first frame before touching a pending queue.
	if (startup_frames > 0 && --startup_frames == 0 && !uploading) {
		_queue_pending(true);
	}
	if (freeze_frames > 0 && --freeze_frames == 0) {
		const TypedArray<Dictionary> freezes = get_freeze_reports();
		for (int i = 0; i < freezes.size(); i++) {
			const Dictionary row = freezes[i];
			// Once for each report, like the reporter window on desktop. Without a
			// listener nobody was asked, so it is told again at the next start.
			const String state_path = CrashReporterUtil::state_path_for_dump(row["dump_path"]);
			List<Connection> listeners;
			get_signal_connection_list(SNAME("freeze_report_ready"), &listeners);
			if (listeners.is_empty() || (FileAccess::exists(state_path) && CrashReporterUtil::read_text_file(state_path).strip_edges() == "shown")) {
				continue;
			}
			CrashReporterUtil::write_text_file(state_path, "shown");
			emit_signal(SNAME("freeze_report_ready"), String(row["id"]));
		}
	}
#ifdef CRASH_CONTEXT_ENABLED
	const uint64_t now = OS::get_singleton()->get_ticks_msec();
	// Not in every frame: a step before a crash can be missing, but the game stays smooth.
	if (run_changed && now - run_saved_ms >= 2000) {
		_save_run_record();
	}
	if (!capture_context && !watch_hangs && !include_system) {
		return;
	}
#ifdef USE_BREAKPAD
	// A game can load for a long time in its first two frames. This runs at the start of a frame, so the freeze check starts when they are finished.
	static int slow_start_frames = 2;
	if (watch_hangs && slow_start_frames > 0) {
		slow_start_frames--;
	} else if (watch_hangs) {
		DisplayServer *display = DisplayServer::get_singleton();
		const bool background = display && display->get_name() != "headless" && display->window_get_mode() == DisplayServer::WINDOW_MODE_MINIMIZED;
		// A debugger stop is intentional, not a frozen game.
		last_frame_ms.set(background || EngineDebugger::is_active() ? 0 : now);
		if (!watchdog.is_started()) {
			watchdog_stop.clear();
			breakpad_watchdog_enable(true);
			watchdog.start(_watchdog, this);
		}
	}
#endif
	sample_frames++;
	if (last_sample_ms == 0 || (capture_context && now - last_sample_ms >= 500)) {
		_sample_context(now);
		last_sample_ms = now;
		sample_frames = 0;
	}
#endif
}

void CrashReporter::set_session_id(const String &p_session) {
	if (context_data.has("session_id")) {
		context_data["session_id"] = p_session;
		_publish_context();
	}
}

void CrashReporter::set_log_path(const String &p_path) {
	log_file = p_path;
	_use_log();
}

// The player can also agree while the game runs, so this runs again after every choice.
void CrashReporter::_use_log() {
#ifdef USE_BREAKPAD
	const bool use_log = !log_file.is_empty() && is_enabled() && is_crashes_allowed() && _setting_bool("application/crash_reporter/include_logs", true);
	// Release templates keep the last lines in memory. A crash would lose them,
	// and a crash handler cannot write them out. This has its own switch, because
	// the project setting for stdout is applied after set_log_path().
	Logger::set_flush_log_file(use_log);
	if (use_log) {
		const String full_path = ProjectSettings::get_singleton()->globalize_path(log_file);
		const int limit = CLAMP(_setting_int("application/crash_reporter/log_tail_kb", 64), 1, 1024);
		breakpad_set_log(full_path.utf8().get_data(), limit * 1024);
		context_data["log_filename"] = full_path.get_file();
		_publish_context();
	}
#endif
}

void CrashReporter::_startup_actions() {
	TelemetryConsent::reload();
	clean_player_ids(); // Before the crash window or an upload reads the reports.
	if (TelemetryConsent::is_restricted_session()) {
		clear_pending_reports(true, true);
		_sync_breakpad_handler();
		_sync_exit_record();
		return;
	}
	if (TelemetryConsent::get_category(TelemetryConsent::CATEGORY_CRASHES) == TelemetryConsent::STATE_DECLINED) {
		clear_pending_reports(true, false);
	}
	if (TelemetryConsent::get_category(TelemetryConsent::CATEGORY_ERRORS) == TelemetryConsent::STATE_DECLINED) {
		clear_pending_reports(false, true);
	}
	if (!is_enabled() || !is_crashes_allowed()) {
		_sync_breakpad_handler();
		_sync_exit_record();
		return;
	}
	_sync_breakpad_handler();
	_sync_exit_record();
	_use_log(); // The project setting for the log is applied after set_log_path().
	CrashReporterUtil::prune_old_reports(get_crash_directory(), _setting_int("application/crash_reporter/max_pending", 10), _setting_int("application/crash_reporter/retain_days", 30));

#ifdef TOOLS_ENABLED
	if (!_resolve_reporter_path().is_empty() && is_enabled() && is_crashes_allowed()) {
		if (CrashReporterUtil::has_unseen_crash(get_pending_reports()) && _setting_bool("application/crash_reporter/spawn_on_next_launch", true)) {
			_launch_reporter_internal(String());
		}
	}
	return;
#else
	const int mode = get_upload_mode();
	bool reporter_started = false;
	if ((mode == UPLOAD_SIDECAR || mode == UPLOAD_BOTH) && _setting_bool("application/crash_reporter/spawn_on_next_launch", true) && has_pending_reports()) {
		// The player decides in the reporter program. A report that they left there
		// is not sent from here, and does not open the window at every start.
		reporter_started = !CrashReporterUtil::has_unseen_crash(get_pending_reports()) && !_resolve_reporter_path().is_empty() && FileAccess::exists(_resolve_reporter_path());
		if (!reporter_started) {
			reporter_started = _launch_reporter_internal(String()) == OK;
		}
	}
	// The reporter program asks the player and sends the same reports. Only send
	// them from here when it is not running.
	if (!reporter_started && (mode == UPLOAD_IN_ENGINE || mode == UPLOAD_BOTH) && !get_endpoint().is_empty() && _setting_bool("application/crash_reporter/upload_on_startup", true) && is_crashes_allowed()) {
		startup_frames = 2;
	}
#endif
}

void CrashReporter::report_user_data_dir_ready() {
	TelemetryConsent::reload();
	_begin_context();
	user_data_ready = true;
#ifdef IOS_ENABLED
	freeze_frames = 2;
#endif
	_startup_actions();
}

String CrashReporter::_get_runs_directory() const {
	return get_crash_directory().path_join("runs");
}

// It opens no window, so it always needs a yes, also when the project does not
// ask for one before a crash report.
bool CrashReporter::_may_report_exits() const {
#if defined(USE_BREAKPAD) && !defined(TOOLS_ENABLED) && !defined(IOS_ENABLED) // iOS ends apps in the background as a matter of course.
	return is_enabled() && TelemetryConsent::is_category_allowed(TelemetryConsent::CATEGORY_CRASHES, true) &&
			_setting_bool("application/crash_reporter/report_unclean_exits", false) && _setting_bool("application/crash_reporter/upload_on_startup", true) &&
			get_upload_mode() != UPLOAD_DISABLED && !UncleanExit::errors_endpoint(get_endpoint()).is_empty();
#else
	return false;
#endif
}

void CrashReporter::_close_run() {
#ifdef USE_BREAKPAD
	if (open_run_id.is_empty()) {
		return;
	}
	breakpad_set_run_file("");
	UncleanExit::remove_run(_get_runs_directory(), open_run_id);
	open_run_id = String();
#endif
}

void CrashReporter::_exits_worker(void *p_data) {
	CrashReporter *self = static_cast<CrashReporter *>(p_data);
	const UncleanExit::Report &report = self->exits_report;
	self->exits_result = CrashReporterHTTP::upload_report(self->exits_endpoint, report.app_id, report.build_id, self->exits_agent, report.body, "application/json", self->exits_timeout, self->exits_verify_tls, 0, 1, &self->exits_cancel);
	self->exits_done.set();
}

void CrashReporter::_process_exits(uint64_t p_now) {
#if defined(USE_BREAKPAD) && !defined(TOOLS_ENABLED) && !defined(IOS_ENABLED)
	if (!user_data_ready || p_now < exits_tick_ms) {
		return;
	}
	exits_tick_ms = p_now + 1000;
	const String dir = _get_runs_directory();
	if (exits_sending && exits_done.is_set()) {
		exits_thread.wait_to_finish();
		exits_sending = false;
		if (exits_result.error == OK || (exits_result.error != ERR_SKIP && !CrashReporterHTTP::may_retry(exits_result))) {
			// Stored, or an answer that will not change.
			UncleanExit::remove_run(dir, exits_report.id);
			exits_sent++;
			exits_retries = 0;
			exits_next_ms = p_now + 1000;
		} else {
			exits_next_ms = p_now + (uint64_t(30000) << MIN(exits_retries, 6));
			exits_retries++;
		}
	}
	if (!_may_report_exits()) {
		if (!exits_forgotten && !exits_sending) {
			_close_run();
			UncleanExit::forget_all(dir);
			exits_looks.clear();
			exits_forgotten = true;
			exits_next_ms = 0;
		}
		return;
	}
	exits_forgotten = false;

	const int64_t time = int64_t(Time::get_singleton()->get_unix_time_from_system());
	if (EngineDebugger::is_active() || OS::get_singleton()->is_disable_crash_handler()) {
		// A stop from the editor is intentional. Without the crash handler a crash would look the same.
		_close_run();
	} else if (!breakpad_has_crashed()) {
		const SceneTree *tree = SceneTree::get_singleton();
		const Node *scene = tree ? tree->get_current_scene() : nullptr;
		const String scene_path = scene ? scene->get_scene_file_path() : String();
		const bool opened = !open_run_id.is_empty();
		if (!opened) {
			CryptoCore::RandomGenerator rng;
			uint8_t random[16];
			if (rng.init() == OK && rng.get_random_bytes(random, sizeof(random)) == OK) {
				open_run_id = String::hex_encode_buffer(random, sizeof(random));
			}
		}
		if (!open_run_id.is_empty() && (!opened || scene_path != open_run_scene || p_now - open_run_saved_ms >= uint64_t(UncleanExit::BEAT_SEC) * 1000)) {
			open_run_scene = scene_path;
			open_run_saved_ms = p_now;
			Dictionary build;
			build["os"] = OS::get_singleton()->get_name();
			build["arch"] = Engine::get_singleton()->get_architecture_name();
			build["build_channel"] = get_build_channel();
			build["engine_version"] = String(VERSION_FULL_CONFIG);
#ifdef DEBUG_ENABLED
			build["debug_build"] = true;
#endif
			if (!DisplayServer::get_singleton() || DisplayServer::get_singleton()->get_name() == "headless") {
				build["origin"] = "server";
			} else if (AppIdentity::is_own_computer(get_app_id())) {
				build["origin"] = "developer";
			}
			Dictionary run;
			run["app_id"] = get_app_id();
			run["build_id"] = get_build_id();
			run["build"] = build;
			if (UncleanExit::save_run(dir, open_run_id, run, scene_path, time) == OK && !opened) {
				breakpad_set_run_file(UncleanExit::run_path(dir, open_run_id).utf8().get_data());
			}
		}
	}

	if (exits_next_ms == 0) {
		exits_next_ms = p_now + 2000; // Let the game start first.
	}
	if (exits_sending || p_now < exits_next_ms) {
		return;
	}
	bool later = false;
	if (exits_sent >= UncleanExit::MAX_REPORTS || !UncleanExit::find_gone(dir, open_run_id, get_app_id(), time, p_now, exits_looks, exits_report, later)) {
		exits_next_ms = later && exits_sent < UncleanExit::MAX_REPORTS ? p_now + UncleanExit::LOOK_AGAIN_MSEC + 1000 : UINT64_MAX;
		return;
	}
	exits_endpoint = UncleanExit::errors_endpoint(get_endpoint());
	exits_agent = "BlaziumCrashReporter/" + String(VERSION_FULL_NAME);
	exits_timeout = _setting_int("application/crash_reporter/timeout_sec", 30);
	exits_verify_tls = _setting_bool("application/crash_reporter/verify_tls", true);
	exits_cancel.clear();
	exits_done.clear();
	exits_thread.start(_exits_worker, this);
	exits_sending = exits_thread.is_started();
	if (!exits_sending) {
		exits_next_ms = UINT64_MAX;
	}
#else
	// Only used above. Clang warns about members that no code uses.
	(void)open_run_saved_ms;
	(void)exits_next_ms;
	(void)exits_sent;
	(void)exits_retries;
	(void)exits_forgotten;
#endif
}

// Freezes on Android and iOS that wait for the player's answer. On desktop the reporter program asks.
TypedArray<Dictionary> CrashReporter::get_freeze_reports() const {
	TypedArray<Dictionary> freezes;
	if (!is_enabled() || !is_crashes_allowed()) {
		return freezes;
	}
	const TypedArray<Dictionary> pending = get_pending_reports();
	for (int i = 0; i < pending.size(); i++) {
		const Dictionary row = pending[i];
		const Dictionary meta = row.get("metadata", Dictionary());
		const Dictionary details = meta.get("metadata", Dictionary());
#ifdef IOS_ENABLED
		const bool ask = !String(row["id"]).begins_with("script-"); // There is no reporter program that asks.
#else
		const bool ask = is_exit_record_allowed() && String(row["id"]).begins_with("exit-");
#endif
		if (ask && String(details.get("kind", String())) == "hang" && String(row["state"]) != "refused") {
			freezes.push_back(row);
		}
	}
	return freezes;
}

// Starts, or ends, the file about this run. It exists only while the player
// agrees and the setting is on, so an earlier run without both is never looked up.
void CrashReporter::_sync_exit_record() {
#ifdef ANDROID_ENABLED
	if (!user_data_ready) {
		return;
	}
	// Android 10 and older keep no record, so there is nothing to look up later.
	const bool allowed = !watch_stop.is_set() && android_get_device_api_level() >= 30 && !OS::get_singleton()->is_disable_crash_handler() && is_exit_record_allowed() && _setting_bool("application/crash_reporter/android_exit_record", false);
	const String path = get_crash_directory().path_join(AndroidExitRecord::RUN_FILE);
	if (!allowed) {
		run_id = String();
		run_record.clear();
		run_changed = false;
		freeze_frames = 0;
		if (FileAccess::exists(path)) {
			DirAccess::remove_absolute(path);
		}
		return;
	}
	if (!run_id.is_empty()) {
		return;
	}
	_read_last_exit();
	CryptoCore::RandomGenerator rng;
	uint8_t random[16];
	if (rng.init() != OK || rng.get_random_bytes(random, sizeof(random)) != OK) {
		return;
	}
	run_id = String::hex_encode_buffer(random, sizeof(random));
	run_record["id"] = run_id;
	run_record["pid"] = OS::get_singleton()->get_process_id();
	run_record["started_ms"] = String::num_int64(int64_t(Time::get_singleton()->get_unix_time_from_system() * 1000.0));
	run_record["report"] = _describe_build();
	run_record["player"] = _get_player_fields();
	run_hash = 0;
	_save_run_record();
#endif
}

void CrashReporter::_save_run_record() {
#ifdef ANDROID_ENABLED
	run_changed = false;
	if (run_id.is_empty()) {
		return;
	}
	run_saved_ms = OS::get_singleton()->get_ticks_msec();
	// These two change all the time. They alone are no reason to write.
	Dictionary steady = context_data.duplicate();
	steady.erase("uptime_ms");
	steady.erase("metrics");
	steady["player"] = run_record.get("player", Dictionary());
	const uint32_t hash = steady.recursive_hash(0);
	if (hash == run_hash) {
		return;
	}
	run_hash = hash;
	run_record["context"] = context_data;
	Ref<DirAccess> da = DirAccess::create(DirAccess::ACCESS_FILESYSTEM);
	if (da.is_valid()) {
		da->make_dir_recursive(get_crash_directory());
	}
	CrashReporterUtil::write_text_file(get_crash_directory().path_join(AndroidExitRecord::RUN_FILE), CrashReporterUtil::metadata_to_json(run_record));
#endif
}

void CrashReporter::_read_last_exit() {
#ifdef ANDROID_ENABLED
	const String dir = get_crash_directory();
	const String path = dir.path_join(AndroidExitRecord::RUN_FILE);
	if (FileAccess::exists(path)) {
		const Dictionary run = CrashReporterUtil::parse_metadata_json(CrashReporterUtil::read_text_file(path));
		AndroidExitRecord::Exit last;
		if (OS_Android::get_singleton()->get_past_exit(int(run.get("pid", 0)), String(run.get("started_ms", "0")).to_int(), last.reason, last.importance, last.time_ms)) {
			// The trace is only read for an end that is reported.
			if (AndroidExitRecord::has_trace(AndroidExitRecord::kind_from_reason(last.reason, last.importance))) {
				last.trace = OS_Android::get_singleton()->get_past_exit_trace(int(run.get("pid", 0)), last.time_ms);
			}
			(void)AndroidExitRecord::save_report(dir, run, last, _setting_int("application/crash_reporter/log_tail_kb", 64) * 1024);
			clean_player_ids(); // The answer of the player may be another one now.
		}
		// After saving: a report has the name of its run, so a second try cannot double it.
		DirAccess::remove_absolute(path);
	}
	freeze_frames = 2;
#endif
}

String CrashReporter::write_minidump() {
#ifndef USE_BREAKPAD
	return String();
#else
	if (!is_enabled() || !is_crashes_allowed()) {
		return String();
	}
	Ref<DirAccess> da = DirAccess::create(DirAccess::ACCESS_FILESYSTEM);
	if (da.is_valid()) {
		da->make_dir_recursive(get_crash_directory());
	}
	_cache_breakpad_identity();
	breakpad_set_dump_path(get_crash_directory().utf8().get_data());
	initialize_breakpad(false);
	const String previous = get_last_dump_path();
	breakpad_write_minidump();
	const String path = get_last_dump_path();
	if (path.is_empty() || path == previous) {
		return String(); // Nothing was written. Every dump has a new name.
	}
	_print_console_dump(path);
	return path;
#endif
}

String CrashReporter::get_last_dump_path() const {
#ifdef USE_BREAKPAD
	const char *path = breakpad_last_dump_path();
	if (path && path[0]) {
		return String::utf8(path);
	}
#endif
	return String();
}

void CrashReporter::induce_crash() {
#ifdef CRASH_CONTEXT_ENABLED
	if (capture_context && Thread::is_main_thread()) {
		_sample_context(OS::get_singleton()->get_ticks_msec());
	}
	volatile int *crash_ptr = nullptr;
	*crash_ptr = 0xDEAD;
#else
	ERR_PRINT("CrashReporter.induce_crash() requires a build with Breakpad (crash_reporter=yes or editor_crash_reporter=yes).");
#endif
}
