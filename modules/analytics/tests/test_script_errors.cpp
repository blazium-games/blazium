/**************************************************************************/
/*  test_script_errors.cpp                                                */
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

#include "test_script_errors.h"

#include "analytics_test_server.h"

#include "core/config/project_settings.h"
#include "core/config/telemetry_consent.h"
#include "core/io/dir_access.h"
#include "core/io/json.h"
#include "core/io/stream_peer_tcp.h"
#include "core/io/tcp_server.h"
#include "core/os/os.h"
#include "core/os/thread.h"

#include "modules/analytics/analytics.h"
#include "modules/analytics/analytics_queue.h"
#include "modules/analytics/script_errors.h"

static void _script_error(ScriptErrorLog &p_log, const char *p_file, int p_line, const char *p_function = "_process") {
	ScriptErrorLog::on_error(&p_log, p_function, p_file, p_line, "Invalid access to key 'marigold@example.com'.", "/home/marigold/save.json", false, ERR_HANDLER_SCRIPT);
}

void test_script_error_places() {
	ScriptErrorLog log;
	_script_error(log, "res://player.gd", 42);
	log.set_enabled(true);
	CHECK(log.take(10).is_empty());

	// Ten seconds of an error in each frame are one entry with its count.
	for (int i = 0; i < 600; i++) {
		log.next_frame("res://level.tscn", 1000000 + i * 16667, 1800000000 + i / 60);
		_script_error(log, "res://player.gd", 42);
	}
	Array errors = log.take(10);
	REQUIRE(errors.size() == 1);
	Dictionary entry = errors[0];
	CHECK(entry["type"] == "SCRIPT_ERROR");
	CHECK(entry["file"] == "res://player.gd");
	CHECK(int(entry["line"]) == 42);
	CHECK(entry["function"] == "_process");
	CHECK(entry["scene"] == "res://level.tscn");
	CHECK(int(entry["count"]) == 600);
	CHECK(int64_t(entry["time"]) == 1800000009);
	CHECK(bool(entry["first_in_run"]));
	CHECK(!JSON::stringify(errors).contains("marigold"));

	// A second batch has only what came after the first.
	CHECK(log.take(10).is_empty());
	_script_error(log, "res://player.gd", 42);
	errors = log.take(10);
	REQUIRE(errors.size() == 1);
	entry = errors[0];
	CHECK(int(entry["count"]) == 1);
	CHECK(!bool(entry["first_in_run"]));

	// What could not be stored goes with the next batch.
	log.give_back(errors);
	_script_error(log, "res://player.gd", 42);
	errors = log.take(10);
	REQUIRE(errors.size() == 1);
	CHECK(int(Dictionary(errors[0])["count"]) == 2);

	// The engine's hash is the same for these two names.
	_script_error(log, "res://Ab.gd", 1);
	_script_error(log, "res://BA.gd", 1);
	CHECK(log.take(10).size() == 2);

	// Places outside the project, warnings and shaders are left out.
	_script_error(log, "/home/marigold/player.gd", 1);
	_script_error(log, "core/object/object.cpp", 1);
	ScriptErrorLog::on_error(&log, "f", "res://player.gd", 7, "", "", false, ERR_HANDLER_WARNING);
	ScriptErrorLog::on_error(&log, "f", "res://a.gdshader", 7, "", "", false, ERR_HANDLER_SHADER);
	ScriptErrorLog::on_error(&log, "f", "core/object/object.cpp", 7, "", "", false, ERR_HANDLER_ERROR);
	CHECK(log.take(10).is_empty());

	// An error of the engine counts for the script that called it.
	const ScriptErrorLog::Frame caller = { "res://door.gd", "open", 3 };
	log.record(false, caller, { caller, { "res://level.gd", "_ready", 9 } });
	errors = log.take(10);
	REQUIRE(errors.size() == 1);
	entry = errors[0];
	CHECK(entry["type"] == "ERROR");
	const Array stack = entry["stack"];
	REQUIRE(stack.size() == 2);
	CHECK(Dictionary(stack[1])["function"] == "_ready");

	_script_error(log, "res://player.gd", 42);
	log.set_enabled(false);
	log.set_enabled(true);
	CHECK(log.take(10).is_empty());
}

