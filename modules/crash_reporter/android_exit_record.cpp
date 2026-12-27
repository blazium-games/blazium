/**************************************************************************/
/*  android_exit_record.cpp                                               */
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

#include "android_exit_record.h"

#include "crash_reporter_util.h"

#include "core/os/time.h"

namespace AndroidExitRecord {

namespace {

// ApplicationExitInfo.REASON_*
constexpr int REASON_LOW_MEMORY = 3;
constexpr int REASON_CRASH = 4;
constexpr int REASON_CRASH_NATIVE = 5;
constexpr int REASON_ANR = 6;

// RunningAppProcessInfo.IMPORTANCE_FOREGROUND. A higher number is less important.
constexpr int IMPORTANCE_FOREGROUND = 100;

constexpr int MAX_FRAMES = 128;

// Reads one level of a protocol buffer. It stops at the first thing that does
// not fit, so a damaged or cut record cannot be read past its end.
struct ProtoReader {
	const uint8_t *data = nullptr;
	int64_t size = 0;
	int64_t pos = 0;

	uint32_t field = 0;
	uint32_t wire = 0;
	uint64_t number = 0;
	ProtoReader message() const { return ProtoReader{ data + start, length }; }
	int64_t start = 0;
	int64_t length = 0;

	ProtoReader() {}
	ProtoReader(const uint8_t *p_data, int64_t p_size) :
			data(p_data), size(p_size) {}

	bool read_varint(uint64_t &r_value) {
		r_value = 0;
		for (int shift = 0; shift < 64; shift += 7) {
			if (pos >= size) {
				return false;
			}
			const uint8_t byte = data[pos++];
			r_value |= uint64_t(byte & 0x7f) << shift;
			if (!(byte & 0x80)) {
				return true;
			}
		}
		return false;
	}

	bool next() {
		uint64_t key = 0;
		if (pos >= size || !read_varint(key)) {
			return false;
		}
		field = uint32_t(key >> 3);
		wire = uint32_t(key & 7);
		switch (wire) {
			case 0:
				return read_varint(number);
			case 1:
			case 5: {
				const int64_t bytes = wire == 1 ? 8 : 4;
				if (size - pos < bytes) {
					return false;
				}
				pos += bytes;
				return true;
			}
			case 2: {
				uint64_t bytes = 0;
				if (!read_varint(bytes) || bytes > uint64_t(size - pos)) {
					return false;
				}
				start = pos;
				length = int64_t(bytes);
				pos += length;
				return true;
			}
			default:
				return false;
		}
	}

	bool is_number(uint32_t p_field) const { return field == p_field && wire == 0; }
	bool is_bytes(uint32_t p_field) const { return field == p_field && wire == 2; }

