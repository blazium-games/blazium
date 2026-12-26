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
	const String endpoint = p_endpoint.strip_edges();
	if (endpoint.is_empty()) {
		return endpoint;
	}
	// Only a bare host gets our path. The address of an own server stays as it was entered.
	const int scheme = endpoint.find("://");
	const int host = scheme < 0 ? 0 : scheme + 3;
	const int query = endpoint.find("?", host);
	const String address = query < 0 ? endpoint : endpoint.substr(0, query);
	const int slash = address.find("/", host);
	if (slash >= 0 && slash != address.length() - 1) {
		return endpoint;
	}
	return address.trim_suffix("/") + "/v1/events" + (query < 0 ? String() : endpoint.substr(query));
}

String AnalyticsHTTP::delete_endpoint(const String &p_endpoint) {
	String endpoint = p_endpoint.strip_edges();
	const int query = endpoint.find("?");
	if (query >= 0) {
		return delete_endpoint(endpoint.substr(0, query)) + endpoint.substr(query);
	}
	while (endpoint.ends_with("/")) {
		endpoint = endpoint.substr(0, endpoint.length() - 1);
	}
	if (endpoint.is_empty()) {
		return String();
	}
	if (endpoint.ends_with("/api/v1/public/events")) {
		return endpoint.substr(0, endpoint.length() - String("/api/v1/public/events").length()) + "/api/v1/public/telemetry/delete";
	}
	if (endpoint.ends_with("/v1/events")) {
		return endpoint.substr(0, endpoint.length() - String("/v1/events").length()) + "/api/v1/public/telemetry/delete";
	}
	if (!endpoint.contains("/public/telemetry/delete")) {
		endpoint += "/api/v1/public/telemetry/delete";
	}
	return endpoint;
}

Dictionary AnalyticsHTTP::parse_hints(const String &p_json) {
	Dictionary found;
	Ref<JSON> json;
	json.instantiate();
	if (json->parse(p_json) != OK || json->get_data().get_type() != Variant::DICTIONARY) {
		return found;
	}
	const Variant results = Dictionary(json->get_data()).get("results", Variant());
	if (results.get_type() != Variant::ARRAY) {
		return found;
	}
	const Array rows = results;
	for (int i = 0; i < rows.size(); i++) {
		if (rows[i].get_type() != Variant::DICTIONARY) {
			continue;
		}
		const Dictionary row = rows[i];
		const Variant warnings = row.get("warnings", Variant());
		if (warnings.get_type() != Variant::ARRAY) {
			continue;
		}
		const Array list = warnings;
		String text;
		for (int j = 0; j < list.size(); j++) {
			if (list[j].get_type() == Variant::DICTIONARY) {
				const String hint = Dictionary(list[j]).get("message", String());
				if (!hint.is_empty()) {
					text += (text.is_empty() ? "" : " ") + hint;
				}
			}
		}
		if (!text.is_empty()) {
			found[int(row.get("index", -1))] = text;
		}
	}
	return found;
}

// Only acknowledge a complete partition. An empty reply, missing indexes,
// duplicate indexes or a truncated JSON body must leave the queue intact.
int AnalyticsHTTP::parse_ack(const String &p_json, int p_count, Array &r_rejected) {
	r_rejected.clear();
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
	const Array raw_rejected = data["rejected"];
	if (raw_rejected.size() > p_count || double(data["count"]) != p_count - raw_rejected.size()) {
		return -1;
	}
	Dictionary seen;
	Array parsed;
	for (int i = 0; i < raw_rejected.size(); i++) {
		if (raw_rejected[i].get_type() != Variant::DICTIONARY) {
			return -1;
		}
		const Dictionary error = raw_rejected[i];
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
		Dictionary item;
		item["index"] = int(index);
		item["code"] = int(double(error["code"]));
		item["message"] = String(error["message"]);
		parsed.push_back(item);
	}
	r_rejected = parsed;
	return p_count - raw_rejected.size();
}

int AnalyticsHTTP::accepted_count(const String &p_json, int p_count) {
	Array unused;
	return parse_ack(p_json, p_count, unused);
}

void AnalyticsHTTP::parse_error_body(const String &p_json, int &r_code, String &r_message) {
	r_code = 0;
	r_message = String();
	if (p_json.is_empty()) {
		return;
	}
	Ref<JSON> json;
	json.instantiate();
	if (json->parse(p_json) != OK || json->get_data().get_type() != Variant::DICTIONARY) {
		return;
	}
	const Dictionary data = json->get_data();
	if (data.has("error") && data["error"].get_type() == Variant::DICTIONARY) {
		const Dictionary err = data["error"];
		if (err.has("code") && (err["code"].get_type() == Variant::INT || err["code"].get_type() == Variant::FLOAT)) {
			r_code = int(double(err["code"]));
		}
		if (err.has("message") && err["message"].get_type() == Variant::STRING) {
			r_message = String(err["message"]).strip_edges();
		}
		return;
	}
	if (data.has("code") && (data["code"].get_type() == Variant::INT || data["code"].get_type() == Variant::FLOAT)) {
		r_code = int(double(data["code"]));
	}
	if (data.has("message") && data["message"].get_type() == Variant::STRING) {
		r_message = String(data["message"]).strip_edges();
	}
}

