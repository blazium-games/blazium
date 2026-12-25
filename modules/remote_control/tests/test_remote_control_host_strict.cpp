/**************************************************************************/
/*  test_remote_control_host_strict.cpp                                   */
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

#include "test_remote_control_host_strict.h"

#ifdef TESTS_ENABLED

#include "../remote_control_server.h"

#include "tests/test_macros.h"

void test_remote_control_host_strict() {
	CHECK(RemoteControlServer::is_allowed_origin_string("http://127.0.0.1"));
	CHECK(RemoteControlServer::is_allowed_origin_string("http://127.0.0.1:39220"));
	CHECK(RemoteControlServer::is_allowed_origin_string("http://localhost"));
	CHECK(RemoteControlServer::is_allowed_origin_string("http://localhost:8080"));
	CHECK(RemoteControlServer::is_allowed_origin_string("http://[::1]"));
	CHECK(RemoteControlServer::is_allowed_origin_string("https://127.0.0.1"));

	CHECK(!RemoteControlServer::is_allowed_origin_string("http://127.0.0.1.evil"));
	CHECK(!RemoteControlServer::is_allowed_origin_string("http://localhost.attacker"));
	CHECK(!RemoteControlServer::is_allowed_origin_string("http://[::1]evil"));
	CHECK(!RemoteControlServer::is_allowed_origin_string("ftp://127.0.0.1"));
	CHECK(!RemoteControlServer::is_allowed_origin_string("http://127.0.0.1/path"));
	CHECK(!RemoteControlServer::is_allowed_origin_string("http://user@127.0.0.1"));

	CHECK(RemoteControlServer::is_allowed_host_header("127.0.0.1:39220", 39220));
	CHECK(RemoteControlServer::is_allowed_host_header("localhost:39220", 39220));
	CHECK(RemoteControlServer::is_allowed_host_header("LOCALHOST:39220", 39220));
	CHECK(RemoteControlServer::is_allowed_host_header("[::1]:39220", 39220));
	CHECK(RemoteControlServer::is_allowed_host_header("127.0.0.1", 80));
	CHECK(RemoteControlServer::is_allowed_host_header("127.0.0.1:39220", 0));

	CHECK(!RemoteControlServer::is_allowed_host_header("evil.com:39220", 39220));
	CHECK(!RemoteControlServer::is_allowed_host_header("rebind.attacker.net", 39220));
	CHECK(!RemoteControlServer::is_allowed_host_header("127.0.0.1:39221", 39220));
	CHECK(!RemoteControlServer::is_allowed_host_header("127.0.0.1", 39220));
	CHECK(!RemoteControlServer::is_allowed_host_header("127.0.0.1:", 39220));
	CHECK(!RemoteControlServer::is_allowed_host_header("127.0.0.1:abc", 39220));
	CHECK(!RemoteControlServer::is_allowed_host_header("127.0.0.1:99999", 0));
	CHECK(!RemoteControlServer::is_allowed_host_header("[::2]:39220", 39220));
	CHECK(!RemoteControlServer::is_allowed_host_header("[::1", 39220));
	CHECK(!RemoteControlServer::is_allowed_host_header("[::1]evil", 39220));
	CHECK(!RemoteControlServer::is_allowed_host_header("user@127.0.0.1:39220", 39220));
	CHECK(!RemoteControlServer::is_allowed_host_header("127.0.0.1:39220/x", 39220));
	CHECK(!RemoteControlServer::is_allowed_host_header("127.0.0.1:1:2", 39220));
	CHECK(!RemoteControlServer::is_allowed_host_header("localhost.:39220", 39220));
	CHECK(!RemoteControlServer::is_allowed_host_header("", 39220));
}

#endif