	// One line, so that a name cannot imitate another part of the text.
	String text(int p_max) const {
		if (length == 0) {
			return String();
		}
		return String::utf8((const char *)data + start, int(MIN(length, int64_t(p_max)))).replace("\n", " ").replace("\r", " ");
	}
};

// "/data/app/~~x/com.game-y/lib/arm64/libgodot_android.so" says where the
// game is installed. The name of the library is enough to find the fault.
String library_name(const String &p_path) {
	return p_path.get_slice("!", p_path.get_slice_count("!") - 1).get_file();
}

// The call that ends a game is often in one of these, for every kind of fault.
bool is_system_library(const String &p_file) {
	for (const char *name : { "libc.so", "libc++_shared.so", "libart.so", "linker", "linker64", "[vdso]" }) {
		if (p_file == name) {
			return true;
		}
	}
	return false;
}

// The first call that is not part of the system, without its address: that is different in every build.
String native_place(ProtoReader p_thread) {
	String first;
	int count = 0;
	while (p_thread.next()) {
		if (!p_thread.is_bytes(4) || count++ >= MAX_FRAMES) {
			continue;
		}
		String function;
		String file;
		ProtoReader frame = p_thread.message();
		while (frame.next()) {
			if (frame.is_bytes(4)) {
				function = frame.text(128);
			} else if (frame.is_bytes(6)) {
				file = library_name(frame.text(1024));
			}
		}
		const String place = function.is_empty() ? file : function + " (" + file + ")";
		if (!place.is_empty() && !is_system_library(file)) {
			return place;
		}
		if (first.is_empty()) {
			first = place;
		}
	}
	return first;
}

String native_frame(ProtoReader p_frame, int p_index) {
	uint64_t address = 0;
	uint64_t offset = 0;
	String function;
	String file;
	String build_id;
	while (p_frame.next()) {
		if (p_frame.is_number(1)) {
			address = p_frame.number;
		} else if (p_frame.is_bytes(4)) {
			function = p_frame.text(512);
		} else if (p_frame.is_number(5)) {
			offset = p_frame.number;
		} else if (p_frame.is_bytes(6)) {
			file = library_name(p_frame.text(1024));
		} else if (p_frame.is_bytes(8)) {
			build_id = p_frame.text(64);
		}
	}
	String line = vformat("  #%s pc %s  %s", itos(p_index).lpad(2, "0"), String::num_uint64(address, 16).lpad(16, "0"), file.is_empty() ? String("<unknown>") : file);
	if (!function.is_empty()) {
		line += " (" + function + "+" + String::num_uint64(offset) + ")";
	}
	if (!build_id.is_empty()) {
		line += " (BuildId: " + build_id + ")";
	}
	return line + "\n";
}

String native_thread(ProtoReader p_thread, bool p_crashed) {
	String name;
	String frames;
	int count = 0;
	while (p_thread.next()) {
		if (p_thread.is_bytes(2)) {
			name = p_thread.text(64);
		} else if (p_thread.is_bytes(4) && count < MAX_FRAMES) {
			frames += native_frame(p_thread.message(), count++);
		}
	}
	return vformat("Thread \"%s\"%s\n", name, p_crashed ? " (crashed)" : "") + frames + "\n";
}

// Whole parts only. The service keeps the end of a long log, so a trace that
// is too long has to be cut here, where the important part is known.
bool append_part(String &r_text, int &r_left, const String &p_part) {
	const int bytes = p_part.utf8().length();
	if (bytes <= r_left) {
		r_text += p_part;
		r_left -= bytes;
		return true;
	}
	// A very deep stack: keep the calls nearest to the fault.
	for (const String &line : p_part.split("\n")) {
		const int line_bytes = line.utf8().length() + 1;
		if (line_bytes > r_left) {
			break;
		}
		r_text += line + "\n";
		r_left -= line_bytes;
	}
	r_left = 0;
	return false;
}

} //namespace

Kind kind_from_reason(int p_reason, int p_importance) {
	switch (p_reason) {
		case REASON_CRASH:
			return KIND_JAVA_CRASH;
		case REASON_CRASH_NATIVE:
			return KIND_NATIVE_CRASH;
		case REASON_ANR:
			return KIND_FREEZE;
		case REASON_LOW_MEMORY:
			// Android closes games in the background all the time. That is no fault.
			return p_importance > 0 && p_importance <= IMPORTANCE_FOREGROUND ? KIND_LOW_MEMORY : KIND_NONE;
		default:
			return KIND_NONE;
	}
}

String report_kind(Kind p_kind) {
	switch (p_kind) {
		case KIND_NATIVE_CRASH:
		case KIND_JAVA_CRASH:
			return "crash";
		case KIND_FREEZE:
			return "hang";
		case KIND_LOW_MEMORY:
			// The service shows a kind that it does not know as a crash. Until it
			// knows "out_of_memory", such an end is not reported.
		case KIND_NONE:
			break;
	}
	return String();
}

bool has_trace(Kind p_kind) {
	return p_kind == KIND_NATIVE_CRASH || p_kind == KIND_FREEZE;
}

String reason_name(Kind p_kind) {
	switch (p_kind) {
		case KIND_NATIVE_CRASH:
			return "native_crash";
		case KIND_JAVA_CRASH:
			return "java_crash";
		case KIND_FREEZE:
			return "not_responding";
		case KIND_LOW_MEMORY:
			return "low_memory";
		case KIND_NONE:
			break;
	}
	return String();
}

String native_trace_to_text(const Vector<uint8_t> &p_trace, int p_max_bytes, String *r_title) {
	uint64_t crashed_thread = 0;
	String signal;
	String signal_name;
	Vector<ProtoReader> threads;
	Vector<uint64_t> thread_ids;

	ProtoReader root(p_trace.ptr(), p_trace.size());
	while (root.next()) {
		if (root.is_number(6)) {
			crashed_thread = root.number;
		} else if (root.is_bytes(10)) {
			String name;
			String code;
			ProtoReader reader = root.message();
			while (reader.next()) {
				if (reader.is_bytes(2)) {
					name = reader.text(32);
				} else if (reader.is_bytes(4)) {
					code = reader.text(32);
				}
			}
			signal_name = name;
			signal = code.is_empty() ? name : name + " (" + code + ")";
		} else if (root.is_bytes(16)) {
			uint64_t id = 0;
			ProtoReader thread;
			ProtoReader entry = root.message();
			while (entry.next()) {
				if (entry.is_number(1)) {
					id = entry.number;
				} else if (entry.is_bytes(2)) {
					thread = entry.message();
				}
			}
			if (thread.size > 0) {
				threads.push_back(thread);
				thread_ids.push_back(id);
			}
		}
	}
	if (signal.is_empty() && threads.is_empty()) {
		return String();
	}
	if (r_title) {
		*r_title = signal_name.is_empty() ? String("Native crash") : signal_name;
		for (int i = 0; i < threads.size(); i++) {
			if (thread_ids[i] == crashed_thread) {
				const String place = native_place(threads[i]);
				*r_title += place.is_empty() ? String() : " in " + place;
				break;
			}
		}
	}

	String text;
	int left = p_max_bytes;
	if (!append_part(text, left, "Native crash: " + (signal.is_empty() ? String("unknown signal") : signal) + "\n\n")) {
		return text;
	}
	for (const bool crashed : { true, false }) {
		for (int i = 0; i < threads.size(); i++) {
			if ((thread_ids[i] == crashed_thread) == crashed && !append_part(text, left, native_thread(threads[i], crashed))) {
				return text;
			}
		}
	}
	return text;
}

// The header of a thread is: "main" prio=5 tid=1 Native
// The calls are: at app.blazium.godot.Godot.x(Godot.kt:1), and
// native: #00 pc 0000  /data/app/x/lib/arm64/libgodot_android.so (name+1)
String freeze_trace_to_text(const String &p_trace, int p_max_bytes, String *r_title) {
	Vector<String> parts[3]; // The main thread, the render thread, the others.
	String current;
	int rank = 2;
	int frames = 0;
	String place;
	bool in_thread = false;
	const Vector<String> lines = p_trace.split("\n");
	for (int i = 0; i <= lines.size(); i++) {
		const String line = i < lines.size() ? lines[i].strip_edges() : String();
		if (line.is_empty() || line.begins_with("\"")) {
			if (in_thread && frames > 0) {
				parts[rank].push_back(current + "\n");
			}
			in_thread = false;
		}
		if (line.begins_with("\"")) {
			const int end = line.find("\"", 1);
			if (end < 0) {
				continue;
			}
			const String name = line.substr(1, end - 1).left(64);
			// The state is the last word: Native, Blocked, Runnable, Waiting.
			const String state = line.get_slice(" ", line.get_slice_count(" ") - 1);
			rank = name == "main" ? 0 : (name.begins_with("GLThread") || name.begins_with("VkThread") ? 1 : 2);
			current = vformat("Thread \"%s\"%s\n", name, state.is_valid_ascii_identifier() ? " " + state : String());
			frames = 0;
			in_thread = true;
			continue;
		}
		if (!in_thread || frames >= MAX_FRAMES) {
			continue;
		}
		if (line.begins_with("at ")) {
			current += "  " + line.left(512) + "\n";
			frames++;
			if (rank == 0 && place.is_empty()) {
				const String call = line.trim_prefix("at ").get_slice("(", 0).left(128);
				bool system = false;
				for (const char *prefix : { "java.", "android.", "com.android.", "dalvik.", "libcore.", "jdk.", "sun." }) {
					system = system || call.begins_with(prefix);
				}
				if (!system) {
					place = call;
				}
			}
		} else if (line.begins_with("native: #") || line.begins_with("#")) {
			String call = line.trim_prefix("native: ").left(1024);
			const int path = call.find("/");
			if (path >= 0) {
				int path_end = call.find(" (", path);
				if (path_end < 0) {
					path_end = call.length();
				}
				call = call.substr(0, path) + library_name(call.substr(path, path_end - path)) + call.substr(path_end);
			}
			current += "  " + call + "\n";
			frames++;
		} else if (line.begins_with("- waiting ") || line.begins_with("- locked ") || line.begins_with("- sleeping ")) {
			current += "  " + line.left(256) + "\n";
		}
	}

	if (r_title) {
		*r_title = place.is_empty() ? String("Not responding") : "Not responding in " + place;
	}
	String text;
	int left = p_max_bytes;
	for (const Vector<String> &group : parts) {
		for (const String &part : group) {
			if (text.is_empty() && !append_part(text, left, "Not responding\n\n")) {
				return text;
			}
			if (!append_part(text, left, part)) {
				return text;
			}
		}
	}
	return text;
}

String save_report(const String &p_crash_dir, const Dictionary &p_run, const Exit &p_exit, int p_max_log_bytes) {
	const Kind kind = kind_from_reason(p_exit.reason, p_exit.importance);
	const String run = p_run.get("id", String());
	const Dictionary build = p_run.get("report", Dictionary());
	if (report_kind(kind).is_empty() || run.length() != 32 || !run.is_valid_hex_number(false) || build.is_empty()) {
		return String();
	}
	const String id = "exit-" + run;
	const String base = p_crash_dir.path_join(id);

	Dictionary data = build.duplicate(true);
	Dictionary details = data.get("metadata", Dictionary());
	details["kind"] = report_kind(kind);
	details["exit_reason"] = reason_name(kind);
	details["context"] = p_run.get("context", Dictionary());
	data["id"] = id;
	data["crashed_at"] = Time::get_singleton()->get_datetime_string_from_unix_time(p_exit.time_ms / 1000) + "Z";

	// Cleaning can make a text longer, and only the end of a long log is sent.
	const int limit = p_max_log_bytes / 8 * 7;
	String trace;
	String title = kind == KIND_JAVA_CRASH ? "Java crash" : (kind == KIND_FREEZE ? "Not responding" : "Native crash");
	if (kind == KIND_NATIVE_CRASH) {
		trace = native_trace_to_text(p_exit.trace, limit, &title);
	} else if (kind == KIND_FREEZE && !p_exit.trace.is_empty()) {
		trace = freeze_trace_to_text(String::utf8((const char *)p_exit.trace.ptr(), p_exit.trace.size()), limit, &title);
	}
	details["message"] = CrashReporterUtil::redact_text(title);
	data["metadata"] = details;
	// In a file of its own, as for the crashes of the other systems.
	const Dictionary player = p_run.get("player", Dictionary());
	// The marker comes last, because it makes the report visible.
	if ((trace.is_empty() || CrashReporterUtil::write_text_file(base + ".log", CrashReporterUtil::redact_text(trace)) == OK) &&
			(player.is_empty() || CrashReporterUtil::write_text_file(CrashReporterUtil::player_path_for_dump(base + ".exit"), CrashReporterUtil::metadata_to_json(player)) == OK) &&
			CrashReporterUtil::write_text_file(base + ".json", CrashReporterUtil::metadata_to_json(data)) == OK &&
			CrashReporterUtil::write_text_file(base + ".exit", String()) == OK) {
		return id;
	}
	// Without the marker nothing would ever find, or remove, the other files.
	CrashReporterUtil::discard_report_files(base + ".exit");
	return String();
}

} //namespace AndroidExitRecord
