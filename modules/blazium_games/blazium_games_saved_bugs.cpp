/**************************************************************************/
/*  blazium_games_saved_bugs.cpp                                          */
/**************************************************************************/
/*                         This file is part of:                          */
/*                            BLAZIUM ENGINE                              */
/*                          https://blazium.app                           */
/**************************************************************************/
/* Copyright (c) 2024-present Blazium Engine contributors.                */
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

#include "blazium_games_saved_bugs.h"

#include "core/crypto/crypto_core.h"
#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "core/io/json.h"
#include "core/os/os.h"

// A picture of 2 MiB, 512 KiB of log and the message, as JSON.
static constexpr uint64_t FILE_BYTES = 8 * 1024 * 1024;

String BlaziumGamesSavedBugs::test_folder;
int64_t BlaziumGamesSavedBugs::test_later = 0;
bool BlaziumGamesSavedBugs::library_clear_due = false;

void BlaziumGamesSavedBugs::set_test_folder(const String &p_folder, int64_t p_later) {
	test_folder = p_folder;
	test_later = p_later;
	library_clear_due = false;
}

String BlaziumGamesSavedBugs::_folder() {
	return test_folder.is_empty() ? String("user://blazium_bug_reports") : test_folder;
}

// Beside the folder, because everything in it is deleted.
String BlaziumGamesSavedBugs::_library_clear_file() {
	return _folder() + ".delete";
}

void BlaziumGamesSavedBugs::set_library_clear_due(bool p_due) {
	library_clear_due = p_due;
	const String path = _library_clear_file();
	if (p_due) {
		// The empty file is the whole message.
		if (FileAccess::open(path, FileAccess::WRITE).is_null()) {
			WARN_PRINT("Bug reports of the Blazium Games library are deleted at its next start only if that is before the game closes.");
		}
	} else if (FileAccess::exists(path)) {
		DirAccess::remove_absolute(path);
	}
}

bool BlaziumGamesSavedBugs::is_library_clear_due() {
	return library_clear_due || FileAccess::exists(_library_clear_file());
}

int64_t BlaziumGamesSavedBugs::_now() {
	return (int64_t)OS::get_singleton()->get_unix_time() + test_later;
}

bool BlaziumGamesSavedBugs::_is_key(const String &p_text) {
	if (p_text.length() != 32) {
		return false;
	}
	for (int i = 0; i < p_text.length(); i++) {
		if (!is_digit(p_text[i]) && (p_text[i] < 'a' || p_text[i] > 'f')) {
			return false;
		}
	}
	return true;
}

// The name of a file is the time of the report and its key.
String BlaziumGamesSavedBugs::_file(const String &p_key) {
	if (_is_key(p_key) && DirAccess::dir_exists_absolute(_folder())) {
		for (const String &name : DirAccess::get_files_at(_folder())) {
			if (name.ends_with("-" + p_key + ".json")) {
				return _folder().path_join(name);
			}
		}
	}
	return String();
}

PackedStringArray BlaziumGamesSavedBugs::keys() {
	PackedStringArray out;
	if (!DirAccess::dir_exists_absolute(_folder())) {
		return out;
	}
	PackedStringArray names = DirAccess::get_files_at(_folder());
	names.sort();
	for (const String &name : names) {
		const String time = name.get_slicec('-', 0);
		const String key = name.trim_prefix(time + "-").trim_suffix(".json");
		// A clock that was set back must not keep a report longer.
		const int64_t age = _now() - time.to_int();
		if (name != time + "-" + key + ".json" || !time.is_valid_int() || !_is_key(key) || age > SECONDS || age < -SECONDS) {
			DirAccess::remove_absolute(_folder().path_join(name));
			continue;
		}
		out.push_back(key);
	}
	return out;
}

