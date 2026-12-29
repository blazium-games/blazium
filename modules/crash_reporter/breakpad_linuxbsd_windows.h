/**************************************************************************/
/*  breakpad_linuxbsd_windows.h                                           */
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

#include <cstdint>

#ifdef USE_BREAKPAD

#ifndef WINDOWS_ENABLED
#include <signal.h>

void breakpad_handle_signal(int p_sig, siginfo_t *p_info, void *p_context);
#endif

void initialize_breakpad(bool p_register_handlers);
void disable_breakpad();
void breakpad_set_dump_path(const char *p_utf8_path);
void breakpad_cache_identity(const char *p_app_id, const char *p_app_name, const char *p_app_version, const char *p_engine_version, const char *p_engine_hash, const char *p_os, const char *p_arch, const char *p_build_channel, const char *p_contact_url, const char *p_build_id, bool p_platform_upload);
// JSON members after "kind" in the metadata, each with a comma before it.
void breakpad_cache_run_flags(const char *p_json);
void breakpad_cache_spawn(const char *p_reporter_utf8, const char *p_game_utf8, bool p_spawn_on_crash);
// The language of the game, for the reporter program.
void breakpad_cache_language(const char *p_locale);
const char *breakpad_cached_language();
void breakpad_handle_exception_pointers(void *p_exinfo);
void breakpad_write_minidump();
void breakpad_cache_health(const char *p_path, const char *p_event);
// What the player agreed to send with a crash. Empty texts take both back.
void breakpad_cache_player(const char *p_install_id, const char *p_play_session_id);
// Writes "2026-12-26T04:05:06Z" without memory, locks or time zones.
void breakpad_utc_text(int64_t p_unix, char r_text[21]);
void breakpad_watchdog_enable(bool p_enable);
void breakpad_write_hang();
void breakpad_cache_context(const char *p_json, const char *p_hang);
void breakpad_set_log(const char *p_path, int p_bytes);
// The file that says a run is not over. A saved crash removes it, because the
// crash itself tells how the run ended. An empty path takes it back.
void breakpad_set_run_file(const char *p_path);
bool breakpad_has_crashed();
const char *breakpad_last_dump_path();
#ifdef TESTS_ENABLED
// The next dump is written, but counts as one that failed half way.
void breakpad_fail_next_dump();
#endif

#endif
