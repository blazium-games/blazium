/**************************************************************************/
/*  unclean_exit.cpp                                                      */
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

#include "unclean_exit.h"

#include "crash_reporter_util.h"

#include "core/io/dir_access.h"
#include "core/io/json.h"

String UncleanExit::errors_endpoint(const String &p_crash_endpoint) {
	const String address = p_crash_endpoint.strip_edges();
	return address.ends_with("/public/crashes") ? address.trim_suffix("crashes") + "errors" : String();
}

String UncleanExit::run_path(const String &p_dir, const String &p_id) {
	return p_dir.path_join(p_id + ".json");
}

Error UncleanExit::save_run(const String &p_dir, const String &p_id, const Dictionary &p_run, const String &p_scene, int64_t p_now) {
	Ref<DirAccess> da = DirAccess::create(DirAccess::ACCESS_FILESYSTEM);
	if (da.is_valid()) {
		da->make_dir_recursive(p_dir);
	}
	Dictionary run = p_run.duplicate();
	// A path outside the project can hold the name of a player.
	run["scene"] = p_scene.begins_with("res://") ? p_scene.left(128) : String();
	run["seen"] = p_now;
	return CrashReporterUtil::write_text_file(run_path(p_dir, p_id), JSON::stringify(run, "", false));
}

void UncleanExit::remove_run(const String &p_dir, const String &p_id) {
	const String path = run_path(p_dir, p_id);
	if (FileAccess::exists(path)) {
		DirAccess::remove_absolute(path);
	}
}

void UncleanExit::forget_all(const String &p_dir) {
	if (!DirAccess::dir_exists_absolute(p_dir)) {
		return;
	}
	for (const String &name : DirAccess::get_files_at(p_dir)) {
		DirAccess::remove_absolute(p_dir.path_join(name));
	}
	DirAccess::remove_absolute(p_dir);
}

bool UncleanExit::find_gone(const String &p_dir, const String &p_own_id, const String &p_app_id, int64_t p_now, uint64_t p_ticks_ms, Looks &r_looks, Report &r_report, bool &r_later) {
	r_later = false;
	const Looks before(r_looks);
	r_looks.clear(); // Only the files that are still there and old come back.
	if (!DirAccess::dir_exists_absolute(p_dir)) {
		return false;
	}
	bool found = false;
	for (const String &name : DirAccess::get_files_at(p_dir)) {
		const String id = name.get_basename();
		if (id == p_own_id) {
			continue;
		}
		const String path = p_dir.path_join(name);
		const Dictionary run = CrashReporterUtil::parse_metadata_json(CrashReporterUtil::read_text_file(path));
		const int64_t seen = int64_t(run.get("seen", 0));
		if (seen <= p_now && p_now - seen < GONE_SEC) {
			r_later = true;
			continue;
		}
		const Dictionary build = run.get("build", Dictionary());
		const String build_id = run.get("build_id", String());
		if (seen > p_now || p_now - seen >= MAX_AGE_SEC || name.get_extension() != "json" || id.length() != 32 || !id.is_valid_hex_number(false) ||
				p_app_id.is_empty() || String(run.get("app_id", String())) != p_app_id || build_id.is_empty() || build_id.contains_char('\r') || build_id.contains_char('\n') || build.is_empty()) {
			DirAccess::remove_absolute(path); // It can never be sent.
			continue;
		}
		const Look *first = before.getptr(id);
		const Look look = first && first->seen == seen ? *first : Look{ seen, p_ticks_ms };
		r_looks[id] = look;
		if (p_ticks_ms - look.at_ms < LOOK_AGAIN_MSEC) {
			r_later = true;
			continue;
		}
		if (found) {
			continue;
		}
		found = true;
		Dictionary entry;
		entry["type"] = "UNCLEAN_EXIT";
		entry["function"] = "(no clean exit)";
		entry["scene"] = run.get("scene", String());
		entry["count"] = 1;
		entry["first_in_run"] = true;
		entry["time"] = seen;
		Array errors;
		errors.push_back(entry);
		Dictionary batch = build.duplicate();
		batch["id"] = id;
		batch["errors"] = errors;
		r_report.id = id;
		r_report.app_id = p_app_id;
		r_report.build_id = build_id;
		r_report.body = JSON::stringify(batch, "", false).to_utf8_buffer();
	}
	return found;
}
