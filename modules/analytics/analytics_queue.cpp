/**************************************************************************/
/*  analytics_queue.cpp                                                   */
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

#include "analytics_queue.h"

#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "core/io/json.h"
#include "core/os/os.h"
#include "core/os/time.h"

// Queue eviction priority per the unified SDK event specification:
// Tier 1 (drop first): custom track() events and ui_action.
// Tier 2 (drop second): built-in gameplay, economy, ad, and error events.
// Tier 3 (preserve longest): session lifecycle, launch health, and purchases.
int AnalyticsQueue::eviction_tier(const String &p_event) {
	if (p_event == "session_start" || p_event == "boot_ok" || p_event == "first_input" ||
			p_event == "session_end" || p_event == "quit" || p_event == "crash" || p_event == "purchase") {
		return 3;
	}
	if (p_event == "level_start" || p_event == "level_complete" || p_event == "level_fail" ||
			p_event == "currency_earned" || p_event == "currency_spent" ||
			p_event == "item_acquired" || p_event == "item_used" ||
			p_event == "match_start" || p_event == "match_end" ||
			p_event == "tutorial_step" || p_event == "ad_event" || p_event == "error_event") {
		return 2;
	}
	return 1;
}

String AnalyticsQueue::events_path(const String &p_dir) {
	return p_dir.path_join("events.jsonl");
}

int64_t AnalyticsQueue::expiry_time(int64_t p_start_unix, uint64_t p_running_msec, int64_t p_now_unix) {
	return MIN(p_now_unix, p_start_unix + int64_t(p_running_msec / 1000));
}

static int64_t _expiry_now() {
	const int64_t now = Time::get_singleton()->get_unix_time_from_system();
	const uint64_t ticks = OS::get_singleton()->get_ticks_msec();
	static const int64_t start_unix = now - int64_t(ticks / 1000);
	return AnalyticsQueue::expiry_time(start_unix, ticks, now);
}

static bool _expired(const Dictionary &p_event, int64_t p_now) {
	int64_t when = p_event.get("client_time", 0);
	if (!when && p_event.has("timestamp")) {
		when = Time::get_singleton()->get_unix_time_from_datetime_string(p_event["timestamp"]);
	}
	return when > 0 && when < p_now - 7 * 86400;
}

Error AnalyticsQueue::append(const String &p_dir, const Dictionary &p_event, int p_max_bytes) {
	if (p_dir.is_empty()) {
		return ERR_INVALID_PARAMETER;
	}
	Error err = DirAccess::make_dir_recursive_absolute(p_dir);
	if (err != OK && err != ERR_ALREADY_EXISTS) {
		return err;
	}
	const int cap = p_max_bytes > 0 ? p_max_bytes : MAX_BYTES;
	const String path = events_path(p_dir);
	const String line = JSON::stringify(p_event, "", false);
	const int bytes = line.utf8().length() + 1;
	if (bytes > MAX_BATCH_BYTES) {
		return ERR_PARAMETER_RANGE_ERROR;
	}
	Ref<FileAccess> file = FileAccess::open(path, FileAccess::exists(path) ? FileAccess::READ_WRITE : FileAccess::WRITE, &err);
	if (file.is_null()) {
		return err != OK ? err : ERR_CANT_CREATE;
	}
	file->seek_end();
	if (file->get_position() + bytes > uint64_t(cap)) {
		file->close();
		TypedArray<Dictionary> events = load(p_dir);
		events.push_back(p_event);
		return replace(p_dir, events, cap);
	}
	file->store_line(line);
	file->flush();
	return file->get_error();
}

TypedArray<Dictionary> AnalyticsQueue::load(const String &p_dir, int p_limit) {
	TypedArray<Dictionary> out;
	const String path = events_path(p_dir);
	if (!FileAccess::exists(path)) {
		return out;
	}
	Ref<FileAccess> file = FileAccess::open(path, FileAccess::READ);
	if (file.is_null()) {
		return out;
	}
	// A queue left by an older build may be unbounded. Read only its tail.
	if (file->get_length() > MAX_BYTES) {
		file->seek(file->get_length() - MAX_BYTES - 1);
		(void)file->get_line();
	}
	const int64_t now = _expiry_now();
	Ref<JSON> json;
	json.instantiate();
	while (!file->eof_reached() && (p_limit <= 0 || out.size() < p_limit)) {
		const String line = file->get_line();
		if (!line.is_empty() && json->parse(line) == OK && json->get_data().get_type() == Variant::DICTIONARY) {
			const Dictionary row = json->get_data();
			if (!_expired(row, now)) {
				out.push_back(row);
			}
		}
	}
	return out;
}

