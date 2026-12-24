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

#include "../tools/justamcp_analytics_tools.h"
#include "../tools/justamcp_category_registry.h"
#include "../tools/justamcp_readonly_tools.h"
#include "../tools/justamcp_tool_executor.h"
#include "../tools/justamcp_tool_schema_cache.h"

#include "core/config/project_settings.h"
#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "core/io/json.h"
#include "tests/test_macros.h"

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

#endif
