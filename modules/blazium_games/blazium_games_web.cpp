/**************************************************************************/
/*  blazium_games_web.cpp                                                 */
/**************************************************************************/
/*                         This file is part of:                          */
/*                            BLAZIUM ENGINE                              */
/*                          https://blazium.app                           */
/**************************************************************************/
/* Copyright (c) 2024-present Blazium Engine contributors.                */
/* Copyright (c) 2014-present Godot Engine contributors (see AUTHORS.md). */
/* Copyright (c) 2007-2014 Juan Linietsky, Ariel Manzur.                  */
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

#include "blazium_games_web.h"

#include "core/config/project_settings.h"
#include "core/io/json.h"

#ifdef WEB_ENABLED
#include "platform/web/api/javascript_bridge_singleton.h"
#endif

#ifdef WEB_ENABLED

void BlaziumGamesWeb::set_fake_host(FakeHost, const String &) {
}

bool BlaziumGamesWeb::active() {
	return true;
}

#else

static BlaziumGamesWeb::FakeHost fake_host = nullptr;
static String fake_version;

void BlaziumGamesWeb::set_fake_host(FakeHost p_host, const String &p_version) {
	fake_host = p_host;
	fake_version = p_version;
}

bool BlaziumGamesWeb::active() {
	return fake_host != nullptr;
}

#endif

Dictionary BlaziumGamesWeb::refused(const String &p_code) {
	Dictionary error;
	error["code"] = p_code;
	error["message"] = p_code;
	error["retryable"] = false;
	Dictionary out;
	out["ok"] = false;
	out["error"] = error;
	out["code"] = p_code;
	return out;
}

#ifdef WEB_ENABLED

static String web_quote(const String &p_text) {
	String out = p_text;
	out = out.replace("\\", "\\\\");
	out = out.replace("'", "\\'");
	out = out.replace("\r", "");
	out = out.replace("\n", "\\n");
	return out;
}

// A JSON string is also a JavaScript string, apart from two line separators.
static String script_text(const String &p_text) {
	return JSON::stringify(p_text).replace(String::chr(0x2028), "\\u2028").replace(String::chr(0x2029), "\\u2029");
}

static Variant web_eval(const String &p_code) {
	JavaScriptBridge *bridge = JavaScriptBridge::get_singleton();
	if (bridge == nullptr) {
		return Variant();
	}
	return bridge->eval(p_code, true);
}

bool BlaziumGamesWeb::host_present() {
	Variant present = web_eval("(typeof window !== 'undefined' && !!window.Blazium)");
	return present.operator bool();
}

String BlaziumGamesWeb::host_version() {
	const Variant version = web_eval("(window.Blazium&&typeof window.Blazium.version==='string'?window.Blazium.version:'')");
	return version.get_type() == Variant::STRING ? String(version) : String();
}

static Dictionary parse_reply(const String &p_raw) {
	Variant parsed = JSON::parse_string(p_raw);
	if (parsed.get_type() != Variant::DICTIONARY) {
		return BlaziumGamesWeb::refused("NO_HOST");
	}
	Dictionary out = parsed;
	Variant err = out.get("error", Variant());
	if (err.get_type() == Variant::DICTIONARY) {
		Dictionary error = err;
		if (!out.has("code")) {
			out["code"] = error.get("code", String("FailedGeneric"));
		}
	}
	return out;
}

Dictionary BlaziumGamesWeb::call_method(const String &p_method, const String &p_params_json) {
	if (!host_present()) {
		return refused("NO_HOST");
	}
	const String code = String("(function(){var done=null;var sync=false;window.Blazium.godotCall('") + web_quote(p_method) + "','" + web_quote(p_params_json) + "',function(v){done=v;sync=true;});if(!sync){return JSON.stringify({ok:false,error:{code:'TIMEOUT',message:'the host did not answer',retryable:true}});}if(typeof done==='string'){return done;}try{return JSON.stringify(done);}catch(e){return JSON.stringify({ok:false,error:{code:'SERVER_ERROR',message:'bad host reply',retryable:false}});}})()";
	Variant value = web_eval(code);
	if (value.get_type() != Variant::STRING) {
		return refused("NO_HOST");
	}
	return parse_reply(value);
}

