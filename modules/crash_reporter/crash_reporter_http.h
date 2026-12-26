/**************************************************************************/
/*  crash_reporter_http.h                                                 */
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

#include "core/error/error_list.h"
#include "core/string/ustring.h"
#include "core/templates/safe_refcount.h"
#include "core/templates/vector.h"

struct CrashReporterHTTPResult {
	Error error = FAILED;
	int response_code = 0;
	int retry_after_sec = 0; // From the Retry-After header, 0 if there was none.
	String message;
};

class CrashReporterHTTP {
public:
	static bool is_blazium_games_endpoint(const String &p_endpoint);

	// A lost connection, a timeout, 429 or a server error can pass. Another refusal stays the same.
	static bool may_retry(const CrashReporterHTTPResult &p_result);
	// The report itself was refused, so sending the same report again cannot succeed.
	static bool is_report_refused(const CrashReporterHTTPResult &p_result);

	static CrashReporterHTTPResult upload_report(
			const String &p_endpoint,
			const String &p_app_id,
			const String &p_build_id,
			const String &p_user_agent,
			const Vector<uint8_t> &p_body,
			const String &p_content_type,
			int p_timeout_sec,
			bool p_verify_tls,
			int p_retry_count,
			int p_retry_backoff_sec,
			const SafeFlag *r_cancel = nullptr);

	// Additive Blazium Games two-step upload:
	// 1. POST JSON metadata (has_dump/has_log) to /api/v1/public/crashes
	// 2. PUT raw dump/log bytes to the returned one-time /api/v1/public/crash/{token} URLs.
	static CrashReporterHTTPResult upload_report_two_step(
			const String &p_endpoint,
			const String &p_app_id,
			const String &p_build_id,
			const String &p_user_agent,
			const Vector<uint8_t> &p_metadata_json,
			const Vector<uint8_t> &p_dump_bytes,
			const Vector<uint8_t> &p_log_bytes,
			int p_timeout_sec,
			bool p_verify_tls,
			int p_retry_count,
			int p_retry_backoff_sec,
			const SafeFlag *r_cancel = nullptr);
};
