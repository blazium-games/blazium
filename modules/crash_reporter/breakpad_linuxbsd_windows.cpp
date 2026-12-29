/**************************************************************************/
/*  breakpad_linuxbsd_windows.cpp                                         */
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

#ifdef USE_BREAKPAD

#include "breakpad_linuxbsd_windows.h"

#include <stdio.h>
#include <string.h>
#include <time.h>

#include <atomic>
#include <string>

#ifdef WINDOWS_ENABLED
#include "client/windows/handler/exception_handler.h"

#include <windows.h>

#include <signal.h>

#ifdef _MSC_VER
#include <intrin.h>
#endif
#elif defined(MACOS_ENABLED) || defined(IOS_ENABLED)
#include "client/mac/handler/exception_handler.h"

#include <fcntl.h>
#include <unistd.h>
#else
#include "client/linux/handler/exception_handler.h"
#include "client/linux/handler/minidump_descriptor.h"

#include <fcntl.h>
#include <unistd.h>
#endif

static google_breakpad::ExceptionHandler *g_handler = nullptr;
static char g_dump_dir[1024] = { 0 };
static char g_last_dump[2048] = { 0 };
static char g_app_id[256] = { 0 };
static char g_app_name[256] = { 0 };
static char g_app_version[128] = { 0 };
static char g_engine_version[256] = { 0 };
static char g_engine_hash[128] = { 0 };
static char g_os[64] = { 0 };
static char g_arch[64] = { 0 };
static bool g_platform_upload = false;
static char g_build_channel[64] = { 0 };
static char g_run_flags[64] = { 0 };
static char g_build_id[256] = { 0 };
static char g_contact_url[512] = { 0 };
static char g_reporter_path[1024] = { 0 };
static char g_game_path[1024] = { 0 }; // Lets the reporter program start the game again.
static char g_language[64] = { 0 };
static bool g_spawn_on_crash = false;

static void _copy_cstr(char *p_dst, size_t p_dst_size, const char *p_src) {
	if (!p_dst || p_dst_size == 0) {
		return;
	}
	if (!p_src) {
		p_dst[0] = 0;
		return;
	}
	const char *end = static_cast<const char *>(memchr(p_src, 0, p_dst_size - 1));
	const size_t length = end ? size_t(end - p_src) : p_dst_size - 1;
	memcpy(p_dst, p_src, length);
	p_dst[length] = 0;
}

// The main thread publishes complete JSON into one of three fixed slots.
// A crash or watchdog can read a finished snapshot while a new one is built.
// No scene access, locks or engine allocation from a Breakpad callback.
static char g_snapshot[3][65536] = {};
static char g_hang_extra[3][16384] = {};
static std::atomic<int> g_ready{ 0 };
static std::atomic<int> g_reading{ -1 };
static google_breakpad::ExceptionHandler *g_watchdog_handler = nullptr;
// Reading a crash can take longer than the watchdog waits. That is no freeze.
static std::atomic<bool> g_crashed{ false };
static char g_log_path[2048] = {};
static int g_log_bytes = 0;
static char g_run_file[2048] = {};
static std::atomic<bool> g_run_file_set{ false };

void breakpad_cache_context(const char *p_json, const char *p_hang) {
	if (!p_json || strlen(p_json) >= sizeof(g_snapshot[0])) {
		return;
	}
	int index = 0;
	while (index == g_ready.load() || index == g_reading.load()) {
		index++;
	}
	_copy_cstr(g_snapshot[index], sizeof(g_snapshot[index]), p_json);
	_copy_cstr(g_hang_extra[index], sizeof(g_hang_extra[index]), p_hang && strlen(p_hang) < sizeof(g_hang_extra[index]) ? p_hang : "");
	g_ready.store(index);
}

void breakpad_set_log(const char *p_path, int p_bytes) {
	if (p_path && strlen(p_path) < sizeof(g_log_path)) {
		_copy_cstr(g_log_path, sizeof(g_log_path), p_path);
		g_log_bytes = p_bytes;
	}
}

