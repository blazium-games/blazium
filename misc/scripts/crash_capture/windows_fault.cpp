/**************************************************************************/
/*  windows_fault.cpp                                                     */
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

#include "breakpad_linuxbsd_windows.h"

#include "drivers/windows/stack_guarantee_windows.h"

#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <thread>

// Touch each frame and use it on return so optimized builds exhaust the
// real stack. The depth limit makes a missing overflow a test failure.
__declspec(noinline) static int exhaust_stack(int p_depth) {
	volatile char page[8192];
	page[0] = char(p_depth);
	if (p_depth == 4096) {
		return 0;
	}
	return exhaust_stack(p_depth + 1) + page[0];
}

static void fault(bool p_abort) {
	if (!reserve_windows_exception_stack()) {
		exit(4);
	}
	printf("%lu\n", GetCurrentThreadId());
	fflush(stdout);
	if (p_abort) {
		abort();
	}
	exit(exhaust_stack(0));
}

static void existing_handler(int) {
	_exit(42);
}

int main(int p_argc, char **p_argv) {
	if (p_argc != 4 || strcmp(p_argv[1], "--disposable-fixture") != 0) {
		return 2;
	}
	SetErrorMode(SEM_NOGPFAULTERRORBOX);
	breakpad_set_dump_path(".");
	const char *mode = p_argv[3];
	if (strcmp(mode, "previous") == 0) {
		signal(SIGABRT, existing_handler);
	}
	if (strcmp(mode, "restart") == 0) {
		// A player can change their choice at any time. Stopping right after a
		// start must never hang, and the last start must still save a crash.
		for (int i = 0; i < 2000; i++) {
			initialize_breakpad(true);
			breakpad_watchdog_enable(true);
			breakpad_watchdog_enable(false);
			disable_breakpad();
		}
	}
	initialize_breakpad(true);
	if (strcmp(mode, "replacement") == 0) {
		signal(SIGABRT, existing_handler);
		disable_breakpad();
	} else if (strcmp(mode, "disabled") == 0) {
		disable_breakpad();
	}

	const bool is_abort = strcmp(mode, "stack") != 0;
	if (strcmp(p_argv[2], "worker") == 0) {
		std::thread worker(fault, is_abort);
		worker.join();
	} else {
		fault(is_abort);
	}
	return 3;
}
