/**************************************************************************/
/*  analytics_http.cpp                                                    */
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

#include "analytics_http.h"

#include "core/io/json.h"
#include "core/os/os.h"
#include "core/version.h"

String AnalyticsHTTP::normalize_endpoint(const String &p_endpoint) {
	String endpoint = p_endpoint.strip_edges();
	while (endpoint.ends_with("/")) {
		endpoint = endpoint.substr(0, endpoint.length() - 1);
	}
	if (!endpoint.is_empty() && !endpoint.contains("/v1/events") && !endpoint.contains("/api/v1/public/events")) {
		endpoint += "/v1/events";
	}
	return endpoint;
}

// Only acknowledge a complete partition. An empty reply, missing indexes,
// duplicate indexes or a truncated JSON body must leave the queue intact.
int AnalyticsHTTP::accepted_count(const String &p_json, int p_count) {
	Ref<JSON> json;
	json.instantiate();
	if (json->parse(p_json) != OK || json->get_data().get_type() != Variant::DICTIONARY) {
		return -1;
	}
	const Dictionary data = json->get_data();
	if (!data.has("ok") || data["ok"].get_type() != Variant::BOOL || !bool(data["ok"]) ||
			!data.has("count") || (data["count"].get_type() != Variant::FLOAT && data["count"].get_type() != Variant::INT) ||
			!data.has("rejected") || data["rejected"].get_type() != Variant::ARRAY) {
		return -1;
	}
	const Array rejected = data["rejected"];
	if (rejected.size() > p_count || double(data["count"]) != p_count - rejected.size()) {
		return -1;
	}
	Dictionary seen;
	for (int i = 0; i < rejected.size(); i++) {
		if (rejected[i].get_type() != Variant::DICTIONARY) {
			return -1;
		}
		const Dictionary error = rejected[i];
		if (!error.has("index") || (error["index"].get_type() != Variant::FLOAT && error["index"].get_type() != Variant::INT) ||
				!error.has("code") || (error["code"].get_type() != Variant::FLOAT && error["code"].get_type() != Variant::INT) ||
				!error.has("message") || error["message"].get_type() != Variant::STRING) {
			return -1;
		}
		const double index = error["index"];
		if (index < 0 || index >= p_count || double(int(index)) != index || seen.has(index)) {
			return -1;
		}
		seen[index] = true;
	}
	return p_count - rejected.size();
}

void AnalyticsHTTP::start(const String &p_endpoint, const String &p_app, const String &p_build, const Vector<uint8_t> &p_body, int p_count, int p_timeout, bool p_verify_tls) {
	url = p_endpoint;
	app = p_app;
	build = p_build;
	body = p_body;
	count = p_count;
	verify_tls = p_verify_tls;
	expires = OS::get_singleton()->get_ticks_msec() + CLAMP(p_timeout, 1, 120) * 1000;
#if defined(THREADS_ENABLED) && !defined(WEB_ENABLED)
	worker.start(run, this);
	if (!worker.is_started()) {
		message = "Could not start analytics sender.";
		done.set();
	}
#endif
}

bool AnalyticsHTTP::advance() {
	if (OS::get_singleton()->get_ticks_msec() >= expires) {
		message = "Analytics request timed out.";
		return true;
	}
	if (client.is_null()) {
		String scheme;
		String host;
		String fragment;
		int port = 0;
		if (url.parse_url(scheme, host, port, path, fragment) != OK || host.is_empty() || (scheme != "https://" && scheme != "http://")) {
			message = "Invalid analytics endpoint.";
			return true;
		}
		Ref<TLSOptions> tls;
		if (scheme == "https://") {
			tls = verify_tls ? TLSOptions::client() : TLSOptions::client_unsafe(Ref<X509Certificate>());
		}
		client = HTTPClient::create();
		client->set_blocking_mode(false);
		if (client->connect_to_host(host, port > 0 ? port : (scheme == "https://" ? 443 : 80), tls) != OK) {
			message = "Analytics connection failed.";
			return true;
		}
		return false;
	}
	// Do not poll the transport after the last response byte. A peer
	// closing the connection is valid after a complete HTTP response.
	if (!sent || client->get_status() == HTTPClient::STATUS_REQUESTING || client->get_status() == HTTPClient::STATUS_BODY) {
		client->poll();
	}
	const HTTPClient::Status status = client->get_status();
	if (status == HTTPClient::STATUS_RESOLVING || status == HTTPClient::STATUS_CONNECTING || status == HTTPClient::STATUS_REQUESTING) {
		return false;
	}
	if (!sent && status == HTTPClient::STATUS_CONNECTED) {
		Vector<String> headers;
		headers.push_back("Content-Type: application/json");
		headers.push_back("Accept: application/json");
#ifndef WEB_ENABLED
		headers.push_back(vformat("User-Agent: BlaziumAnalytics/%s", VERSION_FULL_NAME));
#endif
		headers.push_back("X-App-Id: " + app);
		headers.push_back("X-Build-Id: " + build);
		if (client->request(HTTPClient::METHOD_POST, path, headers, body.ptr(), body.size()) != OK) {
			message = "Analytics request failed.";
			return true;
		}
		sent = true;
		body.clear();
		return false;
	}
	if (sent && status == HTTPClient::STATUS_BODY) {
		code = client->get_response_code(); // Known even if the rest never arrives.
		const Vector<uint8_t> chunk = client->read_response_body_chunk();
		if (reply.size() + chunk.size() > 65536) {
			message = "Analytics response is too large.";
			return true;
		}
		reply.append_array(chunk);
		return false;
	}
	code = client->get_response_code();
	if (!sent || code != 202 || reply.is_empty() || (status != HTTPClient::STATUS_CONNECTED && status != HTTPClient::STATUS_DISCONNECTED)) {
		message = code > 0 ? vformat("Analytics HTTP %d.", code) : String("Analytics connection lost.");
		return true;
	}
	accepted = accepted_count(String::utf8((const char *)reply.ptr(), reply.size()), count);
	if (accepted < 0) {
		message = "Analytics acknowledgment is incomplete.";
	}
	return true;
}

void AnalyticsHTTP::run(void *p_arg) {
	AnalyticsHTTP *request = static_cast<AnalyticsHTTP *>(p_arg);
	while (!request->cancelled.is_set() && !request->advance()) {
		OS::get_singleton()->delay_usec(1000);
	}
	request->done.set();
}

bool AnalyticsHTTP::poll() {
#if defined(THREADS_ENABLED) && !defined(WEB_ENABLED)
	return done.is_set();
#else
	// Browser fetch and threadless targets progress without waiting in-frame.
	return advance();
#endif
}

AnalyticsHTTP::~AnalyticsHTTP() {
	cancelled.set();
	if (worker.is_started()) {
		worker.wait_to_finish();
	}
}
