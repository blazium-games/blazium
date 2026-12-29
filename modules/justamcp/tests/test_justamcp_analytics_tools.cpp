/**************************************************************************/
/*  test_justamcp_analytics_tools.cpp                                     */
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

#if defined(TESTS_ENABLED) && defined(TOOLS_ENABLED)

#include "test_justamcp_analytics_tools.h"

#include "../justamcp_analytics_watch.h"
#include "../justamcp_runtime.h"
#include "../tools/justamcp_analytics_tools.h"
#include "../tools/justamcp_category_registry.h"
#include "../tools/justamcp_readonly_tools.h"
#include "../tools/justamcp_tool_executor.h"
#include "../tools/justamcp_tool_schema_cache.h"

#include "core/config/engine.h"
#include "core/config/project_settings.h"
#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "core/io/json.h"
#include "core/io/zip_io.h"
#include "core/os/os.h"
#include "tests/test_macros.h"

// The same accessor as in tests/core/config/test_project_settings.
class TestProjectSettingsInternalsAccessor {
public:
	static String &resource_path() {
		return ProjectSettings::get_singleton()->resource_path;
	}
};

static void _write_text_file(const String &p_path, const String &p_content) {
	Ref<FileAccess> f = FileAccess::open(p_path, FileAccess::WRITE);
	REQUIRE(f.is_valid());
	f->store_string(p_content);
	f->close();
}

static void _remove_dir_recursive(const String &p_dir) {
	Ref<DirAccess> da = DirAccess::open(p_dir);
	if (da.is_null()) {
		return;
	}
	da->list_dir_begin();
	String name = da->get_next();
	while (!name.is_empty()) {
		if (name == "." || name == "..") {
			name = da->get_next();
			continue;
		}
		const String full = p_dir.path_join(name);
		if (da->current_is_dir()) {
			_remove_dir_recursive(full);
		} else {
			da->remove(name);
		}
		name = da->get_next();
	}
	da->list_dir_end();
	DirAccess::remove_absolute(ProjectSettings::get_singleton()->globalize_path(p_dir));
}

void test_justamcp_analytics_tools_registration_and_readonly() {
	CHECK(JustAMCPCategoryRegistry::is_registered_category("analytics_tools"));

	CHECK(JustAMCPAnalyticsTools::handles("analytics_status"));
	CHECK(JustAMCPAnalyticsTools::handles("analytics_configure"));
	CHECK(JustAMCPAnalyticsTools::handles("analytics_find_events"));
	CHECK(JustAMCPAnalyticsTools::handles("analytics_watch"));
	CHECK_FALSE(JustAMCPAnalyticsTools::handles("analytics_upload_source"));

	CHECK(JustAMCPReadonlyTools::is_readonly_tool("analytics_status"));
	CHECK(JustAMCPReadonlyTools::is_readonly_tool("blazium_analytics_status"));
	CHECK(JustAMCPReadonlyTools::is_readonly_tool("analytics_find_events"));
	CHECK(JustAMCPReadonlyTools::is_readonly_tool("analytics_watch"));
	CHECK_FALSE(JustAMCPReadonlyTools::is_readonly_tool("analytics_configure"));
	CHECK_FALSE(JustAMCPReadonlyTools::is_readonly_tool("blazium_analytics_configure"));

	JustAMCPToolSchemaCache::invalidate();
	const Array cat_schemas = JustAMCPToolExecutor::collect_tool_schemas_for_category("analytics_tools", false, true, true);
	CHECK_EQ(cat_schemas.size(), 4);

	JustAMCPToolExecutor executor;
	Dictionary status_res = executor.execute_tool("blazium_analytics_status", Dictionary());
	CHECK(bool(status_res.get("ok", false)));
	CHECK_FALSE(bool(status_res.get("network_io", true)));
}

