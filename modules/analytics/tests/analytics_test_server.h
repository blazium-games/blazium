/**************************************************************************/
/*  analytics_test_server.h                                               */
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

#include "core/io/stream_peer_tcp.h"
#include "core/io/tcp_server.h"
#include "core/os/os.h"

// Answers one request with a status such as "403 Forbidden". p_step runs the
// sender for a moment and returns true when the test has seen enough. Without
// that, it waits until the sender has read the answer and hung up. Returns the
// start of the request, or nothing if one of them did not happen.
template <typename Step>
static String analytics_answer_once(const Ref<TCPServer> &p_server, const String &p_status, Step p_step) {
	Ref<StreamPeerTCP> peer;
	String head;
	bool answered = false;
	for (int i = 0; i < 2000; i++) {
		if (p_step()) {
			return answered ? head : String();
		}
		if (peer.is_null() && p_server->is_connection_available()) {
			peer = p_server->take_connection();
		}
		if (peer.is_valid()) {
			peer->poll();
			if (answered && peer->get_status() != StreamPeerTCP::STATUS_CONNECTED) {
				return head;
			}
			const int available = peer->get_available_bytes();
			if (available > 0) {
				Vector<uint8_t> data;
				data.resize(available);
				int received = 0;
				peer->get_partial_data(data.ptrw(), available, received);
				head += String::utf8((const char *)data.ptr(), received);
			}
			if (!answered && head.contains("\r\n\r\n")) {
				const CharString answer = ("HTTP/1.1 " + p_status + "\r\nContent-Type: application/json\r\nContent-Length: 2\r\n\r\n{}").utf8();
				peer->put_data((const uint8_t *)answer.get_data(), answer.length());
				answered = true;
			}
		}
		OS::get_singleton()->delay_usec(5000);
	}
	return String();
}
