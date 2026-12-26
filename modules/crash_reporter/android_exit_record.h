/**************************************************************************/
/*  android_exit_record.h                                               */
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

#pragma once

#include "core/string/ustring.h"
#include "core/templates/vector.h"
#include "core/variant/dictionary.h"

// Turns Android's own record of how the last run ended (ApplicationExitInfo)
// into what a crash report needs. Nothing here calls Android, so that it can
// be tested on every platform.
namespace AndroidExitRecord {

enum Kind {
	KIND_NONE, // The player, the system or the game itself ended the run.
	KIND_NATIVE_CRASH,
	KIND_JAVA_CRASH,
	KIND_FREEZE,
	KIND_LOW_MEMORY,
};

struct Exit {
	int reason = 0;
	int importance = 0;
	int64_t time_ms = 0;
	Vector<uint8_t> trace;
};

// What a run leaves behind while the player agrees, for the start after it.
inline constexpr const char *RUN_FILE = "android_run.json";

// The numbers are ApplicationExitInfo.REASON_* and RunningAppProcessInfo.IMPORTANCE_*.
Kind kind_from_reason(int p_reason, int p_importance);

// The kind of the report, with the names that the service and desktop builds use.
String report_kind(Kind p_kind);

// Android keeps no trace for a Java crash.
bool has_trace(Kind p_kind);

// Names the source of the report in its metadata.
String reason_name(Kind p_kind);

// Android writes a native crash as a protocol buffer. Only the signal, the
// thread names and the calls are read. Memory, registers, open files, the
// abort message and the system log are never copied. The thread that crashed
// comes first. A record that was cut off gives the part that is complete.
// The title says in a few words what happened and where. The service puts
// reports with the same title into one group.
String native_trace_to_text(const Vector<uint8_t> &p_trace, int p_max_bytes, String *r_title = nullptr);

// The text that Android writes for a freeze. Only the thread names and the
// calls are kept, with the main thread and the render thread first.
String freeze_trace_to_text(const String &p_trace, int p_max_bytes, String *r_title = nullptr);

// Saves a report about the end of a run in the folder of the other reports.
// Returns its ID, or an empty text if this end is not reported.
String save_report(const String &p_crash_dir, const Dictionary &p_run, const Exit &p_exit, int p_max_log_bytes);

} //namespace AndroidExitRecord