void test_justamcp_analytics_status_and_configure_undo() {
	ProjectSettings *ps = ProjectSettings::get_singleton();
	REQUIRE(ps != nullptr);

	JustAMCPAnalyticsTools::clear_local_undo_history();

	const bool had_enabled = ps->has_setting("application/analytics/enabled");
	const Variant prev_enabled = had_enabled ? ps->get_setting("application/analytics/enabled") : Variant();
	const bool had_app_id = ps->has_setting("application/analytics/app_id");
	const Variant prev_app_id = had_app_id ? ps->get_setting("application/analytics/app_id") : Variant();
	const bool had_build_id = ps->has_setting("application/analytics/build_id");
	const Variant prev_build_id = had_build_id ? ps->get_setting("application/analytics/build_id") : Variant();
	const bool had_consent = ps->has_setting("application/analytics/require_user_consent");
	const Variant prev_consent = had_consent ? ps->get_setting("application/analytics/require_user_consent") : Variant();

	// Configure settings without overwriting project.godot on disk.
	Dictionary cfg_args;
	cfg_args["enabled"] = true;
	cfg_args["app_id"] = "game_test_779";
	cfg_args["build_id"] = "0.9.0-test";
	cfg_args["require_user_consent"] = true;
	cfg_args["save"] = false;

	Dictionary cfg_res = JustAMCPAnalyticsTools::execute("analytics_configure", cfg_args);
	CHECK(bool(cfg_res.get("ok", false)));
	CHECK(bool(cfg_res.get("undo_supported", false)));
	CHECK_EQ(int(cfg_res.get("updated_count", 0)), 4);
	CHECK_FALSE(bool(cfg_res.get("network_io", true)));

	CHECK_EQ(bool(ps->get_setting("application/analytics/enabled")), true);
	CHECK_EQ(String(ps->get_setting("application/analytics/app_id")), String("game_test_779"));
	CHECK_EQ(String(ps->get_setting("application/analytics/build_id")), String("0.9.0-test"));
	CHECK_EQ(bool(ps->get_setting("application/analytics/require_user_consent")), true);

	Dictionary status_res = JustAMCPAnalyticsTools::execute("analytics_status", Dictionary());
	CHECK(bool(status_res.get("ok", false)));
	CHECK_EQ(bool(status_res.get("enabled", false)), true);
	CHECK_EQ(String(status_res.get("app_id", "")), String("game_test_779"));
	CHECK_EQ(String(status_res.get("build_id", "")), String("0.9.0-test"));
	CHECK(status_res.has("consent"));
	CHECK(status_res.has("template_support"));
	CHECK(status_res.has("queue_size"));
	CHECK_FALSE(bool(status_res.get("network_io", true)));

	// Undo restores previous settings cleanly.
	CHECK(JustAMCPAnalyticsTools::can_undo_configure());
	CHECK(JustAMCPAnalyticsTools::undo_last_configure());

	if (had_enabled) {
		CHECK(ps->get_setting("application/analytics/enabled") == prev_enabled);
	} else {
		CHECK_FALSE(ps->has_setting("application/analytics/enabled"));
	}
	if (had_app_id) {
		CHECK(ps->get_setting("application/analytics/app_id") == prev_app_id);
	} else {
		CHECK_FALSE(ps->has_setting("application/analytics/app_id"));
	}
	if (had_build_id) {
		CHECK(ps->get_setting("application/analytics/build_id") == prev_build_id);
	} else {
		CHECK_FALSE(ps->has_setting("application/analytics/build_id"));
	}
	if (had_consent) {
		CHECK(ps->get_setting("application/analytics/require_user_consent") == prev_consent);
	} else {
		CHECK_FALSE(ps->has_setting("application/analytics/require_user_consent"));
	}

	// Reject empty configure payload cleanly.
	Dictionary empty_res = JustAMCPAnalyticsTools::execute("analytics_configure", Dictionary());
	CHECK_FALSE(bool(empty_res.get("ok", true)));
	CHECK_FALSE(bool(empty_res.get("network_io", true)));
	JustAMCPAnalyticsTools::clear_local_undo_history();
}

void test_justamcp_analytics_find_events_catches_typos_locally() {
	const String root_dir = "user://justamcp_analytics_find_test";
	_remove_dir_recursive(root_dir);
	REQUIRE_EQ(DirAccess::make_dir_recursive_absolute(ProjectSettings::get_singleton()->globalize_path(root_dir.path_join("scripts"))), OK);

	// Register a local custom event schema.
	const String schema_json = R"({
  "schemas": [
    {
      "event_name": "boss_killed",
      "enabled": true,
      "fields": [
        { "name": "boss_id", "type": "string", "required": true }
      ]
    }
  ]
})";
	_write_text_file(root_dir.path_join("analytics.json"), schema_json);

	// Write a GDScript file with valid events, a commented-out call, a declaration, and two typos.
	const String player_gd =
			"extends Node\n"
			"func record_event(event_name: String) -> void:\n"
			"\tpass\n"
			"func _on_win() -> void:\n"
			"\t# Analytics.track(\"ignored_comment_typo\")\n"
			"\tAnalytics.track(\"level_complete\", {\"level\": \"forest_1\"})\n"
			"\tAnalytics.track(\"level_cmplete\", {\"level\": \"forest_2\"})\n"
			"\tblazium.queue_event(\"boss_klled\", {\"boss_id\": \"dragon\"})\n"
			"\tblazium.queue_event(\"boss_killed\", {\"boss_id\": \"slime\"})\n";
	_write_text_file(root_dir.path_join("scripts/player.gd"), player_gd);

	// Also verify Luau and C# scanning.
	const String economy_luau =
			"-- Analytics:track(\"ignored_lua_comment\")\n"
			"Analytics:track(\"currency_earned\", { currency = \"gold\", amount = 10 })\n";
	_write_text_file(root_dir.path_join("scripts/economy.luau"), economy_luau);

	Dictionary find_args;
	find_args["dir"] = root_dir;
	Dictionary res = JustAMCPAnalyticsTools::execute("analytics_find_events", find_args);
	CHECK(bool(res.get("ok", false)));
	CHECK_FALSE(bool(res.get("all_valid", true)));
	CHECK_FALSE(bool(res.get("network_io", true)));
	CHECK_EQ(int(res.get("files_scanned", 0)), 2);
	CHECK_EQ(int(res.get("call_count", 0)), 5);
	CHECK_EQ(int(res.get("unregistered_count", 0)), 2);

	const Array unreg = res.get("unregistered", Array());
	REQUIRE_EQ(unreg.size(), 2);

	bool found_level_typo = false;
	bool found_boss = false;
	for (int i = 0; i < unreg.size(); i++) {
		const Dictionary u = unreg[i];
		const String ev = u.get("event", "");
		if (ev == "level_cmplete") {
			found_level_typo = true;
			CHECK_EQ(String(u.get("file", "")), String("scripts/player.gd"));
			CHECK_EQ(int(u.get("line", 0)), 7);
			CHECK_EQ(String(u.get("suggestion", "")), String("level_complete"));
		} else if (ev == "boss_klled") {
			found_boss = true;
			CHECK_EQ(String(u.get("file", "")), String("scripts/player.gd"));
			CHECK_EQ(int(u.get("line", 0)), 8);
			CHECK_EQ(String(u.get("suggestion", "")), String("boss_killed"));
		}
	}
	CHECK(found_level_typo);
	CHECK(found_boss);

	_remove_dir_recursive(root_dir);
}

