/**************************************************************************/
/*  test_project_settings.h                                               */
/**************************************************************************/
/*                         This file is part of:                          */
/*                             GODOT ENGINE                               */
/*                        https://godotengine.org                         */
/**************************************************************************/
/* Copyright (c) 2014-present Godot Engine contributors (see AUTHORS.md). */
/* Copyright (c) 2007-2014 Juan Linietsky, Ariel Manzur.                  */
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

#include "core/config/project_settings.h"
#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "core/variant/variant.h"
#include "tests/test_macros.h"
#include "tests/test_utils.h"

class TestProjectSettingsInternalsAccessor {
public:
	static String &resource_path() {
		return ProjectSettings::get_singleton()->resource_path;
	}
};

namespace TestProjectSettings {

// TODO: Handle some cases failing on release builds. See: https://github.com/godotengine/godot/pull/88452
#ifdef TOOLS_ENABLED
TEST_CASE("[ProjectSettings] Get existing setting") {
	ProjectSettings *ps = ProjectSettings::get_singleton();
	const Variant saved_name = ps->get_setting("application/config/name");
	ps->set_setting("application/config/name", "ProjectSettings Test");

	CHECK(ps->has_setting("application/config/name"));

	Variant variant = ps->get_setting("application/config/name");
	CHECK_EQ(variant.get_type(), Variant::STRING);

	String name = variant;
	CHECK_EQ(name, "ProjectSettings Test");

	ps->set_setting("application/config/name", saved_name);
}

TEST_CASE("[ProjectSettings] Default value is ignored if setting exists") {
	ProjectSettings *ps = ProjectSettings::get_singleton();
	const Variant saved_name = ps->get_setting("application/config/name");
	ps->set_setting("application/config/name", "ProjectSettings Test");

	CHECK(ps->has_setting("application/config/name"));

	Variant variant = ps->get_setting("application/config/name", "SomeDefaultValue");
	CHECK_EQ(variant.get_type(), Variant::STRING);

	String name = variant;
	CHECK_EQ(name, "ProjectSettings Test");

	ps->set_setting("application/config/name", saved_name);
}
#endif // TOOLS_ENABLED

TEST_CASE("[ProjectSettings] Non existing setting is null") {
	CHECK_FALSE(ProjectSettings::get_singleton()->has_setting("not_existing_setting"));

	Variant variant = ProjectSettings::get_singleton()->get_setting("not_existing_setting");
	CHECK_EQ(variant.get_type(), Variant::NIL);
}

TEST_CASE("[ProjectSettings] Non existing setting should return default value") {
	CHECK_FALSE(ProjectSettings::get_singleton()->has_setting("not_existing_setting"));

	Variant variant = ProjectSettings::get_singleton()->get_setting("not_existing_setting");
	CHECK_EQ(variant.get_type(), Variant::NIL);

	variant = ProjectSettings::get_singleton()->get_setting("not_existing_setting", "my_nice_default_value");
	CHECK_EQ(variant.get_type(), Variant::STRING);

	String name = variant;
	CHECK_EQ(name, "my_nice_default_value");

	CHECK_FALSE(ProjectSettings::get_singleton()->has_setting("not_existing_setting"));
}

TEST_CASE("[ProjectSettings] Set value should be returned when retrieved") {
	const String custom_setting = "my_custom_setting";
	if (ProjectSettings::get_singleton()->has_setting(custom_setting)) {
		ProjectSettings::get_singleton()->clear(custom_setting);
	}

	CHECK_FALSE(ProjectSettings::get_singleton()->has_setting(custom_setting));

	Variant variant = ProjectSettings::get_singleton()->get_setting(custom_setting);
	CHECK_EQ(variant.get_type(), Variant::NIL);

	ProjectSettings::get_singleton()->set_setting(custom_setting, true);
	CHECK(ProjectSettings::get_singleton()->has_setting(custom_setting));

	variant = ProjectSettings::get_singleton()->get_setting(custom_setting);
	CHECK_EQ(variant.get_type(), Variant::BOOL);

	bool value = variant;
	CHECK_EQ(true, value);

	CHECK(ProjectSettings::get_singleton()->has_setting(custom_setting));
	ProjectSettings::get_singleton()->clear(custom_setting);
	CHECK_FALSE(ProjectSettings::get_singleton()->has_setting(custom_setting));
}

TEST_CASE("[ProjectSettings] localize_path") {
	String old_resource_path = TestProjectSettingsInternalsAccessor::resource_path();
	TestProjectSettingsInternalsAccessor::resource_path() = DirAccess::create(DirAccess::ACCESS_FILESYSTEM)->get_current_dir();
	String root_path = ProjectSettings::get_singleton()->get_resource_path();
#ifdef WINDOWS_ENABLED
	String root_path_win = ProjectSettings::get_singleton()->get_resource_path().replace("/", "\\");
#endif

	CHECK_EQ(ProjectSettings::get_singleton()->localize_path("filename"), "res://filename");
	CHECK_EQ(ProjectSettings::get_singleton()->localize_path("path/filename"), "res://path/filename");
	CHECK_EQ(ProjectSettings::get_singleton()->localize_path("path/something/../filename"), "res://path/filename");
	CHECK_EQ(ProjectSettings::get_singleton()->localize_path("path/./filename"), "res://path/filename");
#ifdef WINDOWS_ENABLED
	CHECK_EQ(ProjectSettings::get_singleton()->localize_path("path\\filename"), "res://path/filename");
	CHECK_EQ(ProjectSettings::get_singleton()->localize_path("path\\something\\..\\filename"), "res://path/filename");
	CHECK_EQ(ProjectSettings::get_singleton()->localize_path("path\\.\\filename"), "res://path/filename");
#endif

	CHECK_EQ(ProjectSettings::get_singleton()->localize_path("../filename"), "../filename");
	CHECK_EQ(ProjectSettings::get_singleton()->localize_path("../path/filename"), "../path/filename");
	CHECK_EQ(ProjectSettings::get_singleton()->localize_path("..\\path\\filename"), "../path/filename");

	CHECK_EQ(ProjectSettings::get_singleton()->localize_path("/testroot/filename"), "/testroot/filename");
	CHECK_EQ(ProjectSettings::get_singleton()->localize_path("/testroot/path/filename"), "/testroot/path/filename");
	CHECK_EQ(ProjectSettings::get_singleton()->localize_path("/testroot/path/something/../filename"), "/testroot/path/filename");
	CHECK_EQ(ProjectSettings::get_singleton()->localize_path("/testroot/path/./filename"), "/testroot/path/filename");
#ifdef WINDOWS_ENABLED
	CHECK_EQ(ProjectSettings::get_singleton()->localize_path("C:/testroot/filename"), "C:/testroot/filename");
	CHECK_EQ(ProjectSettings::get_singleton()->localize_path("C:/testroot/path/filename"), "C:/testroot/path/filename");
	CHECK_EQ(ProjectSettings::get_singleton()->localize_path("C:/testroot/path/something/../filename"), "C:/testroot/path/filename");
	CHECK_EQ(ProjectSettings::get_singleton()->localize_path("C:/testroot/path/./filename"), "C:/testroot/path/filename");
	CHECK_EQ(ProjectSettings::get_singleton()->localize_path("C:\\testroot\\filename"), "C:/testroot/filename");
	CHECK_EQ(ProjectSettings::get_singleton()->localize_path("C:\\testroot\\path\\filename"), "C:/testroot/path/filename");
	CHECK_EQ(ProjectSettings::get_singleton()->localize_path("C:\\testroot\\path\\something\\..\\filename"), "C:/testroot/path/filename");
	CHECK_EQ(ProjectSettings::get_singleton()->localize_path("C:\\testroot\\path\\.\\filename"), "C:/testroot/path/filename");
#endif

	CHECK_EQ(ProjectSettings::get_singleton()->localize_path(root_path + "/filename"), "res://filename");
	CHECK_EQ(ProjectSettings::get_singleton()->localize_path(root_path + "/path/filename"), "res://path/filename");
	CHECK_EQ(ProjectSettings::get_singleton()->localize_path(root_path + "/path/something/../filename"), "res://path/filename");
	CHECK_EQ(ProjectSettings::get_singleton()->localize_path(root_path + "/path/./filename"), "res://path/filename");
#ifdef WINDOWS_ENABLED
	CHECK_EQ(ProjectSettings::get_singleton()->localize_path(root_path_win + "\\filename"), "res://filename");
	CHECK_EQ(ProjectSettings::get_singleton()->localize_path(root_path_win + "\\path\\filename"), "res://path/filename");
	CHECK_EQ(ProjectSettings::get_singleton()->localize_path(root_path_win + "\\path\\something\\..\\filename"), "res://path/filename");
	CHECK_EQ(ProjectSettings::get_singleton()->localize_path(root_path_win + "\\path\\.\\filename"), "res://path/filename");
#endif

	TestProjectSettingsInternalsAccessor::resource_path() = old_resource_path;
}

TEST_CASE("[ProjectSettings] save_custom accepts blazium text format") {
	const String temp_dir = TestUtils::get_temp_path("project_settings_save_blazium");
	DirAccess::make_dir_recursive_absolute(temp_dir);
	const String path = temp_dir.path_join(ProjectSettings::PROJECT_FILE_BLAZIUM);
	DirAccess::remove_absolute(path);
	const Error err = ProjectSettings::get_singleton()->save_custom(path, ProjectSettings::CustomMap(), Vector<String>(), false);
	CHECK(err == OK);
	CHECK(FileAccess::exists(path));
	DirAccess::remove_absolute(path);
}

TEST_CASE("[ProjectSettings] is_project_settings_file") {
	CHECK(ProjectSettings::is_project_settings_file("project.blazium"));
	CHECK(ProjectSettings::is_project_settings_file("project.godot"));
	CHECK(ProjectSettings::is_project_settings_file("res://project.blazium"));
	CHECK(ProjectSettings::is_project_settings_file("C:/games/my_game/project.godot"));
	CHECK_FALSE(ProjectSettings::is_project_settings_file("project.binary"));
	CHECK_FALSE(ProjectSettings::is_project_settings_file("project.cfg"));
	CHECK_FALSE(ProjectSettings::is_project_settings_file("my_project.godot"));
	CHECK_FALSE(ProjectSettings::is_project_settings_file(""));
}

TEST_CASE("[ProjectSettings] get_project_settings_file_name prefers blazium") {
	const String temp_dir = TestUtils::get_temp_path("project_settings_dual_name");
	DirAccess::make_dir_recursive_absolute(temp_dir);

	const String blazium_path = temp_dir.path_join(ProjectSettings::PROJECT_FILE_BLAZIUM);
	const String godot_path = temp_dir.path_join(ProjectSettings::PROJECT_FILE_GODOT);

	// Clean up from any previous run.
	DirAccess::remove_absolute(blazium_path);
	DirAccess::remove_absolute(godot_path);

	CHECK(ProjectSettings::get_project_settings_file_name(temp_dir, false).is_empty());
	CHECK_FALSE(ProjectSettings::project_settings_exists(temp_dir));

	{
		Ref<FileAccess> f = FileAccess::open(godot_path, FileAccess::WRITE);
		REQUIRE(f.is_valid());
		f->store_string("; godot\n");
	}
	CHECK_EQ(ProjectSettings::get_project_settings_file_name(temp_dir, false), String(ProjectSettings::PROJECT_FILE_GODOT));
	CHECK(ProjectSettings::project_settings_exists(temp_dir));

	{
		Ref<FileAccess> f = FileAccess::open(blazium_path, FileAccess::WRITE);
		REQUIRE(f.is_valid());
		f->store_string("; blazium\n");
	}
	CHECK_EQ(ProjectSettings::get_project_settings_file_name(temp_dir, false), String(ProjectSettings::PROJECT_FILE_BLAZIUM));

	DirAccess::remove_absolute(blazium_path);
	CHECK_EQ(ProjectSettings::get_project_settings_file_name(temp_dir, false), String(ProjectSettings::PROJECT_FILE_GODOT));

	DirAccess::remove_absolute(godot_path);
	DirAccess::remove_absolute(temp_dir);
}

TEST_CASE("[ProjectSettings] Convert project.godot to project.blazium with backup and .gitignore") {
	const String temp_dir = TestUtils::get_temp_path("project_settings_convert_test");
	DirAccess::make_dir_recursive_absolute(temp_dir);

	const String blazium_path = temp_dir.path_join(ProjectSettings::PROJECT_FILE_BLAZIUM);
	const String godot_path = temp_dir.path_join(ProjectSettings::PROJECT_FILE_GODOT);
	const String backup_path = temp_dir.path_join(String(ProjectSettings::PROJECT_FILE_GODOT) + ".bak");
	const String gitignore_path = temp_dir.path_join(".gitignore");

	DirAccess::remove_absolute(blazium_path);
	DirAccess::remove_absolute(godot_path);
	DirAccess::remove_absolute(backup_path);
	DirAccess::remove_absolute(gitignore_path);

	{
		Ref<FileAccess> f = FileAccess::open(godot_path, FileAccess::WRITE);
		REQUIRE(f.is_valid());
		f->store_string("config_version=5\n[application]\nconfig/name=\"Demo\"\n");
	}
	{
		Ref<FileAccess> f = FileAccess::open(gitignore_path, FileAccess::WRITE);
		REQUIRE(f.is_valid());
		f->store_string(".godot/\n");
	}

	CHECK_EQ(ProjectSettings::convert_godot_project_to_blazium_in_dir(temp_dir, true), OK);
	CHECK(FileAccess::exists(blazium_path));
	CHECK_FALSE(FileAccess::exists(godot_path));
	CHECK(FileAccess::exists(backup_path));
	CHECK_EQ(ProjectSettings::get_project_settings_file_name(temp_dir, false), String(ProjectSettings::PROJECT_FILE_BLAZIUM));
	CHECK(FileAccess::get_file_as_string(gitignore_path).contains(".blazium/"));

	DirAccess::remove_absolute(blazium_path);
	DirAccess::remove_absolute(backup_path);
	DirAccess::remove_absolute(gitignore_path);
	DirAccess::remove_absolute(temp_dir);
}

} // namespace TestProjectSettings
