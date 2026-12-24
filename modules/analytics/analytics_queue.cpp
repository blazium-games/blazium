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
#include "core/os/time.h"

String AnalyticsQueue::events_path(const String &p_dir) {
	return p_dir.path_join("events.jsonl");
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
	if (file->get_position() + bytes > uint64_t(p_max_bytes)) {
		file->close();
		TypedArray<Dictionary> events = load(p_dir);
		events.push_back(p_event);
		return replace(p_dir, events, p_max_bytes);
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
	const int64_t now = Time::get_singleton()->get_unix_time_from_system();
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
	const String path = events_path(p_dir);
	Ref<FileAccess> file = FileAccess::open(path + ".new", FileAccess::WRITE);
	if (file.is_null()) {
		return ERR_CANT_CREATE;
	}
	const int64_t now = Time::get_singleton()->get_unix_time_from_system();
	int bytes = 0;
	Vector<String> lines;
	for (int i = p_events.size() - 1; i >= 0; i--) {
		if (_expired(p_events[i], now)) {
			continue;
		}
		const String line = JSON::stringify(p_events[i], "", false);
		bytes += line.utf8().length() + 1;
		if (bytes > p_max_bytes) {
			break;
		}
		lines.push_back(line);
	}
	for (int i = lines.size() - 1; i >= 0; i--) {
		file->store_line(lines[i]);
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
	const int64_t now = Time::get_singleton()->get_unix_time_from_system();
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