int AnalyticsHTTP::parse_retry_after_lines(const List<String> &p_headers) {
	for (const String &line : p_headers) {
		const int colon = line.find_char(':');
		if (colon > 0 && line.substr(0, colon).strip_edges().to_lower() == "retry-after") {
			const String val = line.substr(colon + 1).strip_edges();
			if (val.is_valid_int()) {
				return CLAMP(int(val.to_int()), 0, 3600);
			}
		}
	}
	return 0;
}

void AnalyticsHTTP::start(const String &p_endpoint, const String &p_app, const String &p_build, const Vector<uint8_t> &p_body, int p_count, int p_timeout, bool p_verify_tls) {
	mode = MODE_EVENTS;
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

void AnalyticsHTTP::start_delete(const String &p_endpoint, const String &p_app, const Vector<uint8_t> &p_body, int p_timeout, bool p_verify_tls) {
	mode = MODE_DELETE;
	url = delete_endpoint(p_endpoint);
	app = p_app;
	build = String();
	body = p_body;
	count = 1;
	verify_tls = p_verify_tls;
	expires = OS::get_singleton()->get_ticks_msec() + CLAMP(p_timeout, 1, 120) * 1000;
#if defined(THREADS_ENABLED) && !defined(WEB_ENABLED)
	worker.start(run, this);
	if (!worker.is_started()) {
		message = "Could not start telemetry delete request.";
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
		headers.push_back(vformat("User-Agent: BlaziumAnalytics/%s", GODOT_VERSION_FULL_NAME));
#endif
		headers.push_back("X-App-Id: " + app);
		if (mode == MODE_EVENTS && !build.is_empty()) {
			headers.push_back("X-Build-Id: " + build);
		}
		if (client->request(HTTPClient::METHOD_POST, path, headers, body.ptr(), body.size()) != OK) {
			message = "Analytics request failed.";
			return true;
		}
		sent = true;
		body.clear();
		return false;
	}
	if (sent && !headers_read && client->has_response()) {
		headers_read = true;
		response_code = client->get_response_code();
		List<String> resp_headers;
		client->get_response_headers(&resp_headers);
		retry_after_sec = parse_retry_after_lines(resp_headers);
	}
	if (sent && status == HTTPClient::STATUS_BODY) {
		if (response_code == 0) {
			response_code = client->get_response_code(); // Known even if the rest never arrives.
		}
		const Vector<uint8_t> chunk = client->read_response_body_chunk();
		if (reply.size() + chunk.size() > 65536) {
			message = "Analytics response is too large.";
			return true;
		}
		reply.append_array(chunk);
		return false;
	}
	if (response_code == 0 && client->has_response()) {
		response_code = client->get_response_code();
		if (!headers_read) {
			headers_read = true;
			List<String> resp_headers;
			client->get_response_headers(&resp_headers);
			retry_after_sec = parse_retry_after_lines(resp_headers);
		}
	}
	const String reply_text = reply.is_empty() ? String() : String::utf8((const char *)reply.ptr(), reply.size());
	reply_summary = reply_text.left(512);
	if (mode == MODE_DELETE) {
		if (sent && (response_code == 200 || response_code == 202 || response_code == 204) &&
				(status == HTTPClient::STATUS_CONNECTED || status == HTTPClient::STATUS_DISCONNECTED)) {
			accepted = 1;
			return true;
		}
		String err_msg;
		parse_error_body(reply_text, error_code, err_msg);
		if (response_code > 0 && !err_msg.is_empty()) {
			message = vformat("Telemetry delete HTTP %d (%d): %s", response_code, error_code, err_msg);
		} else {
			message = response_code > 0 ? vformat("Telemetry delete HTTP %d.", response_code) : String("Telemetry delete connection lost.");
		}
		return true;
	}
	if (!sent || response_code != 202 || reply.is_empty() || (status != HTTPClient::STATUS_CONNECTED && status != HTTPClient::STATUS_DISCONNECTED)) {
		String err_msg;
		parse_error_body(reply_text, error_code, err_msg);
		if (response_code > 0 && !err_msg.is_empty()) {
			message = error_code > 0 ? vformat("Analytics HTTP %d (%d): %s", response_code, error_code, err_msg) : vformat("Analytics HTTP %d: %s", response_code, err_msg);
		} else {
			message = response_code > 0 ? vformat("Analytics HTTP %d.", response_code) : String("Analytics connection lost.");
		}
		return true;
	}
	accepted = parse_ack(reply_text, count, rejected);
	hints = parse_hints(reply_text);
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