void test_justamcp_analytics_watch_reads_local_queue_before_send() {
	const String queue_dir = "user://justamcp_analytics_watch_test";
	_remove_dir_recursive(queue_dir);
	REQUIRE_EQ(DirAccess::make_dir_recursive_absolute(ProjectSettings::get_singleton()->globalize_path(queue_dir)), OK);

	// Seed local queue JSONL directly (representing events recorded locally before flush/send).
	const String jsonl =
			"{\"event\":\"level_start\",\"app_id\":\"test_app\",\"build_id\":\"1.0.0\",\"properties\":{\"level\":\"1\"}}\n"
			"{\"event\":\"currency_earned\",\"app_id\":\"test_app\",\"build_id\":\"1.0.0\",\"properties\":{\"currency\":\"gold\",\"amount\":50}}\n"
			"{\"event\":\"level_complete\",\"app_id\":\"test_app\",\"build_id\":\"1.0.0\",\"properties\":{\"level\":\"1\",\"score\":900}}\n";
	_write_text_file(queue_dir.path_join("events.jsonl"), jsonl);

	// Initial watch: limit 2 from index 0.
	Dictionary watch_args;
	watch_args["queue_dir"] = queue_dir;
	watch_args["since_index"] = 0;
	watch_args["limit"] = 2;

	Dictionary res1 = JustAMCPAnalyticsTools::execute("analytics_watch", watch_args);
	CHECK(bool(res1.get("ok", false)));
	CHECK_FALSE(bool(res1.get("network_io", true)));
	CHECK_EQ(int(res1.get("total_recorded", 0)), 3);
	CHECK_EQ(int(res1.get("count", 0)), 2);
	CHECK_EQ(int(res1.get("next_index", 0)), 2);

	const Array ev1 = res1.get("events", Array());
	REQUIRE_EQ(ev1.size(), 2);
	CHECK_EQ(String(Dictionary(ev1[0]).get("event", "")), String("level_start"));
	CHECK_EQ(String(Dictionary(ev1[1]).get("event", "")), String("currency_earned"));

	// Incremental watch from next_index = 2.
	Dictionary watch_args2;
	watch_args2["queue_dir"] = queue_dir;
	watch_args2["since_index"] = int(res1.get("next_index", 0));
	Dictionary res2 = JustAMCPAnalyticsTools::execute("analytics_watch", watch_args2);
	CHECK(bool(res2.get("ok", false)));
	CHECK_EQ(int(res2.get("count", 0)), 1);
	CHECK_EQ(int(res2.get("next_index", 0)), 3);
	const Array ev2 = res2.get("events", Array());
	REQUIRE_EQ(ev2.size(), 1);
	CHECK_EQ(String(Dictionary(ev2[0]).get("event", "")), String("level_complete"));

	// Filter by event name.
	Dictionary filter_args;
	filter_args["queue_dir"] = queue_dir;
	filter_args["event_filter"] = "currency";
	Dictionary res3 = JustAMCPAnalyticsTools::execute("analytics_watch", filter_args);
	CHECK(bool(res3.get("ok", false)));
	CHECK_EQ(int(res3.get("count", 0)), 1);
	const Array ev3 = res3.get("events", Array());
	REQUIRE_EQ(ev3.size(), 1);
	CHECK_EQ(String(Dictionary(ev3[0]).get("event", "")), String("currency_earned"));

	// Also verify analytics_status reports queue_size == 3 for this local queue_dir.
	Dictionary status_args;
	status_args["queue_dir"] = queue_dir;
	Dictionary st = JustAMCPAnalyticsTools::execute("analytics_status", status_args);
	CHECK(bool(st.get("ok", false)));
	CHECK_EQ(int(st.get("queue_size", 0)), 3);

	_remove_dir_recursive(queue_dir);
}