void test_script_error_limits() {
	ScriptErrorLog log;
	log.set_enabled(true);
	uint64_t now = ScriptErrorLog::SPAN_USEC;
	log.next_frame(String(), now, 0);
	for (int i = 0; i < 8; i++) {
		_script_error(log, "res://a.gd", i);
	}
	CHECK(log.take(200).size() == ScriptErrorLog::NEW_PER_FRAME);
	CHECK(log.get_dropped() == 3);
	_script_error(log, "res://a.gd", 0); // A known place still counts.
	CHECK(log.take(200).size() == 1);

	for (int frame = 1; frame < 20; frame++) {
		log.next_frame(String(), now + frame * 16667, 0);
		_script_error(log, "res://b.gd", frame);
	}
	CHECK(log.take(200).size() == ScriptErrorLog::NEW_PER_SPAN - ScriptErrorLog::NEW_PER_FRAME);

	for (int i = 0; i < 400; i++) {
		now += ScriptErrorLog::SPAN_USEC;
		log.next_frame(String(), now, 0);
		_script_error(log, "res://c.gd", i);
	}
	CHECK(log.take(200).size() == ScriptErrorLog::MAX_PLACES - ScriptErrorLog::NEW_PER_SPAN);
}

#ifdef THREADS_ENABLED
static void _fail_often(void *p_log) {
	for (int i = 0; i < 5000; i++) {
		_script_error(*static_cast<ScriptErrorLog *>(p_log), "res://worker.gd", i % 4);
	}
}
#endif

void test_script_error_threads() {
#ifdef THREADS_ENABLED
	ScriptErrorLog log;
	log.set_enabled(true);
	Thread threads[4];
	for (Thread &thread : threads) {
		thread.start(_fail_often, &log);
	}
	int64_t total = 0;
	for (int i = 0; i < 100; i++) {
		log.next_frame(String(), i, 0);
		const Array errors = log.take(10);
		for (int j = 0; j < errors.size(); j++) {
			total += int64_t(Dictionary(errors[j])["count"]);
		}
	}
	for (Thread &thread : threads) {
		thread.wait_to_finish();
	}
	const Array rest = log.take(10);
	for (int j = 0; j < rest.size(); j++) {
		total += int64_t(Dictionary(rest[j])["count"]);
	}
	CHECK(total == 20000);
#endif
}