int BlaziumGamesWeb::start_call(const String &p_method, const String &p_params_json) {
	if (!host_present()) {
		return 0;
	}
	// The JSON text is quoted a second time, so it stays plain text inside the script.
	const String code = String("(function(){var c=window.__blaziumCalls||(window.__blaziumCalls={next:1,done:{}});var id=c.next++;window.Blazium.godotCall(") + script_text(p_method) + "," + script_text(p_params_json) + ",function(v){try{c.done[id]=typeof v==='string'?v:JSON.stringify(v);}catch(e){c.done[id]='{\"ok\":false,\"code\":\"SERVER_ERROR\"}';}});return id;})()";
	const Variant value = web_eval(code);
	return value.is_num() ? int(value) : 0;
}

bool BlaziumGamesWeb::take_reply(int p_id, Dictionary &r_reply) {
	const Variant value = web_eval("(function(){var c=window.__blaziumCalls;if(!c||!(" + itos(p_id) + " in c.done)){return '';}var v=c.done[" + itos(p_id) + "];delete c.done[" + itos(p_id) + "];return String(v);})()");
	const String text = value.get_type() == Variant::STRING ? String(value) : String();
	if (text.is_empty()) {
		return false;
	}
	r_reply = parse_reply(text);
	return true;
}

static String token_url() {
	String discord;
	ProjectSettings *settings = ProjectSettings::get_singleton();
	if (settings != nullptr && settings->has_setting("blazium/discord/application_id")) {
		discord = settings->get_setting("blazium/discord/application_id");
		discord = discord.strip_edges();
	}
	if (!discord.is_empty()) {
		return "https://" + discord + ".discordsays.com/.proxy/blazium/token";
	}
	Variant origin = web_eval("(typeof window !== 'undefined' && window.location ? window.location.origin : '')");
	const String text = origin.operator String();
	if (!text.begins_with("https://")) {
		return String();
	}
	return text + "/blazium/token";
}

Dictionary BlaziumGamesWeb::request_token(const String &p_audience) {
	const String want = p_audience.to_lower().strip_edges();
	if (want != "sapi" && want != "lobby" && want != "events") {
		return refused("bad_audience");
	}
	if (!host_present()) {
		return refused("NO_HOST");
	}
	const String url = token_url();
	if (url.is_empty()) {
		return refused("NO_HOST");
	}
	const String code = String("(function(){var xhr=new XMLHttpRequest();xhr.open('POST','") + web_quote(url) + "',false);xhr.setRequestHeader('Content-Type','application/json');try{xhr.send('{\"audience\":\"" + web_quote(want) + "\"}');}catch(e){return JSON.stringify({ok:false,error:{code:'NETWORK',message:'the token request could not be sent',retryable:true}});}if(xhr.status<200||xhr.status>=300){return JSON.stringify({ok:false,error:{code:'http_'+xhr.status,message:'the token was refused',retryable:xhr.status>=500},status:xhr.status});}return xhr.responseText;})()";
	Variant value = web_eval(code);
	if (value.get_type() != Variant::STRING) {
		return refused("NO_HOST");
	}
	return parse_reply(value);
}

static Dictionary auth_state() {
	return BlaziumGamesWeb::call_method("auth.getState", "{}");
}

String BlaziumGamesWeb::auth_string(const String &p_field) {
	Dictionary state = auth_state();
	Variant data = state.get("data", state);
	if (data.get_type() == Variant::DICTIONARY) {
		Dictionary body = data;
		return body.get(p_field, String());
	}
	return String();
}

bool BlaziumGamesWeb::auth_flag(const String &p_field) {
	Dictionary state = auth_state();
	Variant data = state.get("data", state);
	if (data.get_type() == Variant::DICTIONARY) {
		Dictionary body = data;
		return body.get(p_field, false);
	}
	return false;
}

#else

bool BlaziumGamesWeb::host_present() {
	return fake_host != nullptr;
}

String BlaziumGamesWeb::host_version() {
	return fake_version;
}

Dictionary BlaziumGamesWeb::call_method(const String &, const String &) {
	return refused("NO_HOST");
}

int BlaziumGamesWeb::start_call(const String &p_method, const String &p_params_json) {
	return fake_host != nullptr ? fake_host(p_method, p_params_json) : 0;
}

bool BlaziumGamesWeb::take_reply(int, Dictionary &) {
	return false;
}

Dictionary BlaziumGamesWeb::request_token(const String &) {
	return refused("NO_HOST");
}

String BlaziumGamesWeb::auth_string(const String &) {
	return String();
}

bool BlaziumGamesWeb::auth_flag(const String &) {
	return false;
}

#endif