static Array _skipped_with_reason(const Dictionary &p_result, const String &p_key, const String &p_reason) {
	Array paths;
	const Array skipped = p_result.get(p_key, Array());
	for (int i = 0; i < skipped.size(); i++) {
		const Dictionary entry = skipped[i];
		if (String(entry.get("reason", "")) == p_reason) {
			paths.push_back(entry.get("path", ""));
		}
	}
	return paths;
}

static String _absolute(const String &p_path) {
	return ProjectSettings::get_singleton()->globalize_path(p_path);
}

void test_justamcp_analytics_watch_default_reads_game_queue() {
	OS *os = OS::get_singleton();
	Engine *engine = Engine::get_singleton();
	const String env_name = "BLAZIUM_ANALYTICS_QUEUE_DIR";
	const bool had_env = os->has_environment(env_name);
	const String old_env = had_env ? os->get_environment(env_name) : String();
	os->unset_environment(env_name);

	const String game_dir = os->get_user_data_dir().path_join("analytics");
	REQUIRE_EQ(DirAccess::make_dir_recursive_absolute(game_dir), OK);
	const String queue_file = game_dir.path_join("events.jsonl");
	const bool had_file = FileAccess::exists(queue_file);
	const String old_file = had_file ? FileAccess::get_file_as_string(queue_file) : String();
	_write_text_file(queue_file, "{\"event\":\"game_marker_779\",\"event_id\":\"a1\"}\n");

	const bool old_hint = engine->is_editor_hint();
	{
		// The editor has a runtime of its own, which must not answer for the game.
		JustAMCPRuntime runtime;
		engine->set_editor_hint(true);
		const Dictionary editor_watch = JustAMCPAnalyticsTools::execute("analytics_watch", Dictionary());
		const Dictionary editor_status = JustAMCPAnalyticsTools::execute("analytics_status", Dictionary());
		engine->set_editor_hint(false);
		const Dictionary game_watch = JustAMCPRuntime::get_singleton()->execute_command("analytics_watch", Dictionary());
		engine->set_editor_hint(old_hint);

		CHECK(bool(editor_watch.get("ok", false)));
		CHECK_EQ(String(editor_watch.get("source", "")), String("local_queue"));
		CHECK_EQ(String(editor_watch.get("queue_dir", "")), game_dir);
		const Array events = editor_watch.get("events", Array());
		CHECK_EQ(events.size(), 1);
		if (events.size() == 1) {
			CHECK_EQ(String(Dictionary(events[0]).get("event", "")), String("game_marker_779"));
		}

		CHECK_EQ(String(editor_status.get("queue_dir", "")), game_dir);
		CHECK_EQ(int(editor_status.get("queue_size", -1)), 1);
		CHECK_FALSE(Dictionary(editor_status.get("consent", Dictionary())).has("runtime_consent"));
		CHECK_FALSE(Dictionary(editor_status.get("ids", Dictionary())).has("resolved_app_id"));
		CHECK_FALSE(Dictionary(editor_status.get("ids", Dictionary())).has("resolved_build_id"));

		CHECK(bool(game_watch.get("ok", false)));
		CHECK_EQ(String(game_watch.get("queue_dir", "")), game_dir);
		CHECK_EQ(String(game_watch.get("next_event_id", "")), String("a1"));
	}

	if (had_file) {
		_write_text_file(queue_file, old_file);
	} else {
		DirAccess::remove_absolute(queue_file);
	}
	if (had_env) {
		os->set_environment(env_name, old_env);
	}
}