// Preserve the crashed run before another process rotates the active log.
// Only the matching report can use this copy, never a log found by name.
static void _preserve_log(const char *p_dump_path) {
	if (!g_log_path[0] || g_log_bytes <= 0) {
		return;
	}
	char path[2048];
	_copy_cstr(path, sizeof(path), p_dump_path);
	const size_t len = strlen(path);
	if (len < 5 || len >= sizeof(path) - 1) {
		return;
	}
	memcpy(path + len - 4, ".log", 5);
	char chunk[2048];
#ifdef WINDOWS_ENABLED
	wchar_t source[2048];
	wchar_t target[2048];
	if (!MultiByteToWideChar(CP_UTF8, 0, g_log_path, -1, source, 2048) || !MultiByteToWideChar(CP_UTF8, 0, path, -1, target, 2048)) {
		return;
	}
	HANDLE input = CreateFileW(source, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
	if (input == INVALID_HANDLE_VALUE) {
		return;
	}
	HANDLE output = CreateFileW(target, GENERIC_WRITE, 0, nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
	if (output != INVALID_HANDLE_VALUE) {
		LARGE_INTEGER bytes;
		if (GetFileSizeEx(input, &bytes)) {
			if (bytes.QuadPart > g_log_bytes) {
				LARGE_INTEGER offset;
				offset.QuadPart = -g_log_bytes;
				SetFilePointerEx(input, offset, nullptr, FILE_END);
			}
			int remaining = g_log_bytes;
			while (remaining > 0) {
				DWORD count = 0;
				DWORD written = 0;
				if (!ReadFile(input, chunk, remaining < int(sizeof(chunk)) ? remaining : sizeof(chunk), &count, nullptr) || count == 0 || !WriteFile(output, chunk, count, &written, nullptr) || written != count) {
					break;
				}
				remaining -= count;
			}
		}
		CloseHandle(output);
	}
	CloseHandle(input);
#else
	const int input = open(g_log_path, O_RDONLY | O_NONBLOCK | O_NOFOLLOW);
	if (input < 0) {
		return;
	}
	const int output = open(path, O_WRONLY | O_CREAT | O_EXCL, 0600);
	if (output >= 0) {
		const off_t size = lseek(input, 0, SEEK_END);
		if (size > 0 && lseek(input, size > g_log_bytes ? size - g_log_bytes : 0, SEEK_SET) >= 0) {
			int remaining = g_log_bytes;
			while (remaining > 0) {
				const ssize_t count = read(input, chunk, remaining < int(sizeof(chunk)) ? remaining : sizeof(chunk));
				if (count <= 0 || write(output, chunk, count) != count) {
					break;
				}
				remaining -= count;
			}
		}
		close(output);
	}
	close(input);
#endif
}

// A native dump callback must not allocate a FILE buffer or acquire a
// global stream lock. Write the immutable snapshot with bounded stack space.
struct SidecarWriter {
#ifdef WINDOWS_ENABLED
	HANDLE file = INVALID_HANDLE_VALUE;
#else
	int file = -1;
#endif
	char buffer[1024];
	size_t used = 0;

	bool open_new(const char *p_path) {
#ifdef WINDOWS_ENABLED
		wchar_t path[2048];
		if (!MultiByteToWideChar(CP_UTF8, 0, p_path, -1, path, 2048)) {
			return false;
		}
		file = CreateFileW(path, GENERIC_WRITE, 0, nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
		return file != INVALID_HANDLE_VALUE;
#else
		file = open(p_path, O_WRONLY | O_CREAT | O_EXCL, 0600);
		return file >= 0;
#endif
	}

	void flush() {
		size_t sent = 0;
		while (sent < used) {
#ifdef WINDOWS_ENABLED
			DWORD count = 0;
			if (!WriteFile(file, buffer + sent, DWORD(used - sent), &count, nullptr) || !count) {
				break;
			}
#else
			const ssize_t count = write(file, buffer + sent, used - sent);
			if (count <= 0) {
				break;
			}
#endif
			sent += count;
		}
		used = 0;
	}

	void finish() {
		flush();
#ifdef WINDOWS_ENABLED
		CloseHandle(file);
#else
		close(file);
#endif
	}

	void put(char p_value) {
		if (used == sizeof(buffer)) {
			flush();
		}
		buffer[used++] = p_value;
	}

	void append(const char *p_text) {
		for (const char *c = p_text; *c; ++c) {
			put(*c);
		}
	}

	void field(const char *p_key, const char *p_value) {
		append("\t\"");
		append(p_key);
		append("\": \"");
		for (const char *c = p_value; *c; ++c) {
			if (*c == '"' || *c == '\\') {
				put('\\');
			}
			const unsigned char byte = static_cast<unsigned char>(*c);
			if (byte < 0x20) {
				append("\\u00");
				put("0123456789abcdef"[byte >> 4]);
				put("0123456789abcdef"[byte & 15]);
			} else {
				put(*c);
			}
		}
		append("\",\n");
	}
};

// Only a fatal native dump may record this marker. Hang, script, manual
// dumps and refused analytics never create a launch-health event.
struct HealthMarker {
	char path[2048] = {};
	char event[2048] = {};
};
static HealthMarker g_health[3];
static std::atomic<int> g_health_ready{ -1 };
static std::atomic<int> g_health_reading{ -1 };
static char g_manual_context;

void breakpad_cache_health(const char *p_path, const char *p_event) {
	if (!p_path || !p_event || strlen(p_path) >= sizeof(g_health[0].path) || strlen(p_event) >= sizeof(g_health[0].event)) {
		g_health_ready.store(-1);
		return;
	}
	int index = 0;
	while (index == g_health_ready.load() || index == g_health_reading.load()) {
		index++;
	}
	_copy_cstr(g_health[index].path, sizeof(g_health[index].path), p_path);
	_copy_cstr(g_health[index].event, sizeof(g_health[index].event), p_event);
	g_health_ready.store(index);
}

void breakpad_set_run_file(const char *p_path) {
	g_run_file_set.store(false);
	if (p_path && p_path[0] && strlen(p_path) < sizeof(g_run_file)) {
		_copy_cstr(g_run_file, sizeof(g_run_file), p_path);
		g_run_file_set.store(true);
	}
}

bool breakpad_has_crashed() {
	return g_crashed.load();
}

static void _remove_run_file() {
	if (!g_run_file_set.exchange(false)) {
		return;
	}
#ifdef WINDOWS_ENABLED
	wchar_t path[2048];
	if (MultiByteToWideChar(CP_UTF8, 0, g_run_file, -1, path, 2048)) {
		DeleteFileW(path);
	}
#else
	unlink(g_run_file);
#endif
}

static void _write_crash_marker() {
	const int active = g_health_ready.load();
	int idle = -1;
	if (active < 0 || !g_health_reading.compare_exchange_strong(idle, active)) {
		return;
	}
	if (active == g_health_ready.load()) {
		SidecarWriter marker;
		if (marker.open_new(g_health[active].path)) {
			marker.append(g_health[active].event);
			marker.finish();
		}
	}
	g_health_reading.store(-1);
}

// The same three slots for what the player agreed to send with a crash.
struct PlayerIds {
	char install[33] = {};
	char play_session[33] = {};
};
static PlayerIds g_player[3];
static std::atomic<int> g_player_ready{ -1 };
static std::atomic<int> g_player_reading{ -1 };

void breakpad_cache_player(const char *p_install_id, const char *p_play_session_id) {
	const bool install = p_install_id && strlen(p_install_id) == 32;
	const bool play_session = p_play_session_id && strlen(p_play_session_id) == 32;
	if (!install && !play_session) {
		g_player_ready.store(-1);
		return;
	}
	int index = 0;
	while (index == g_player_ready.load() || index == g_player_reading.load()) {
		index++;
	}
	_copy_cstr(g_player[index].install, sizeof(g_player[index].install), install ? p_install_id : "");
	_copy_cstr(g_player[index].play_session, sizeof(g_player[index].play_session), play_session ? p_play_session_id : "");
	g_player_ready.store(index);
}

// The IDs lie in a file of their own beside the report. Crash windows of older
// games send every field of the report, also when "Send anonymously" is ticked.
static void _write_player(const char *p_dump_path) {
	char path[2048];
	_copy_cstr(path, sizeof(path), p_dump_path);
	const size_t len = strlen(path);
	const int active = g_player_ready.load();
	int idle = -1;
	if (len < 5 || len + 4 > sizeof(path) || active < 0 || !g_player_reading.compare_exchange_strong(idle, active)) {
		return;
	}
	memcpy(path + len - 4, ".player", 8);
	SidecarWriter file;
	if (active == g_player_ready.load() && file.open_new(path)) {
		file.append("{\n");
		if (g_player[active].install[0]) {
			file.field("install_id", g_player[active].install);
		}
		if (g_player[active].play_session[0]) {
			file.field("play_session_id", g_player[active].play_session);
		}
		file.append("\t\"format\": 1\n}\n");
		file.finish();
	}
	g_player_reading.store(-1);
}

void breakpad_utc_text(int64_t p_unix, char r_text[21]) {
	const int64_t seconds = p_unix > 0 ? p_unix : 0;
	const int rest = int(seconds % 86400);
	// Days since 0000-03-01, so that a leap day is the last day of its year.
	const int64_t days = seconds / 86400 + 719468;
	const int64_t era = days / 146097;
	const int era_day = int(days % 146097);
	const int era_year = (era_day - era_day / 1460 + era_day / 36524 - era_day / 146096) / 365;
	const int year_day = era_day - (365 * era_year + era_year / 4 - era_year / 100);
	const int shifted_month = (5 * year_day + 2) / 153;
	const int day = year_day - (153 * shifted_month + 2) / 5 + 1;
	const int month = shifted_month < 10 ? shifted_month + 3 : shifted_month - 9;
	const int year = int(era * 400) + era_year + (month <= 2 ? 1 : 0);
	memcpy(r_text, "0000-00-00T00:00:00Z", 21);
	const int values[] = { year / 100, year % 100, month, day, rest / 3600, rest / 60 % 60, rest % 60 };
	const int places[] = { 0, 2, 5, 8, 11, 14, 17 };
	for (int i = 0; i < 7; i++) {
		r_text[places[i]] = char('0' + values[i] / 10 % 10);
		r_text[places[i] + 1] = char('0' + values[i] % 10);
	}
}

static int64_t _unix_now() {
#ifdef WINDOWS_ENABLED
	FILETIME now;
	GetSystemTimeAsFileTime(&now);
	const uint64_t ticks = (uint64_t(now.dwHighDateTime) << 32) | now.dwLowDateTime;
	return int64_t(ticks / 10000000) - 11644473600LL;
#else
	return int64_t(time(nullptr));
#endif
}

static void _write_sidecar(const char *p_dump_path, bool p_hang) {
	if (!p_dump_path || !p_dump_path[0]) {
		return;
	}
	char json_path[2048];
	_copy_cstr(json_path, sizeof(json_path), p_dump_path);
	size_t n = strlen(json_path);
	if (n >= 4 && (strcmp(json_path + n - 4, ".dmp") == 0 || strcmp(json_path + n - 4, ".DMP") == 0)) {
		n -= 4;
	}
	_copy_cstr(json_path + n, sizeof(json_path) - n, ".json");

	const char *slash = strrchr(p_dump_path, '/');
#ifdef WINDOWS_ENABLED
	const char *bslash = strrchr(p_dump_path, '\\');
	if (!slash || (bslash && bslash > slash)) {
		slash = bslash;
	}
#endif
	const char *file = slash ? slash + 1 : p_dump_path;
	char id[256];
	_copy_cstr(id, sizeof(id), file);
	n = strlen(id);
	if (n >= 4 && (strcmp(id + n - 4, ".dmp") == 0 || strcmp(id + n - 4, ".DMP") == 0)) {
		id[n - 4] = 0;
	}

	SidecarWriter f;
	if (!f.open_new(json_path)) {
		return;
	}
	f.append("{\n");
	f.field("id", id);
	f.field("engine_version", g_engine_version);
	f.field("engine_hash", g_engine_hash);
	f.field("app_id", g_app_id);
	// Pass only the public service URL. Never serialize a custom endpoint.
	if (g_platform_upload) {
		f.field("endpoint", "https://api.blazium.online/api/v1/public/crashes");
	}
	f.field("app_name", g_app_name);
	f.field("app_version", g_app_version);
	f.field("build_id", g_build_id);
	f.field("build_channel", g_build_channel);
	f.field("contact_url", g_contact_url);
	f.field("os", g_os);
	f.field("arch", g_arch);
	char now[21];
	breakpad_utc_text(_unix_now(), now);
	f.field("crashed_at", now);
	f.append("\t\"metadata\": {\"kind\": ");
	f.append(p_hang ? "\"hang\"" : "\"crash\"");
	f.append(g_run_flags);
	const int active = g_ready.load();
	int idle = -1;
	if (g_reading.compare_exchange_strong(idle, active)) {
		if (active == g_ready.load() && g_snapshot[active][0]) {
			f.append(", \"context\": ");
			f.append(g_snapshot[active]);
			if (p_hang && g_hang_extra[active][0]) {
				f.append(", ");
				f.append(g_hang_extra[active]);
			}
		}
		g_reading.store(-1);
	}
	f.append("}\n");
	_preserve_log(p_dump_path);
	_write_player(p_dump_path);
	// The scanner already knows the local dump path. Including it in a
	// network payload exposes usernames and previously broke Windows JSON.
	f.append("}\n");
	f.finish();
}

#ifdef TESTS_ENABLED
static std::atomic<bool> g_fail_next_dump{ false };

void breakpad_fail_next_dump() {
	g_fail_next_dump.store(true);
}
#endif

static bool _is_dump_complete(bool p_succeeded) {
#ifdef TESTS_ENABLED
	if (g_fail_next_dump.exchange(false)) {
		return false;
	}
#endif
	return p_succeeded;
}

static bool _dump_exists(const char *p_path) {
#ifdef WINDOWS_ENABLED
	wchar_t path[2048];
	return MultiByteToWideChar(CP_UTF8, 0, p_path, -1, path, 2048) && GetFileAttributesW(path) != INVALID_FILE_ATTRIBUTES;
#else
	return access(p_path, F_OK) == 0;
#endif
}

// Writing the dump failed half way, for example on a full disk. Keep what is
// known, so that a crash still counts and a freeze is not taken for a crash.
static void _write_failed_dump(const char *p_path, const void *p_context) {
	if (!p_context) {
		g_crashed.store(true);
		_write_crash_marker();
	}
	// Without a dump nobody would find and delete the details.
	if (p_context != &g_manual_context && p_path && p_path[0] && _dump_exists(p_path)) {
		_write_sidecar(p_path, p_context == &g_watchdog_handler);
		if (!p_context) {
			_remove_run_file(); // Without a report, the next start tells of the end.
		}
	}
}

#ifdef WINDOWS_ENABLED
static void _spawn_reporter_win(const char *p_dump_path) {
	if (!g_spawn_on_crash || !g_reporter_path[0]) {
		return;
	}
	const char *slash = strrchr(p_dump_path, '\\');
	if (!slash) {
		slash = strrchr(p_dump_path, '/');
	}
	const char *file = slash ? slash + 1 : p_dump_path;
	char id[256];
	_copy_cstr(id, sizeof(id), file);
	size_t n = strlen(id);
	if (n >= 4) {
		id[n - 4] = 0;
	}
	char cmd[4096];
	const int length = snprintf(cmd, sizeof(cmd), "\"%s\" --crash-dir \"%s\" --report-id \"%s\" --app-id \"%s\" --build-id \"%s\"%s%s%s%s%s%s",
			g_reporter_path, g_dump_dir, id, g_app_id, g_build_id,
			g_game_path[0] ? " --restart \"" : "", g_game_path, g_game_path[0] ? "\"" : "",
			g_language[0] ? " --language \"" : "", g_language, g_language[0] ? "\"" : "");
	if (length < 0 || length >= (int)sizeof(cmd)) {
		return; // A shortened command would name a wrong file.
	}
	// The paths are UTF-8. The ANSI call would break a user folder with letters
	// outside the system code page, and the window would not open.
	wchar_t wide_cmd[4096];
	if (!MultiByteToWideChar(CP_UTF8, 0, cmd, -1, wide_cmd, 4096)) {
		return;
	}
	STARTUPINFOW si;
	PROCESS_INFORMATION pi;
	ZeroMemory(&si, sizeof(si));
	si.cb = sizeof(si);
	ZeroMemory(&pi, sizeof(pi));
	CreateProcessW(nullptr, wide_cmd, nullptr, nullptr, FALSE, 0, nullptr, nullptr, &si, &pi);
	if (pi.hThread) {
		CloseHandle(pi.hThread);
	}
	if (pi.hProcess) {
		CloseHandle(pi.hProcess);
	}
}

// The main thread's exception filter writes a dump and continues the exception search.
// Only capture here if the exception has not already been recorded.
static bool _win_crash_filter(void *, EXCEPTION_POINTERS *, MDRawAssertionInfo *) {
	return !g_crashed.load() && !IsDebuggerPresent();
}

#ifdef _MSC_VER
// The Windows CRT can terminate abort() with a fast fail that bypasses
// unhandled exception filters. Capture its calling thread before that step.
static bool g_owns_abort_handler = false;

static void _win_abort_handler(int) {
	if (IsDebuggerPresent() || g_crashed.load()) {
		return;
	}
	CONTEXT context = {};
	RtlCaptureContext(&context);
	EXCEPTION_RECORD record = {};
	record.ExceptionCode = STATUS_FATAL_APP_EXIT;
	record.ExceptionFlags = EXCEPTION_NONCONTINUABLE;
	record.ExceptionAddress = _ReturnAddress();
	EXCEPTION_POINTERS pointers = { &record, &context };
	breakpad_handle_exception_pointers(&pointers);
	// Return to the CRT so abort() retains its normal termination behavior.
}

static void _win_set_abort_handler(bool p_enabled) {
	if (p_enabled == g_owns_abort_handler) {
		return;
	}
	auto previous = signal(SIGABRT, p_enabled ? _win_abort_handler : SIG_DFL);
	if (previous == SIG_ERR) {
		return;
	}
	// Respect a handler installed by the embedding application or a library,
	// including one installed after us.
	if (previous != (p_enabled ? SIG_DFL : _win_abort_handler)) {
		signal(SIGABRT, previous);
		g_owns_abort_handler = false;
		return;
	}
	g_owns_abort_handler = p_enabled;
}
#endif

static bool _win_dump_callback(const wchar_t *dump_path, const wchar_t *minidump_id, void *p_context, EXCEPTION_POINTERS *, MDRawAssertionInfo *, bool succeeded) {
	if (!dump_path || !minidump_id) {
		return succeeded;
	}
	char path_utf8[2048];
	char id_utf8[256];
	WideCharToMultiByte(CP_UTF8, 0, dump_path, -1, path_utf8, sizeof(path_utf8), nullptr, nullptr);
	WideCharToMultiByte(CP_UTF8, 0, minidump_id, -1, id_utf8, sizeof(id_utf8), nullptr, nullptr);
	char path[2048];
	snprintf(path, sizeof(path), "%s\\%s.dmp", path_utf8, id_utf8);
	if (!_is_dump_complete(succeeded)) {
		_write_failed_dump(path, p_context);
		return false;
	}
	if (p_context == &g_watchdog_handler) {
		_write_sidecar(path, true);
		return succeeded;
	}
	_copy_cstr(g_last_dump, sizeof(g_last_dump), path);
	if (!p_context) {
		g_crashed.store(true);
		_write_crash_marker();
		_remove_run_file();
	}
	_write_sidecar(g_last_dump, false);
	fprintf(stderr, "Crash dump created at: %s\nPlease attach this file when reporting issues.\n", g_last_dump);
	fflush(stderr);
	_spawn_reporter_win(g_last_dump);
	return succeeded;
}
#elif defined(MACOS_ENABLED) || defined(IOS_ENABLED)
// After a crash all other threads are stopped here, except after abort(). One of
// them may hold the lock of stderr, so write the message directly.
static bool _mac_dump_callback(const char *p_dir, const char *p_id, void *p_context, bool p_succeeded) {
	char path[2048] = {};
	if (p_dir && p_id) {
		snprintf(path, sizeof(path), "%s/%s.dmp", p_dir, p_id);
	}
	if (!_is_dump_complete(p_succeeded) || !path[0]) {
		_write_failed_dump(path, p_context);
		return false;
	}
	if (p_context == &g_watchdog_handler) {
		_write_sidecar(path, true);
		return true;
	}
	_copy_cstr(g_last_dump, sizeof(g_last_dump), path);
	if (!p_context) {
		g_crashed.store(true);
		_write_crash_marker();
		_remove_run_file();
	}
	_write_sidecar(g_last_dump, false);
	char text[2304];
	const int length = snprintf(text, sizeof(text), "Crash dump created at: %s\nPlease attach this file when reporting issues.\n", g_last_dump);
	if (length > 0 && write(STDERR_FILENO, text, length) < 0) {
		return false; // Nobody reads the output. The report is saved.
	}
	// False lets the system end the game with its normal signal.
	return false;
}
#else
// Breakpad asks its newest handler first when a signal arrives, even one that
// was made without a signal handler. Only the crash handler may take it, or a
// crash would be filed as a freeze.
static bool _only_on_request(void *) {
	return false;
}

static bool _linux_dump_callback(const google_breakpad::MinidumpDescriptor &descriptor, void *p_context, bool succeeded) {
	if (!_is_dump_complete(succeeded)) {
		_write_failed_dump(descriptor.path(), p_context);
		return false;
	}
	if (p_context == &g_watchdog_handler) {
		_write_sidecar(descriptor.path(), true);
		return succeeded;
	}
	_copy_cstr(g_last_dump, sizeof(g_last_dump), descriptor.path());
	if (!p_context) {
		g_crashed.store(true);
		_write_crash_marker();
		_remove_run_file();
	}
	_write_sidecar(g_last_dump, false);
	fprintf(stderr, "Crash dump created at: %s\nPlease attach this file when reporting issues.\n", g_last_dump);
	fflush(stderr);
	return succeeded;
}
#endif

void initialize_breakpad(bool p_register_handlers) {
	if (g_handler) {
		return;
	}
	if (!g_dump_dir[0]) {
#ifdef WINDOWS_ENABLED
		char tmp[MAX_PATH];
		if (GetTempPathA(MAX_PATH, tmp) == 0) {
			_copy_cstr(g_dump_dir, sizeof(g_dump_dir), "C:\\temp");
		} else {
			_copy_cstr(g_dump_dir, sizeof(g_dump_dir), tmp);
		}
#else
		_copy_cstr(g_dump_dir, sizeof(g_dump_dir), "/tmp");
#endif
	}

#ifdef WINDOWS_ENABLED
	wchar_t wpath[1024];
	MultiByteToWideChar(CP_UTF8, 0, g_dump_dir, -1, wpath, 1024);
	const int handler_types = p_register_handlers ? google_breakpad::ExceptionHandler::HANDLER_EXCEPTION : google_breakpad::ExceptionHandler::HANDLER_NONE;
	g_handler = new google_breakpad::ExceptionHandler(std::wstring(wpath), p_register_handlers ? _win_crash_filter : nullptr, _win_dump_callback, nullptr, handler_types);
#ifdef _MSC_VER
	if (p_register_handlers) {
		_win_set_abort_handler(true);
	}
#endif
#elif defined(MACOS_ENABLED) || defined(IOS_ENABLED)
	g_handler = new google_breakpad::ExceptionHandler(g_dump_dir, nullptr, _mac_dump_callback, nullptr, p_register_handlers, nullptr);
#else
	google_breakpad::MinidumpDescriptor descriptor(g_dump_dir);
	g_handler = new google_breakpad::ExceptionHandler(descriptor, nullptr, _linux_dump_callback, nullptr, p_register_handlers, -1);
#endif
}

void disable_breakpad() {
	if (!g_handler) {
		return;
	}
#if defined(WINDOWS_ENABLED) && defined(_MSC_VER)
	_win_set_abort_handler(false);
#endif
	delete g_handler;
	g_handler = nullptr;
}

void breakpad_set_dump_path(const char *p_utf8_path) {
	_copy_cstr(g_dump_dir, sizeof(g_dump_dir), p_utf8_path);
	if (!g_handler || !p_utf8_path || !p_utf8_path[0]) {
		return;
	}
#ifdef WINDOWS_ENABLED
	wchar_t wpath[1024];
	MultiByteToWideChar(CP_UTF8, 0, p_utf8_path, -1, wpath, 1024);
	g_handler->set_dump_path(std::wstring(wpath));
#elif defined(MACOS_ENABLED) || defined(IOS_ENABLED)
	g_handler->set_dump_path(p_utf8_path);
#else
	g_handler->set_minidump_descriptor(google_breakpad::MinidumpDescriptor(p_utf8_path));
#endif
}

void breakpad_cache_identity(const char *p_app_id, const char *p_app_name, const char *p_app_version, const char *p_engine_version, const char *p_engine_hash, const char *p_os, const char *p_arch, const char *p_build_channel, const char *p_contact_url, const char *p_build_id, bool p_platform_upload) {
	_copy_cstr(g_app_id, sizeof(g_app_id), p_app_id);
	_copy_cstr(g_app_name, sizeof(g_app_name), p_app_name);
	_copy_cstr(g_app_version, sizeof(g_app_version), p_app_version);
	_copy_cstr(g_engine_version, sizeof(g_engine_version), p_engine_version);
	_copy_cstr(g_engine_hash, sizeof(g_engine_hash), p_engine_hash);
	_copy_cstr(g_os, sizeof(g_os), p_os);
	_copy_cstr(g_arch, sizeof(g_arch), p_arch);
	g_platform_upload = p_platform_upload;
	_copy_cstr(g_build_channel, sizeof(g_build_channel), p_build_channel);
	_copy_cstr(g_contact_url, sizeof(g_contact_url), p_contact_url);
	_copy_cstr(g_build_id, sizeof(g_build_id), p_build_id);
}

void breakpad_cache_run_flags(const char *p_json) {
	_copy_cstr(g_run_flags, sizeof(g_run_flags), p_json);
}

void breakpad_cache_spawn(const char *p_reporter_utf8, const char *p_game_utf8, bool p_spawn_on_crash) {
	_copy_cstr(g_reporter_path, sizeof(g_reporter_path), p_reporter_utf8);
	_copy_cstr(g_game_path, sizeof(g_game_path), p_game_utf8);
	g_spawn_on_crash = p_spawn_on_crash;
}

void breakpad_cache_language(const char *p_locale) {
	_copy_cstr(g_language, sizeof(g_language), p_locale);
}

const char *breakpad_cached_language() {
	return g_language;
}

#if !defined(WINDOWS_ENABLED) && !defined(MACOS_ENABLED) && !defined(IOS_ENABLED)
void breakpad_handle_signal(int p_sig, siginfo_t *p_info, void *p_context) {
	if (g_handler) {
		g_handler->HandleSignal(p_sig, p_info, p_context);
	}
}
#endif

void breakpad_handle_exception_pointers(void *p_exinfo) {
#ifdef WINDOWS_ENABLED
	if (g_handler && p_exinfo) {
		g_handler->WriteMinidumpForException(static_cast<EXCEPTION_POINTERS *>(p_exinfo));
	}
#else
	(void)p_exinfo;
#endif
}

// Use a distinct callback context, never a process-wide "currently
// hanging" flag. A simultaneous native crash must still be reported as one.
void breakpad_watchdog_enable(bool p_enable) {
	if (!p_enable) {
		delete g_watchdog_handler;
		g_watchdog_handler = nullptr;
		return;
	}
	if (!g_handler || g_watchdog_handler) {
		return;
	}
#ifdef WINDOWS_ENABLED
	wchar_t path[1024];
	if (MultiByteToWideChar(CP_UTF8, 0, g_dump_dir, -1, path, 1024)) {
		g_watchdog_handler = new google_breakpad::ExceptionHandler(std::wstring(path), nullptr, _win_dump_callback, &g_watchdog_handler, google_breakpad::ExceptionHandler::HANDLER_NONE);
	}
#elif defined(MACOS_ENABLED) || defined(IOS_ENABLED)
	g_watchdog_handler = new google_breakpad::ExceptionHandler(g_dump_dir, nullptr, _mac_dump_callback, &g_watchdog_handler, false, nullptr);
#else
	google_breakpad::MinidumpDescriptor descriptor(g_dump_dir);
	g_watchdog_handler = new google_breakpad::ExceptionHandler(descriptor, _only_on_request, _linux_dump_callback, &g_watchdog_handler, false, -1);
#endif
}

void breakpad_write_hang() {
	if (g_watchdog_handler && !g_crashed.load()) {
#if defined(MACOS_ENABLED) || defined(IOS_ENABLED)
		g_watchdog_handler->WriteMinidump(true); // Names the thread that asked, as on Linux.
#else
		g_watchdog_handler->WriteMinidump();
#endif
	}
}

void breakpad_write_minidump() {
	if (!g_handler) {
		return;
	}
	// Use a distinct callback context for explicit diagnostic dumps.
#ifdef WINDOWS_ENABLED
	wchar_t path[1024];
	if (MultiByteToWideChar(CP_UTF8, 0, g_dump_dir, -1, path, 1024)) {
		google_breakpad::ExceptionHandler manual(std::wstring(path), nullptr, _win_dump_callback, &g_manual_context, google_breakpad::ExceptionHandler::HANDLER_NONE);
		manual.WriteMinidump();
	}
#elif defined(MACOS_ENABLED) || defined(IOS_ENABLED)
	google_breakpad::ExceptionHandler manual(g_dump_dir, nullptr, _mac_dump_callback, &g_manual_context, false, nullptr);
	manual.WriteMinidump(true);
#else
	google_breakpad::MinidumpDescriptor descriptor(g_dump_dir);
	google_breakpad::ExceptionHandler manual(descriptor, _only_on_request, _linux_dump_callback, &g_manual_context, false, -1);
	manual.WriteMinidump();
#endif
}

const char *breakpad_last_dump_path() {
	return g_last_dump;
}

#endif
