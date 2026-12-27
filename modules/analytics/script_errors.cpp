/**************************************************************************/
/*  script_errors.cpp                                                     */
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

#include "script_errors.h"

#include "analytics.h"
#include "analytics_http.h"
#include "analytics_queue.h"
#include "performance_metrics.h"

#include "core/config/app_identity.h"
#include "core/config/engine.h"
#include "core/config/project_settings.h"
#include "core/config/telemetry_consent.h"
#include "core/crypto/crypto_core.h"
#include "core/debugger/engine_debugger.h"
#include "core/io/dir_access.h"
#include "core/io/json.h"
#include "core/math/math_funcs.h"
#include "core/object/script_language.h"
#include "core/os/os.h"
#include "core/os/time.h"
#include "core/version.h"
#include "scene/main/node.h"
#include "servers/display_server.h"

static constexpr uint64_t SECOND = 1000000;
static constexpr uint64_t STORE_INTERVAL = 60 * SECOND;

// A path outside the project can hold the name of a player, or of a file on the
// computer that built the engine.
static bool _in_project(const String &p_path) {
	return p_path.begins_with("res://");
}

void ScriptErrorLog::on_error(void *p_log, const char *p_function, const char *p_file, int p_line, const char *, const char *, bool, ErrorHandlerType p_type) {
	ScriptErrorLog *self = static_cast<ScriptErrorLog *>(p_log);
	if (!self->enabled.is_set() || (p_type != ERR_HANDLER_SCRIPT && p_type != ERR_HANDLER_ERROR)) {
		return;
	}
	Frame place;
	const bool placed = p_type == ERR_HANDLER_SCRIPT && p_file && _in_project(String::utf8(p_file));
	if (placed) {
		place = { String::utf8(p_file).left(255), String::utf8(p_function).left(128), p_line };
	}
	// GDScript only keeps a call stack while a debugger is attached. C# and Luau
	// know the stack of the script error that they report. Each language has its
	// own stack, and only one of them belongs to the place that failed.
	Vector<Frame> stack;
	for (int i = 0; (placed || EngineDebugger::is_active()) && i < ScriptServer::get_language_count(); i++) {
		Vector<Frame> frames;
		for (const ScriptLanguage::StackInfo &info : ScriptServer::get_language(i)->debug_get_current_stack_info()) {
			if (_in_project(info.file) && frames.size() < MAX_FRAMES) {
				frames.push_back({ info.file.left(255), info.func.left(128), info.line });
			}
		}
		if (frames.is_empty()) {
			continue;
		}
		const bool belongs = !placed || frames[0].file == place.file;
		if (belongs || stack.is_empty()) {
			stack = frames;
		}
		if (belongs) {
			break;
		}
	}
	if (placed) {
		// The error names its own place.
	} else if (!stack.is_empty()) {
		place = stack[0]; // The script that called the engine function.
	} else {
		return;
	}
	self->record(p_type == ERR_HANDLER_SCRIPT, place, stack);
}

String ScriptErrorLog::_key(bool p_script, const Frame &p_place) {
	return (p_script ? "s:" : "e:") + itos(p_place.line) + ":" + p_place.function + "@" + p_place.file;
}

void ScriptErrorLog::set_enabled(bool p_enabled) {
	enabled.set_to(p_enabled);
	if (!p_enabled) {
		MutexLock lock(mutex);
		places.clear();
		dropped = 0;
	}
}

void ScriptErrorLog::next_frame(const String &p_scene, uint64_t p_now, int64_t p_time) {
	MutexLock lock(mutex);
	scene = p_scene;
	clock = p_time;
	new_in_frame = 0;
	if (p_now - span_start >= SPAN_USEC) {
		span_start = p_now;
		new_in_span = 0;
	}
}

// A place that is known only gets a higher count, which costs little however
// often the error happens. The limits are for new places.
void ScriptErrorLog::record(bool p_script, const Frame &p_place, const Vector<Frame> &p_stack) {
	const String key = _key(p_script, p_place);
	MutexLock lock(mutex);
	if (!enabled.is_set()) {
		return; // The player withdrew the consent in the meantime.
	}
	total++;
	Place *known = places.getptr(key);
	if (!known) {
		if (places.size() >= MAX_PLACES || new_in_frame >= NEW_PER_FRAME || new_in_span >= NEW_PER_SPAN) {
			dropped++;
			return;
		}
		new_in_frame++;
		new_in_span++;
		Place fresh;
		fresh.script = p_script;
		fresh.place = p_place;
		fresh.stack = p_stack;
		known = &places.insert(key, fresh)->value;
	}
	known->count++;
	known->scene = scene;
	known->last_time = clock;
}