void test_justamcp_analytics_watch_cursor_survives_flush() {
	const String queue_dir = "user://justamcp_analytics_cursor_test";
	const String queue_file = queue_dir.path_join("events.jsonl");
	_remove_dir_recursive(queue_dir);
	REQUIRE_EQ(DirAccess::make_dir_recursive_absolute(_absolute(queue_dir)), OK);

	_write_text_file(queue_file, "{\"event\":\"one\",\"event_id\":\"e1\"}\n{\"event\":\"two\",\"event_id\":\"e2\"}\n{\"event\":\"three\",\"event_id\":\"e3\"}\n");
	Dictionary args;
	args["queue_dir"] = queue_dir;
	args["limit"] = 2;
	Dictionary res = JustAMCPAnalyticsTools::execute("analytics_watch", args);
	CHECK_EQ(int(res.get("next_index", 0)), 2);
	CHECK_EQ(String(res.get("next_event_id", "")), String("e2"));

	// The first event was sent. The position is wrong now, but the ID is not.
	_write_text_file(queue_file, "{\"event\":\"two\",\"event_id\":\"e2\"}\n{\"event\":\"three\",\"event_id\":\"e3\"}\n{\"event\":\"four\",\"event_id\":\"e4\"}\n");
	args["limit"] = 100;
	args["since_index"] = res["next_index"];
	args["since_event_id"] = res["next_event_id"];
	res = JustAMCPAnalyticsTools::execute("analytics_watch", args);
	CHECK_FALSE(bool(res.get("reset", true)));
	CHECK_FALSE(bool(res.get("events_may_be_missed", true)));
	Array events = res.get("events", Array());
	REQUIRE_EQ(events.size(), 2);
	CHECK_EQ(String(Dictionary(events[0]).get("event", "")), String("three"));
	CHECK_EQ(String(Dictionary(events[1]).get("event", "")), String("four"));

	// Nothing new: the cursor stays where it is.
	args["since_index"] = res["next_index"];
	args["since_event_id"] = res["next_event_id"];
	res = JustAMCPAnalyticsTools::execute("analytics_watch", args);
	CHECK_EQ(int(res.get("count", -1)), 0);
	CHECK_FALSE(bool(res.get("reset", true)));
	CHECK_EQ(String(res.get("next_event_id", "")), String("e4"));

	// Everything was sent, and the queue grew past the old position again.
	_write_text_file(queue_file, "{\"event\":\"five\",\"event_id\":\"e5\"}\n{\"event\":\"six\",\"event_id\":\"e6\"}\n{\"event\":\"seven\",\"event_id\":\"e7\"}\n{\"event\":\"eight\",\"event_id\":\"e8\"}\n");
	res = JustAMCPAnalyticsTools::execute("analytics_watch", args);
	CHECK(bool(res.get("reset", false)));
	CHECK(bool(res.get("events_may_be_missed", false)));
	CHECK_EQ(int(res.get("count", 0)), 4);

	// Queues without IDs restart when the position is past the end.
	_write_text_file(queue_file, "{\"event\":\"nine\"}\n");
	Dictionary index_args;
	index_args["queue_dir"] = queue_dir;
	index_args["since_index"] = 4;
	res = JustAMCPAnalyticsTools::execute("analytics_watch", index_args);
	CHECK(bool(res.get("reset", false)));
	CHECK(bool(res.get("events_may_be_missed", false)));
	CHECK_EQ(int(res.get("count", 0)), 1);
	CHECK_EQ(int(res.get("next_index", 0)), 1);
	CHECK_EQ(String(res.get("next_event_id", "none")), String());

	// A position alone cannot prove that nothing was sent, and the answer says so.
	index_args["since_index"] = 1;
	res = JustAMCPAnalyticsTools::execute("analytics_watch", index_args);
	CHECK_FALSE(bool(res.get("reset", true)));
	CHECK_FALSE(bool(res.get("cursor_verified", true)));

	_remove_dir_recursive(queue_dir);
}

void test_justamcp_analytics_find_events_receivers_and_folders() {
	const String root_dir = "user://justamcp_analytics_folders_test";
	const String typo = "\tAnalytics.track(\"level_cmplete\")\n";
	_remove_dir_recursive(root_dir);
	for (const char *dir : { "build", "vendor", ".hidden", "node_modules", "ignored", "addons/blazium_games", "addons/other" }) {
		REQUIRE_EQ(DirAccess::make_dir_recursive_absolute(_absolute(root_dir.path_join(dir))), OK);
		_write_text_file(root_dir.path_join(dir).path_join("a.gd"), typo);
	}
	_write_text_file(root_dir.path_join("ignored/.gdignore"), "");
	_write_text_file(root_dir.path_join("main.gd"), "\t$BlaziumGames.track(\"boss_klled\")\n\tother.track(\"not_analytics\")\n");
	_write_text_file(root_dir.path_join("native.cpp"), "BlaziumAPI_TrackEvent(\"level_strt\", nullptr);\n");

	Dictionary args;
	args["dir"] = root_dir;
	Dictionary res = JustAMCPAnalyticsTools::execute("analytics_find_events", args);
	CHECK(bool(res.get("ok", false)));
	CHECK_FALSE(bool(res.get("truncated", true)));

	HashSet<String> found;
	const Array unregistered = res.get("unregistered", Array());
	for (int i = 0; i < unregistered.size(); i++) {
		const Dictionary entry = unregistered[i];
		found.insert(String(entry.get("file", "")) + "=" + String(entry.get("event", "")));
	}
	CHECK_EQ(found.size(), 5);
	CHECK(found.has("main.gd=boss_klled"));
	CHECK(found.has("native.cpp=level_strt"));
	CHECK(found.has("build/a.gd=level_cmplete"));
	CHECK(found.has("vendor/a.gd=level_cmplete"));
	CHECK(found.has("addons/other/a.gd=level_cmplete"));

	CHECK(_skipped_with_reason(res, "skipped_dirs", "hidden").has(".hidden"));
	CHECK(_skipped_with_reason(res, "skipped_dirs", "node_modules").has("node_modules"));
	CHECK(_skipped_with_reason(res, "skipped_dirs", "gdignore").has("ignored"));
	CHECK(_skipped_with_reason(res, "skipped_dirs", "blazium_games_plugin").has("addons/blazium_games"));

	_remove_dir_recursive(root_dir);
}

