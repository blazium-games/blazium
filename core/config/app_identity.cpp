/**************************************************************************/
/*  app_identity.cpp                                                      */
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

#include "app_identity.h"

#include "core/config/project_settings.h"
#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "core/os/os.h"
#include "core/templates/list.h"
#include "core/version.h"

String AppIdentity::cmdline_flag_value(const String &p_flag) {
	if (!OS::get_singleton() || p_flag.is_empty()) {
		return String();
	}
	const String flag = p_flag.begins_with("--") ? p_flag : String("--") + p_flag;
	const String equals = flag + "=";
	const List<String> &args = OS::get_singleton()->get_cmdline_args();
	for (const List<String>::Element *E = args.front(); E; E = E->next()) {
		const String &arg = E->get();
		if (arg == flag && E->next()) {
			return E->next()->get();
		}
		if (arg.begins_with(equals)) {
			return arg.substr(equals.length());
		}
	}
	const List<String> &user_args = OS::get_singleton()->get_cmdline_user_args();
	for (const List<String>::Element *E = user_args.front(); E; E = E->next()) {
		const String &arg = E->get();
		if (arg == flag && E->next()) {
			return E->next()->get();
		}
		if (arg.begins_with(equals)) {
			return arg.substr(equals.length());
		}
	}
	return String();
}

String AppIdentity::cmdline_equals_value(const String &p_prefix) {
	if (!OS::get_singleton() || p_prefix.is_empty()) {
		return String();
	}
	const List<String> &args = OS::get_singleton()->get_cmdline_args();
	for (const List<String>::Element *E = args.front(); E; E = E->next()) {
		if (E->get().begins_with(p_prefix)) {
			return E->get().substr(p_prefix.length());
		}
	}
	return String();
}

String AppIdentity::env_first(const Vector<String> &p_names) {
	if (!OS::get_singleton()) {
		return String();
	}
	for (int i = 0; i < p_names.size(); i++) {
		if (OS::get_singleton()->has_environment(p_names[i])) {
			const String v = OS::get_singleton()->get_environment(p_names[i]).strip_edges();
			if (!v.is_empty()) {
				return v;
			}
		}
	}
	return String();
}

String AppIdentity::project_first(const Vector<String> &p_keys) {
	if (!ProjectSettings::get_singleton()) {
		return String();
	}
	for (int i = 0; i < p_keys.size(); i++) {
		if (!ProjectSettings::get_singleton()->has_setting(p_keys[i])) {
			continue;
		}
		const String v = String(ProjectSettings::get_singleton()->get_setting_with_override(p_keys[i])).strip_edges();
		if (!v.is_empty()) {
			return v;
		}
	}
	return String();
}

String AppIdentity::resolve_app_id(const String &p_baked, const String &p_fallback) {
	if (!p_baked.strip_edges().is_empty()) {
		return p_baked.strip_edges();
	}
	Vector<String> analytics_keys;
	analytics_keys.push_back("application/analytics/app_id");
	const String analytics_id = project_first(analytics_keys);

	Vector<String> crash_keys;
	crash_keys.push_back("application/crash_reporter/app_id");
	const String crash_id = project_first(crash_keys);

	if (!analytics_id.is_empty() && !crash_id.is_empty() && analytics_id != crash_id) {
		WARN_PRINT_ONCE(vformat("AppIdentity: application/analytics/app_id ('%s') and application/crash_reporter/app_id ('%s') differ; using application/analytics/app_id. Set both to the same game ID or leave one empty.", analytics_id, crash_id));
	}
	if (!analytics_id.is_empty()) {
		return analytics_id;
	}
	if (!crash_id.is_empty()) {
		return crash_id;
	}
	return p_fallback;
}

String AppIdentity::resolve_build_id(const String &p_baked, const String &p_fallback) {
	if (!p_baked.strip_edges().is_empty()) {
		return p_baked.strip_edges();
	}
	Vector<String> analytics_keys;
	analytics_keys.push_back("application/analytics/build_id");
	const String analytics_id = project_first(analytics_keys);

	Vector<String> crash_keys;
	crash_keys.push_back("application/crash_reporter/build_id");
	const String crash_id = project_first(crash_keys);

	if (!analytics_id.is_empty() && !crash_id.is_empty() && analytics_id != crash_id) {
		WARN_PRINT_ONCE(vformat("AppIdentity: application/analytics/build_id ('%s') and application/crash_reporter/build_id ('%s') differ; using application/analytics/build_id. Set both to the same build ID or leave one empty.", analytics_id, crash_id));
	}
	if (!analytics_id.is_empty()) {
		return analytics_id;
	}
	if (!crash_id.is_empty()) {
		return crash_id;
	}
	return p_fallback;
}

String AppIdentity::resolve_endpoint(const String &p_baked, const String &p_project_key, const String &p_fallback) {
	if (!p_baked.strip_edges().is_empty()) {
		return p_baked.strip_edges();
	}
	if (!p_project_key.is_empty()) {
		Vector<String> keys;
		keys.push_back(p_project_key);
		const String project = project_first(keys);
		if (!project.is_empty()) {
			return project;
		}
	}
	return p_fallback;
}

String AppIdentity::editor_fallback_app_id() {
	return String("custom_blazium_engine");
}

String AppIdentity::editor_fallback_build_id() {
	return String(GODOT_VERSION_HASH);
}

String AppIdentity::own_games_file() {
	return OS::get_singleton() ? OS::get_singleton()->get_data_path().path_join("Blazium").path_join("own_games.txt") : String();
}

static PackedStringArray _own_games() {
	PackedStringArray out;
	const String path = AppIdentity::own_games_file();
	if (path.is_empty() || !FileAccess::exists(path)) {
		return out;
	}
	Ref<FileAccess> file = FileAccess::open(path, FileAccess::READ);
	while (file.is_valid() && !file->eof_reached()) {
		const String line = file->get_line().strip_edges();
		if (!line.is_empty() && !out.has(line)) {
			out.push_back(line);
		}
	}
	return out;
}

bool AppIdentity::is_own_computer(const String &p_app_id) {
	return !p_app_id.is_empty() && _own_games().has(p_app_id);
}

Error AppIdentity::set_own_computer(const String &p_app_id, bool p_own) {
	const String path = own_games_file();
	if (path.is_empty() || p_app_id.is_empty() || p_app_id.contains_char('\n')) {
		return ERR_INVALID_PARAMETER;
	}
	PackedStringArray games = _own_games();
	if (games.has(p_app_id) == p_own) {
		return OK;
	}
	if (p_own) {
		games.push_back(p_app_id);
	} else {
		games.erase(p_app_id);
	}
	Ref<DirAccess> dir = DirAccess::create(DirAccess::ACCESS_FILESYSTEM);
	ERR_FAIL_COND_V(dir.is_null(), ERR_UNAVAILABLE);
	const Error err = dir->make_dir_recursive(path.get_base_dir());
	if (err != OK) {
		return err;
	}
	Ref<FileAccess> file = FileAccess::open(path, FileAccess::WRITE);
	if (file.is_null()) {
		return FileAccess::get_open_error();
	}
	for (const String &game : games) {
		file->store_line(game);
	}
	return OK;
}
