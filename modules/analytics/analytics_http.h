/**************************************************************************/
/*  analytics_http.h                                                      */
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

#include "core/io/http_client.h"
#include "core/os/thread.h"
#include "core/templates/safe_refcount.h"

class AnalyticsHTTP {
	Ref<HTTPClient> client;
	Thread worker;
	SafeFlag cancelled;
	SafeFlag done;
	String url;
	String app;
	String build;
	String path;
	Vector<uint8_t> body;
	Vector<uint8_t> reply;
	uint64_t expires = 0;
	bool verify_tls = true;
	bool sent = false;
	int count = 0;
	int accepted = -1;
	int code = 0;
	String message;

	bool advance();
	static void run(void *p_arg);

public:
	static String normalize_endpoint(const String &p_endpoint);
	// True for an answer that stays the same however often a request is sent, such
	// as 403 for a school project. Time and rate limits pass, so they do not count.
	static bool is_final_refusal(int p_code) { return p_code >= 400 && p_code < 500 && p_code != 408 && p_code != 425 && p_code != 429; }
	static int accepted_count(const String &p_json, int p_count);

	void start(const String &p_endpoint, const String &p_app, const String &p_build, const Vector<uint8_t> &p_body, int p_count, int p_timeout, bool p_verify_tls);
	bool poll();
	int get_accepted() const { return accepted; }
	// The HTTP status, or 0 when there was no answer.
	int get_code() const { return code; }
	String get_error() const { return message; }
	~AnalyticsHTTP();
};