void test_justamcp_analytics_find_events_limits_and_links() {
	const String root_dir = "user://justamcp_analytics_limits_test";
	_remove_dir_recursive(root_dir);
	REQUIRE_EQ(DirAccess::make_dir_recursive_absolute(_absolute(root_dir.path_join("real"))), OK);
	_write_text_file(root_dir.path_join("real/a.gd"), "\tAnalytics.track(\"level_start\")\n\tAnalytics.track(\"level_fail\")\n");
	_write_text_file(root_dir.path_join("real/b.gd"), "\tAnalytics.track(\"level_complete\")\n");

	Dictionary args;
	args["dir"] = root_dir;
	Dictionary res = JustAMCPAnalyticsTools::execute("analytics_find_events", args);
	CHECK(bool(res.get("all_valid", false)));
	CHECK_EQ(int(res.get("call_count", 0)), 3);

	args["max_files"] = 1;
	res = JustAMCPAnalyticsTools::execute("analytics_find_events", args);
	CHECK(bool(res.get("truncated", false)));
	CHECK_EQ(String(res.get("truncated_reason", "")), String("max_files"));
	CHECK_EQ(int(res.get("files_scanned", 0)), 1);
	CHECK_FALSE(bool(res.get("all_valid", true)));

	args.erase("max_files");
	args["max_results"] = 1;
	res = JustAMCPAnalyticsTools::execute("analytics_find_events", args);
	CHECK(bool(res.get("truncated", false)));
	CHECK_EQ(String(res.get("truncated_reason", "")), String("max_results"));
	CHECK_EQ(int(res.get("call_count", 0)), 1);
	CHECK_FALSE(bool(res.get("all_valid", true)));
	args.erase("max_results");

	// A file above the read limit is named, and the result is not called valid.
	_write_text_file(root_dir.path_join("real/large.gd"), String("#").repeat(1048577));
	res = JustAMCPAnalyticsTools::execute("analytics_find_events", args);
	CHECK(_skipped_with_reason(res, "skipped_files", "too_large").has("real/large.gd"));
	CHECK_FALSE(bool(res.get("all_valid", true)));
	DirAccess::remove_absolute(_absolute(root_dir.path_join("real/large.gd")));

	// Making links needs extra rights on Windows.
	Ref<DirAccess> da = DirAccess::create(DirAccess::ACCESS_FILESYSTEM);
	const String link = _absolute(root_dir.path_join("real/loop"));
	if (da->create_link(_absolute(root_dir), link) == OK) {
		res = JustAMCPAnalyticsTools::execute("analytics_find_events", args);
		CHECK(_skipped_with_reason(res, "skipped_dirs", "link").has("real/loop"));
		CHECK_EQ(int(res.get("call_count", 0)), 3);

		Dictionary link_args;
		link_args["dir"] = root_dir.path_join("real/loop");
		CHECK_FALSE(bool(JustAMCPAnalyticsTools::execute("analytics_find_events", link_args).get("ok", true)));
		// Remove the link before the folder, so that cleaning up does not follow it.
		REQUIRE_EQ(da->remove(link), OK);
	}

	_remove_dir_recursive(root_dir);
}