bool BlaziumGamesSavedBugs::read(const String &p_key, BlaziumGamesBug &r_bug) {
	const String path = _file(p_key);
	if (path.is_empty()) {
		return false;
	}
	Ref<FileAccess> file = FileAccess::open(path, FileAccess::READ);
	if (file.is_null() || file->get_length() > FILE_BYTES) {
		return false;
	}
	const Variant parsed = JSON::parse_string(file->get_as_text());
	if (parsed.get_type() != Variant::DICTIONARY) {
		return false;
	}
	const Dictionary row = parsed;
	const Variant fields = row.get("fields", Variant());
	if (fields.get_type() != Variant::DICTIONARY) {
		return false;
	}
	r_bug = BlaziumGamesBug();
	r_bug.key = p_key;
	r_bug.game = row.get("game", String());
	r_bug.build = row.get("build", String());
	r_bug.owner = row.get("owner", String());
	r_bug.fields = fields;
	const CharString picture = String(row.get("screenshot", String())).ascii();
	if (picture.length() > 0) {
		size_t size = 0;
		r_bug.picture.resize(picture.length());
		if (CryptoCore::b64_decode(r_bug.picture.ptrw(), r_bug.picture.size(), &size, (const uint8_t *)picture.get_data(), picture.length()) != OK) {
			size = 0;
		}
		r_bug.picture.resize(size);
		r_bug.picture_type = row.get("screenshot_type", "png");
	}
	return true;
}

String BlaziumGamesSavedBugs::save(const BlaziumGamesBug &p_bug, String &r_code) {
	r_code = "not_saved";
	const PackedStringArray waiting = keys();
	if (!waiting.has(p_bug.key) && waiting.size() >= MOST) {
		r_code = "too_many_saved";
		return vformat("%d reports already wait on this device", MOST);
	}
	Dictionary row;
	row["game"] = p_bug.game;
	row["build"] = p_bug.build;
	row["owner"] = p_bug.owner;
	row["fields"] = p_bug.fields;
	if (!p_bug.picture.is_empty()) {
		row["screenshot"] = CryptoCore::b64_encode_str(p_bug.picture.ptr(), p_bug.picture.size());
		row["screenshot_type"] = p_bug.picture_type;
	}
	// The fields keep their order, so the report goes out as it was written.
	const PackedByteArray text = JSON::stringify(row, "", false).to_utf8_buffer();
	if ((uint64_t)text.size() > FILE_BYTES) {
		return "the report is too large to be kept";
	}
	const String failed = "the report could not be written";
	if (!_is_key(p_bug.key) || DirAccess::make_dir_recursive_absolute(_folder()) != OK) {
		return failed;
	}
	// Written again, a report keeps its first time.
	const String old = _file(p_bug.key);
	const String path = old.is_empty() ? _folder().path_join(itos(_now()) + "-" + p_bug.key + ".json") : old;
	const String part = path + ".tmp";
	{
		Ref<FileAccess> file = FileAccess::open(part, FileAccess::WRITE);
		if (file.is_null()) {
			return failed;
		}
		// Nobody else on this computer reads it. Windows has no such rights.
		FileAccess::set_unix_permissions(part, 0600);
		file->store_buffer(text.ptr(), text.size());
	}
	// On a full disk the file is shorter.
	Ref<FileAccess> written = FileAccess::open(part, FileAccess::READ);
	const bool stored = written.is_valid() && written->get_length() == (uint64_t)text.size();
	written.unref();
	if (!stored || DirAccess::rename_absolute(part, path) != OK) {
		DirAccess::remove_absolute(part);
		return failed;
	}
	r_code = String();
	return String();
}

void BlaziumGamesSavedBugs::remove(const String &p_key) {
	const String path = _file(p_key);
	if (!path.is_empty()) {
		DirAccess::remove_absolute(path);
	}
}

void BlaziumGamesSavedBugs::clear() {
	if (!DirAccess::dir_exists_absolute(_folder())) {
		return;
	}
	for (const String &name : DirAccess::get_files_at(_folder())) {
		DirAccess::remove_absolute(_folder().path_join(name));
	}
	DirAccess::remove_absolute(_folder());
}