Array ScriptErrorLog::take(int p_max) {
	Array out;
	MutexLock lock(mutex);
	for (KeyValue<String, Place> &item : places) {
		Place &place = item.value;
		if (!place.count) {
			continue;
		}
		if (out.size() >= p_max) {
			break;
		}
		Dictionary entry;
		entry["type"] = place.script ? "SCRIPT_ERROR" : "ERROR";
		entry["file"] = place.place.file;
		entry["line"] = place.place.line;
		entry["function"] = place.place.function;
		Array stack;
		for (const Frame &frame : place.stack) {
			Dictionary row;
			row["file"] = frame.file;
			row["line"] = frame.line;
			row["function"] = frame.function;
			stack.push_back(row);
		}
		entry["stack"] = stack;
		entry["scene"] = place.scene;
		const int64_t count = MIN(place.count, MAX_COUNT);
		entry["count"] = count;
		entry["first_in_run"] = !place.reported;
		if (place.last_time > 0) {
			entry["time"] = place.last_time;
		}
		out.push_back(entry);
		place.reported = true;
		place.count -= count; // The rest goes with the next batch.
	}
	return out;
}

// Puts back what could not be stored.
void ScriptErrorLog::give_back(const Array &p_errors) {
	MutexLock lock(mutex);
	if (!enabled.is_set()) {
		return;
	}
	for (int i = 0; i < p_errors.size(); i++) {
		const Dictionary entry = p_errors[i];
		const Frame frame = { entry["file"], entry["function"], int(entry["line"]) };
		Place *place = places.getptr(_key(String(entry["type"]) == "SCRIPT_ERROR", frame));
		if (place) {
			place->count += int64_t(entry["count"]);
			place->reported = !bool(entry["first_in_run"]);
		}
	}
}

uint64_t ScriptErrorLog::get_dropped() {
	MutexLock lock(mutex);
	return dropped;
}

uint64_t ScriptErrorLog::get_total() {
	MutexLock lock(mutex);
	return total;
}

ScriptErrors::~ScriptErrors() {
	_uninstall();
	cancel_send();
}

bool ScriptErrors::is_wanted() {
#ifdef ANALYTICS_ENABLED
	return !(Engine::get_singleton() && Engine::get_singleton()->is_editor_hint()) && bool(GLOBAL_GET("application/analytics/enabled")) &&
			bool(GLOBAL_GET("application/analytics/script_errors"));
#else
	return false;
#endif
}

String ScriptErrors::get_directory() const {
	const String base = analytics->get_queue_directory();
	return base.is_empty() ? String() : base.path_join("script_errors");
}

String ScriptErrors::errors_endpoint(const String &p_endpoint) {
	const String metrics = PerformanceMetrics::metrics_endpoint(p_endpoint);
	if (metrics.is_empty()) {
		return metrics;
	}
	const int query = metrics.find("?");
	const String address = query < 0 ? metrics : metrics.substr(0, query);
	return address.trim_suffix("metrics") + "errors" + (query < 0 ? String() : metrics.substr(query));
}

void ScriptErrors::install() {
	if (install_tried) {
		return;
	}
	install_tried = true;
	if (is_wanted()) {
		log = memnew(ScriptErrorLog);
		handler.errfunc = ScriptErrorLog::on_error;
		handler.userdata = log;
		add_error_handler(&handler);
	}
}

void ScriptErrors::_uninstall() {
	if (log) {
		remove_error_handler(&handler); // Waits for a thread that is in it.
		memdelete(log);
		log = nullptr;
	}
}

void ScriptErrors::_forget() {
	cancel_send();
	retries = 0;
	const String dir = get_directory();
	if (!dir.is_empty() && DirAccess::dir_exists_absolute(dir)) {
		AnalyticsQueue::clear(dir);
		// Another program can hold the file. Try again on the next refresh.
		started = DirAccess::remove_absolute(dir) == OK;
	}
}

void ScriptErrors::refresh(uint64_t p_now) {
	// A player who has not chosen has not agreed.
	const bool wanted = log && !stopped && !refused && is_wanted() && TelemetryConsent::is_category_allowed(TelemetryConsent::CATEGORY_ERRORS, true);
	const bool before = log && log->is_enabled();
	if (started && wanted == before) {
		return;
	}
	started = true;
	if (log) {
		log->set_enabled(wanted);
	}
	if (!wanted) {
		_forget();
		return;
	}
	next_store = p_now + 10 * SECOND;
	next_send = next_store; // What the last run left behind.
}

void ScriptErrors::process(uint64_t p_now, uint64_t p_scene) {
	if (stopped) {
		return;
	}
	if (request) {
		_poll_request(p_now);
	}
	if (p_now >= next_tick) {
		next_tick = p_now + SECOND;
		refresh(p_now);
	}
	if (!log || !log->is_enabled()) {
		return;
	}
	if (p_scene != scene_id) {
		scene_id = p_scene;
		const Node *scene = Object::cast_to<Node>(ObjectDB::get_instance(ObjectID(p_scene)));
		scene_path = scene && _in_project(scene->get_scene_file_path()) ? scene->get_scene_file_path().left(128) : String();
	}
	log->next_frame(scene_path, p_now, int64_t(Time::get_singleton()->get_unix_time_from_system()));
	if (p_now >= next_store) {
		next_store = p_now + STORE_INTERVAL;
		store();
	}
	if (!request && p_now >= next_send) {
		send(p_now);
	}
}