void test_justamcp_analytics_configure_confirm_and_save_error() {
	ProjectSettings *ps = ProjectSettings::get_singleton();
	JustAMCPAnalyticsTools::clear_local_undo_history();
	const String root_dir = _absolute("user://justamcp_analytics_save_test");
	const String project_file = root_dir.path_join("project.godot");
	_remove_dir_recursive(root_dir);
	REQUIRE_EQ(DirAccess::make_dir_recursive_absolute(root_dir), OK);
	const String old_resource_path = TestProjectSettingsInternalsAccessor::resource_path();
	TestProjectSettingsInternalsAccessor::resource_path() = root_dir;

	const String prefix = "application/analytics/";
	Dictionary safe_values;
	safe_values["require_user_consent"] = true;
	safe_values["school_project"] = true;
	safe_values["anonymous"] = true;
	safe_values["verify_tls"] = true;
	safe_values["endpoint"] = "https://example.com/events";
	Dictionary weak_values;
	weak_values["require_user_consent"] = false;
	weak_values["school_project"] = false;
	weak_values["anonymous"] = false;
	weak_values["verify_tls"] = false;
	weak_values["endpoint"] = "https://example.org/events";

	Dictionary old_values;
	const Array names = safe_values.keys();
	for (int i = 0; i < names.size(); i++) {
		const String key = prefix + String(names[i]);
		old_values[key] = ps->has_setting(key) ? ps->get_setting(key) : Variant();
		ps->set_setting(key, safe_values[names[i]]);
	}

	for (int i = 0; i < names.size(); i++) {
		const String key = prefix + String(names[i]);
		Dictionary args;
		args[names[i]] = weak_values[names[i]];
		args["app_id"] = "must_not_be_saved";
		// Text is not a confirmation.
		args["confirm"] = "true";
		Dictionary res = JustAMCPAnalyticsTools::execute("analytics_configure", args);
		CHECK_FALSE(bool(res.get("ok", true)));
		CHECK(bool(res.get("requires_confirmation", false)));
		CHECK(Dictionary(res.get("warnings", Dictionary())).has(key));
		CHECK(ps->get_setting(key) == safe_values[names[i]]);
		CHECK(String(ps->get_setting(prefix + "app_id", "")) != String("must_not_be_saved"));
	}
	CHECK_FALSE(FileAccess::exists(project_file));
	CHECK_FALSE(JustAMCPAnalyticsTools::can_undo_configure());

	// A nested value cannot confirm or hide the change.
	Dictionary nested_args;
	Dictionary nested = weak_values.duplicate();
	nested["confirm"] = true;
	nested_args["settings"] = nested;
	CHECK(bool(JustAMCPAnalyticsTools::execute("analytics_configure", nested_args).get("requires_confirmation", false)));

	Dictionary confirmed = weak_values.duplicate();
	confirmed["confirm"] = true;
	Dictionary res = JustAMCPAnalyticsTools::execute("analytics_configure", confirmed);
	CHECK(bool(res.get("ok", false)));
	CHECK(bool(res.get("saved", false)));
	CHECK_EQ(Dictionary(res.get("warnings", Dictionary())).size(), 5);
	CHECK(FileAccess::get_file_as_string(project_file).contains("https://example.org/events"));
	CHECK_FALSE(bool(ps->get_setting(prefix + "school_project")));
	CHECK(JustAMCPAnalyticsTools::undo_last_configure());
	CHECK(bool(ps->get_setting(prefix + "school_project")));

	// Turning protection on needs no confirmation.
	ps->set_setting(prefix + "school_project", false);
	Dictionary stronger;
	stronger["school_project"] = true;
	stronger["save"] = false;
	CHECK(bool(JustAMCPAnalyticsTools::execute("analytics_configure", stronger).get("ok", false)));
	JustAMCPAnalyticsTools::clear_local_undo_history();

	// A folder in place of the file makes saving fail.
	DirAccess::remove_absolute(project_file);
	REQUIRE_EQ(DirAccess::make_dir_recursive_absolute(project_file), OK);
	const Variant old_app_id = ps->get_setting(prefix + "app_id", Variant());
	Dictionary unsaved;
	unsaved["app_id"] = "cannot_be_saved";
	ERR_PRINT_OFF;
	res = JustAMCPAnalyticsTools::execute("analytics_configure", unsaved);
	ERR_PRINT_ON;
	CHECK_FALSE(bool(res.get("ok", true)));
	CHECK_FALSE(bool(res.get("saved", true)));
	CHECK(ps->get_setting(prefix + "app_id", Variant()) == old_app_id);
	CHECK_FALSE(JustAMCPAnalyticsTools::can_undo_configure());

	const Array old_keys = old_values.keys();
	for (int i = 0; i < old_keys.size(); i++) {
		ps->set_setting(old_keys[i], old_values[old_keys[i]]);
	}
	TestProjectSettingsInternalsAccessor::resource_path() = old_resource_path;
	JustAMCPAnalyticsTools::clear_local_undo_history();
	_remove_dir_recursive(root_dir);
}

void test_justamcp_analytics_configure_performance() {
	ProjectSettings *ps = ProjectSettings::get_singleton();
	JustAMCPAnalyticsTools::clear_local_undo_history();
	const String prefix = "application/analytics/";
	const PackedStringArray switches = { "script_errors", "performance/frame", "performance/cpu_gpu", "performance/rendering", "performance/memory", "performance/network", "performance/loading", "performance/custom", "performance/gpu_driver" };

	Dictionary all;
	all["save"] = false;
	for (const String &name : switches) {
		CHECK_FALSE(bool(ps->get_setting(prefix + name, false)));
		Dictionary args;
		args[name.replace("/", "_")] = true;
		args["save"] = false;
		const Dictionary res = JustAMCPAnalyticsTools::execute("analytics_configure", args);
		CHECK_MESSAGE(bool(res.get("requires_confirmation", false)), name);
		CHECK(Dictionary(res.get("warnings", Dictionary())).has(prefix + name));
		CHECK_FALSE(bool(ps->get_setting(prefix + name, false)));
		all[name.replace("/", "_")] = true;
	}

	all["confirm"] = true;
	all["performance_frame_window_sec"] = 30;
	all["performance_level_window_sec"] = 99999;
	all["test_mode"] = true;
	const Dictionary res = JustAMCPAnalyticsTools::execute("analytics_configure", all);
	CHECK(bool(res.get("ok", false)));
	for (const String &name : switches) {
		CHECK_MESSAGE(bool(ps->get_setting(prefix + name)), name);
	}
	CHECK_EQ(int(ps->get_setting(prefix + "performance/frame_window_sec")), 30);
	CHECK_EQ(int(ps->get_setting(prefix + "performance/level_window_sec")), 3600);

	const Dictionary status = JustAMCPAnalyticsTools::execute("analytics_status", Dictionary());
	const Dictionary performance = status.get("performance", Dictionary());
	CHECK(bool(performance.get("gpu_driver", false)));
	CHECK_EQ(int(performance.get("frame_window_sec", 0)), 30);
	CHECK(bool(status.get("script_errors", false)));
	CHECK(bool(status.get("test_mode", false)));

	// Turning a measurement off needs no confirmation.
	Dictionary off;
	off["performance_frame"] = false;
	off["save"] = false;
	CHECK(bool(JustAMCPAnalyticsTools::execute("analytics_configure", off).get("ok", false)));
	CHECK(JustAMCPAnalyticsTools::undo_last_configure());
	CHECK(JustAMCPAnalyticsTools::undo_last_configure());
	CHECK_FALSE(bool(ps->get_setting(prefix + "performance/memory", false)));
	JustAMCPAnalyticsTools::clear_local_undo_history();
}

