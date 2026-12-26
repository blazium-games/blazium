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
#include "core/variant/array.h"
#include "core/variant/dictionary.h"

class AnalyticsHTTP {
	enum RequestMode {
		MODE_EVENTS = 0,
		MODE_DELETE = 1,
	};

	Ref<HTTPClient> client;
	Thread worker;
	SafeFlag cancelled;
	SafeFlag done;
	RequestMode mode = MODE_EVENTS;
	String url;
	String app;
	String build;
	String path;
	Vector<uint8_t> body;
	Vector<uint8_t> reply;
	uint64_t expires = 0;
	bool verify_tls = true;
	bool sent = false;
	bool headers_read = false;
	int count = 0;
	int accepted = -1;
	int response_code = 0;
	int error_code = 0;
	int retry_after_sec = 0;
	Array rejected;
	Dictionary hints;
	String message;
	String reply_summary;

	bool advance();
	static void run(void *p_arg);

public:
	// The address for the events: "/v1/events" is added when p_endpoint has no path.
	static String normalize_endpoint(const String &p_endpoint);
	static String delete_endpoint(const String &p_endpoint);
	// True for an answer that stays the same however often a request is sent, such
	// as 403 for a school project. Time and rate limits pass, so they do not count.
	static bool is_final_refusal(int p_code) { return p_code >= 400 && p_code < 500 && p_code != 408 && p_code != 425 && p_code != 429; }
	static int accepted_count(const String &p_json, int p_count);
	static int parse_ack(const String &p_json, int p_count, Array &r_rejected);
	// What the service noticed about each event of a test, such as a misspelled field, by the event's place in the batch.
	static Dictionary parse_hints(const String &p_json);
	static void parse_error_body(const String &p_json, int &r_code, String &r_message);
	static int parse_retry_after_lines(const List<String> &p_headers);

	void start(const String &p_endpoint, const String &p_app, const String &p_build, const Vector<uint8_t> &p_body, int p_count, int p_timeout, bool p_verify_tls);
	void start_delete(const String &p_endpoint, const String &p_app, const Vector<uint8_t> &p_body, int p_timeout, bool p_verify_tls);
	bool poll();
	int get_accepted() const { return accepted; }
	// The HTTP status, or 0 when there was no answer.
	int get_code() const { return response_code; }
	int get_response_code() const { return response_code; }
	int get_error_code() const { return error_code; }
	int get_retry_after_sec() const { return retry_after_sec; }
	Array get_rejected() const { return rejected; }
	Dictionary get_hints() const { return hints; }
	String get_error() const { return message; }
	String get_reply_summary() const { return reply_summary; }
	~AnalyticsHTTP();
};