void ScriptErrors::store() {
	if (!log || !log->is_enabled()) {
		return;
	}
	for (int i = 0; i < ScriptErrorLog::MAX_PLACES / MAX_ENTRIES; i++) {
		const Array errors = log->take(MAX_ENTRIES);
		if (errors.is_empty()) {
			return;
		}
		if (!_store_batch(errors)) {
			log->give_back(errors);
			return;
		}
	}
}

bool ScriptErrors::_store_batch(const Array &p_errors) {
	uint8_t bytes[16];
	CryptoCore::RandomGenerator rng;
	if (rng.init() != OK || rng.get_random_bytes(bytes, sizeof(bytes)) != OK) {
		return false;
	}
	const String id = String::hex_encode_buffer(bytes, sizeof(bytes));
	OS *os = OS::get_singleton();
	Dictionary batch;
	batch["id"] = id; // The same after a retry, so that nothing counts twice.
	batch["os"] = os->get_name();
	batch["arch"] = Engine::get_singleton()->get_architecture_name();
	batch["channel"] = analytics->get_release_channel();
	batch["engine_version"] = String(VERSION_FULL_CONFIG);
	batch["engine_hash"] = String(VERSION_HASH);
	batch["editor"] = EngineDebugger::is_active() || os->has_feature("editor");
	batch["debug_build"] = os->has_feature("debug");
	if (!DisplayServer::get_singleton() || DisplayServer::get_singleton()->get_name() == "headless") {
		batch["origin"] = "server";
	} else if (AppIdentity::is_own_computer(analytics->get_app_id())) {
		batch["origin"] = "developer";
	}
	batch["errors"] = p_errors;
	Dictionary row;
	row["event_id"] = id;
	row["client_time"] = int64_t(Time::get_singleton()->get_unix_time_from_system());
	row["app_id"] = analytics->get_app_id();
	row["build_id"] = analytics->get_build_id();
	row["count"] = p_errors.size();
	// Kept as text: reading numbers back from JSON would turn counts into decimals.
	row["batch"] = JSON::stringify(batch, "", false);
	const Error err = AnalyticsQueue::append(get_directory(), row, MAX_QUEUE_BYTES);
	return err == OK || err == ERR_PARAMETER_RANGE_ERROR; // One that is too large stays too large.
}

void ScriptErrors::send(uint64_t p_now) {
	// Asked again here, because another thread may have withdrawn the consent.
	if (request || stopped || !log || !log->is_enabled() || !TelemetryConsent::is_category_allowed(TelemetryConsent::CATEGORY_ERRORS, true)) {
		return;
	}
	next_send = p_now + STORE_INTERVAL;
	const String endpoint = errors_endpoint(analytics->get_endpoint());
	const TypedArray<Dictionary> rows = AnalyticsQueue::load(get_directory(), 1);
	if (endpoint.is_empty() || rows.is_empty()) {
		return;
	}
	const Dictionary row = rows[0];
	const String app = analytics->get_app_id();
	const String build = row.get("build_id", String());
	const Vector<uint8_t> body = String(row.get("batch", String())).to_utf8_buffer();
	const int count = row.get("count", 0);
	sending_ids[String(row.get("event_id", String()))] = true;
	if (String(row.get("app_id", String())) != app || body.is_empty() || count < 1 || app.is_empty() || build.is_empty() ||
			app.contains("\r") || app.contains("\n") || build.contains("\r") || build.contains("\n")) {
		// It can never be sent, and must not hold up the next one.
		AnalyticsQueue::acknowledge(get_directory(), sending_ids);
		sending_ids.clear();
		return;
	}
	if (!bytes_sent.take(p_now / 1000, body.size(), MAX_BYTES_PER_HOUR)) {
		sending_ids.clear();
		return;
	}
	request = memnew(AnalyticsHTTP);
	request->start(endpoint, app, build, body, count, int(GLOBAL_GET("application/analytics/timeout_sec")), bool(GLOBAL_GET("application/analytics/verify_tls")));
}

void ScriptErrors::_poll_request(uint64_t p_now) {
	if (!request->poll()) {
		return;
	}
	const int code = request->get_code();
	if (AnalyticsHTTP::is_final_refusal(code)) {
		refused = true;
		WARN_PRINT(vformat("Analytics: the service refused script errors (HTTP %d). They are off until the next start.", code));
		refresh(p_now); // Stops counting and deletes what is waiting.
		return;
	}
	if (request->get_accepted() < 0 || AnalyticsQueue::acknowledge(get_directory(), sending_ids) != OK) {
		_retry(p_now);
		return;
	}
	cancel_send();
	retries = 0;
	next_send = p_now + 5 * SECOND;
}

void ScriptErrors::_retry(uint64_t p_now) {
	cancel_send();
	const uint64_t delay = (30 * SECOND) << MIN(retries, 6);
	retries++;
	next_send = p_now + delay + Math::rand() % (delay / 2);
}

void ScriptErrors::cancel_send() {
	if (request) {
		memdelete(request);
		request = nullptr;
	}
	sending_ids.clear();
}

void ScriptErrors::shutdown() {
	if (stopped) {
		return;
	}
	cancel_send();
	store();
	stopped = true;
	_uninstall();
}