static void _write_template_zip(const String &p_path, const String &p_content) {
	Ref<FileAccess> io_file;
	zlib_filefunc_def io = zipio_create_io(&io_file);
	zipFile zip = zipOpen2(p_path.utf8().get_data(), APPEND_STATUS_CREATE, nullptr, &io);
	REQUIRE(zip != nullptr);
	const CharString content = p_content.utf8();
	zipOpenNewFileInZip(zip, "blazium.wasm", nullptr, nullptr, 0, nullptr, 0, nullptr, Z_DEFLATED, Z_BEST_SPEED);
	zipWriteInFileInZip(zip, content.get_data(), content.length());
	zipCloseFileInZip(zip);
	zipClose(zip, nullptr);
}

void test_justamcp_analytics_status_checks_templates() {
	const String root_dir = _absolute("user://justamcp_analytics_template_test");
	_remove_dir_recursive(root_dir);
	REQUIRE_EQ(DirAccess::make_dir_recursive_absolute(root_dir), OK);
	const String old_resource_path = TestProjectSettingsInternalsAccessor::resource_path();
	TestProjectSettingsInternalsAccessor::resource_path() = root_dir;

	// The name of the setting lies across the first two chunks that are read.
	const String filler = String("x").repeat((1 << 20) - 10);
	const String with = filler + "application/analytics/timeout_sec" + filler;
	const String without = filler + "application/analytics/enabled" + filler;
	_write_text_file(root_dir.path_join("with.bin"), with);
	_write_text_file(root_dir.path_join("without.bin"), without);
	_write_text_file(root_dir.path_join("packed.bin"), without + "UPX!");
	_write_template_zip(root_dir.path_join("with.zip"), with);
	_write_template_zip(root_dir.path_join("without.zip"), without);

	const struct {
		const char *platform;
		const char *file;
		Variant supported;
	} cases[] = {
		{ "Linux", "with.bin", true },
		{ "Linux", "without.bin", false },
		{ "Windows Desktop", "packed.bin", Variant() },
		{ "Web", "with.zip", true },
		{ "Web", "without.zip", false },
		{ "Web", "missing.zip", Variant() },
		{ "Some Console", "", Variant() },
	};
	String presets;
	int index = 0;
	for (const auto &test_case : cases) {
		const String section = "preset." + itos(index++);
		const String file = String(test_case.file).is_empty() ? String() : root_dir.path_join(test_case.file);
		presets += "[" + section + "]\nname=\"" + section + "\"\nplatform=\"" + test_case.platform + "\"\n[" + section + ".options]\ncustom_template/release=\"" + file + "\"\n";
	}
	_write_text_file(root_dir.path_join("export_presets.cfg"), presets);

	// The second time the answers are remembered.
	for (int attempt = 0; attempt < 2; attempt++) {
		const Dictionary status = JustAMCPAnalyticsTools::execute("analytics_status", Dictionary());
		const Array found = Dictionary(status.get("template_support", Dictionary())).get("presets", Array());
		REQUIRE_EQ(found.size(), index);
		for (int i = 0; i < index; i++) {
			const Dictionary preset = found[i];
			REQUIRE(preset.has("analytics_supported"));
			CHECK_MESSAGE(preset["analytics_supported"] == cases[i].supported, vformat("%s %s", cases[i].platform, cases[i].file));
			const bool explained = !Array(preset["warnings"]).is_empty();
			CHECK_EQ(explained, cases[i].supported != Variant(true));
		}
	}

	TestProjectSettingsInternalsAccessor::resource_path() = old_resource_path;
	_remove_dir_recursive(root_dir);
}

#endif