int AnalyticsQueue::size(const String &p_dir) {
	return load(p_dir).size();
}

Error AnalyticsQueue::clear(const String &p_dir) {
	const String path = events_path(p_dir);
	// A rewrite that was cut off leaves its copy behind.
	if (FileAccess::exists(path + ".new")) {
		DirAccess::remove_absolute(path + ".new");
	}
	if (!FileAccess::exists(path)) {
		return OK;
	}
	return DirAccess::remove_absolute(path);
}

static Error _commit_queue(Ref<FileAccess> p_file, const String &p_path) {
	p_file->flush();
	const Error status = p_file->get_error();
	p_file->close();
	if (status != OK || DirAccess::rename_absolute(p_path + ".new", p_path) != OK) {
		DirAccess::remove_absolute(p_path + ".new");
		return ERR_FILE_CANT_WRITE;
	}
	return OK;
}

Error AnalyticsQueue::replace(const String &p_dir, const TypedArray<Dictionary> &p_events, int p_max_bytes) {
	if (p_events.is_empty()) {
		return clear(p_dir);
	}
	const int cap = p_max_bytes > 0 ? p_max_bytes : MAX_BYTES;
	const int64_t now = _expiry_now();

	struct RowInfo {
		String line;
		int bytes = 0;
		int tier = 1;
		bool kept = true;
	};
	Vector<RowInfo> rows;
	int total_bytes = 0;
	for (int i = 0; i < p_events.size(); i++) {
		const Dictionary ev = p_events[i];
		if (_expired(ev, now)) {
			continue;
		}
		RowInfo info;
		info.line = JSON::stringify(ev, "", false);
		info.bytes = info.line.utf8().length() + 1;
		info.tier = eviction_tier(String(ev.get("event", String())));
		total_bytes += info.bytes;
		rows.push_back(info);
	}
	if (rows.is_empty()) {
		return clear(p_dir);
	}
	// Evict oldest-first from lower priority tiers before touching higher tiers.
	for (int tier = 1; tier <= 3 && total_bytes > cap; tier++) {
		for (int i = 0; i < rows.size() && total_bytes > cap; i++) {
			if (rows[i].kept && rows[i].tier == tier) {
				rows.write[i].kept = false;
				total_bytes -= rows[i].bytes;
			}
		}
	}
	const String path = events_path(p_dir);
	Ref<FileAccess> file = FileAccess::open(path + ".new", FileAccess::WRITE);
	if (file.is_null()) {
		return ERR_CANT_CREATE;
	}
	int written = 0;
	for (int i = 0; i < rows.size(); i++) {
		if (rows[i].kept) {
			file->store_line(rows[i].line);
			written++;
		}
	}
	if (written == 0) {
		file->close();
		DirAccess::remove_absolute(path + ".new");
		return clear(p_dir);
	}
	return _commit_queue(file, path);
}

// Match the IDs at the head of the current file. A capacity eviction can
// remove older rows during a send. Never delete a row by its old offset.
Error AnalyticsQueue::acknowledge(const String &p_dir, const Dictionary &p_ids) {
	const String path = events_path(p_dir);
	if (p_ids.is_empty() || !FileAccess::exists(path)) {
		return OK;
	}
	Ref<FileAccess> src = FileAccess::open(path, FileAccess::READ);
	Ref<FileAccess> dst = FileAccess::open(path + ".new", FileAccess::WRITE);
	if (src.is_null() || dst.is_null()) {
		return ERR_CANT_OPEN;
	}
	const int64_t now = _expiry_now();
	Ref<JSON> json;
	json.instantiate();
	while (src->get_position() < src->get_length()) {
		const uint64_t start = src->get_position();
		const String line = src->get_line();
		if (json->parse(line) != OK || json->get_data().get_type() != Variant::DICTIONARY) {
			continue;
		}
		const Dictionary event = json->get_data();
		if (!_expired(event, now) && !p_ids.has(event.get("event_id", String()))) {
			src->seek(start);
			break;
		}
	}
	const uint64_t remaining = src->get_length() - src->get_position();
	if (remaining > MAX_BYTES) {
		return ERR_FILE_CORRUPT;
	}
	if (remaining != 0) {
		Vector<uint8_t> tail;
		tail.resize(remaining);
		if (src->get_buffer(tail.ptrw(), remaining) != remaining) {
			return ERR_FILE_CANT_READ;
		}
		dst->store_buffer(tail.ptr(), remaining);
	}
	src->close();
	return _commit_queue(dst, path);
}