void test_script_error_consent() {
	CHECK(ScriptErrors::errors_endpoint("https://blazium.games/api/v1/public/events") == "https://blazium.games/api/v1/public/errors");
	CHECK(ScriptErrors::errors_endpoint("https://example.com") == "https://example.com/v1/errors");
	CHECK(ScriptErrors::errors_endpoint("https://example.com/v1/events?key=1") == "https://example.com/v1/errors?key=1");
	CHECK(ScriptErrors::errors_endpoint("https://example.com/collect").is_empty());
#ifdef ANALYTICS_ENABLED
	Ref<TCPServer> server;
	server.instantiate();
	REQUIRE(server->listen(0, IPAddress("127.0.0.1")) == OK);
	const auto set = [](const String &p_name, const Variant &p_value) {
		ProjectSettings::get_singleton()->set("application/analytics/" + p_name, p_value);
	};
	const String dir = OS::get_singleton()->get_cache_path().path_join("analytics_module_test").path_join("script_errors");
	OS::get_singleton()->set_environment("BLAZIUM_ANALYTICS_QUEUE_DIR", dir);
	OS::get_singleton()->set_environment("BLAZIUM_TELEMETRY_CONSENT_PATH", String());
	DirAccess::make_dir_recursive_absolute(dir);
	DirAccess::remove_absolute(dir.path_join("telemetry_consent.json"));
	TelemetryConsent::clear_runtime_cache();
	set("enabled", true);
	set("app_id", "analytics-unit-test");
	set("build_id", "test");
	set("endpoint", vformat("http://127.0.0.1:%d/v1/events", server->get_local_port()));

	{
		// Off by default: the engine does not even get the error handler.
		ScriptErrors off(Analytics::get_singleton());
		off.install();
		CHECK(off.get_log() == nullptr);

		set("script_errors", true);
		ScriptErrors errors(Analytics::get_singleton());
		errors.install();
		REQUIRE(errors.get_log() != nullptr);
		uint64_t now = 1000000;
		// Not chosen yet, and not in place of the player's own choice.
		set("require_user_consent", false);
		errors.process(now, 0);
		CHECK(!errors.get_log()->is_enabled());
		set("require_user_consent", true);
		TelemetryConsent::set_category(TelemetryConsent::CATEGORY_PERFORMANCE, TelemetryConsent::STATE_ACCEPTED);
		errors.refresh(now);
		CHECK(!errors.get_log()->is_enabled());

		TelemetryConsent::set_category(TelemetryConsent::CATEGORY_ERRORS, TelemetryConsent::STATE_ACCEPTED);
		errors.refresh(now);
		CHECK(errors.get_log()->is_enabled());
		errors.process(now, 0);
		_script_error(*errors.get_log(), "res://player.gd", 42);
		errors.store();
		const TypedArray<Dictionary> rows = AnalyticsQueue::load(errors.get_directory());
		REQUIRE(rows.size() == 1);
		const Dictionary row = rows[0];
		const Dictionary batch = JSON::parse_string(row["batch"]);
		CHECK(String(batch["id"]).length() == 32);
		CHECK(batch.has("engine_hash"));
		CHECK(Array(batch["errors"]).size() == 1);
		CHECK(!batch.has("session_id"));
		CHECK(!batch.has("install_id"));

		// A build with a fixed endpoint must not send test data there.
		REQUIRE(Analytics::get_singleton()->get_endpoint().begins_with("http://127.0.0.1:"));
		OS::get_singleton()->delay_usec(50000);
		CHECK(!server->is_connection_available());
		errors.send(now);
		Ref<StreamPeerTCP> peer;
		String head;
		for (int i = 0; i < 500 && !head.contains("\r\n"); i++) {
			now += 16667;
			errors.process(now, 0);
			if (peer.is_null() && server->is_connection_available()) {
				peer = server->take_connection();
			}
			if (peer.is_valid()) {
				peer->poll();
				const int available = peer->get_available_bytes();
				if (available > 0) {
					Vector<uint8_t> data;
					data.resize(available);
					int received = 0;
					peer->get_partial_data(data.ptrw(), available, received);
					head += String::utf8((const char *)data.ptr(), received);
				}
			}
			OS::get_singleton()->delay_usec(5000);
		}
		CHECK(head.begins_with("POST /v1/errors HTTP/1.1"));

		// Withdrawn: the request ends, and the file goes with it.
		TelemetryConsent::set_category(TelemetryConsent::CATEGORY_ERRORS, TelemetryConsent::STATE_DECLINED);
		errors.refresh(now);
		_script_error(*errors.get_log(), "res://player.gd", 42);
		errors.store();
		CHECK(!DirAccess::dir_exists_absolute(errors.get_directory()));
		errors.shutdown();
	}
	server->stop();
	TelemetryConsent::set_category(TelemetryConsent::CATEGORY_PERFORMANCE, TelemetryConsent::STATE_DECLINED);
	set("script_errors", false);
	set("enabled", false);
	set("endpoint", String());
#endif
}

void test_script_error_refused() {
#ifdef ANALYTICS_ENABLED
	Ref<TCPServer> server;
	server.instantiate();
	REQUIRE(server->listen(0, IPAddress("127.0.0.1")) == OK);
	const auto set = [](const String &p_name, const Variant &p_value) {
		ProjectSettings::get_singleton()->set("application/analytics/" + p_name, p_value);
	};
	const String dir = OS::get_singleton()->get_cache_path().path_join("analytics_module_test").path_join("script_errors_refused");
	OS::get_singleton()->set_environment("BLAZIUM_ANALYTICS_QUEUE_DIR", dir);
	OS::get_singleton()->set_environment("BLAZIUM_TELEMETRY_CONSENT_PATH", String());
	DirAccess::make_dir_recursive_absolute(dir);
	DirAccess::remove_absolute(dir.path_join("telemetry_consent.json"));
	TelemetryConsent::clear_runtime_cache();
	set("enabled", true);
	set("app_id", "analytics-unit-test");
	set("build_id", "test");
	set("script_errors", true);
	set("endpoint", vformat("http://127.0.0.1:%d/v1/events", server->get_local_port()));
	TelemetryConsent::set_category(TelemetryConsent::CATEGORY_ERRORS, TelemetryConsent::STATE_ACCEPTED);
	{
		// A build with a fixed endpoint must not send test data there.
		REQUIRE(Analytics::get_singleton()->get_endpoint().begins_with("http://127.0.0.1:"));
		ScriptErrors errors(Analytics::get_singleton());
		errors.install();
		REQUIRE(errors.get_log() != nullptr);
		uint64_t now = 1000000;
		errors.process(now, 0);
		REQUIRE(errors.get_log()->is_enabled());
		AnalyticsQueue::clear(errors.get_directory());
		_script_error(*errors.get_log(), "res://player.gd", 42);
		errors.store();
		REQUIRE(AnalyticsQueue::load(errors.get_directory()).size() == 1);

		// A limit passes, so the batch waits for another try.
		const auto step = [&errors, &now]() {
			now += 16667;
			errors.process(now, 0);
			return !errors.get_log()->is_enabled();
		};
		errors.send(now);
		CHECK(analytics_answer_once(server, "429 Too Many Requests", step).begins_with("POST /v1/errors HTTP/1.1"));
		CHECK(errors.get_log()->is_enabled());
		CHECK(AnalyticsQueue::load(errors.get_directory()).size() == 1);

		// 403 stays the same: a school project does not become another one.
		errors.cancel_send();
		errors.send(now);
		ERR_PRINT_OFF;
		CHECK(analytics_answer_once(server, "403 Forbidden", step).begins_with("POST /v1/errors HTTP/1.1"));
		ERR_PRINT_ON;
		CHECK(!errors.get_log()->is_enabled());
		CHECK(!DirAccess::dir_exists_absolute(errors.get_directory()));

		// Nothing starts again in this run, even if the player chooses again.
		TelemetryConsent::set_category(TelemetryConsent::CATEGORY_ERRORS, TelemetryConsent::STATE_DECLINED);
		errors.refresh(now);
		TelemetryConsent::set_category(TelemetryConsent::CATEGORY_ERRORS, TelemetryConsent::STATE_ACCEPTED);
		errors.process(now + 120000000, 0);
		_script_error(*errors.get_log(), "res://player.gd", 42);
		errors.store();
		CHECK(!errors.get_log()->is_enabled());
		CHECK(!DirAccess::dir_exists_absolute(errors.get_directory()));
		OS::get_singleton()->delay_usec(50000);
		CHECK(!server->is_connection_available());
		errors.shutdown();
	}
	server->stop();
	TelemetryConsent::set_category(TelemetryConsent::CATEGORY_ERRORS, TelemetryConsent::STATE_DECLINED);
	set("script_errors", false);
	set("enabled", false);
	set("endpoint", String());
#endif
}
