/**************************************************************************/
/*  test_openssl_tls.h                                                  */
/**************************************************************************/
/*                         This file is part of:                          */
/*                             GODOT ENGINE                               */
/*                        https://godotengine.org                         */
/**************************************************************************/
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

#pragma once

#include "modules/openssl_tls/dtls_server_openssl.h"
#include "modules/openssl_tls/packet_peer_openssl_dtls.h"
#include "modules/openssl_tls/stream_peer_openssl.h"

#include "core/crypto/crypto.h"
#include "core/io/ip_address.h"
#include "core/io/packet_peer_udp.h"
#include "core/os/os.h"

#include "tests/test_macros.h"

namespace {
constexpr const char *HYBRID_GROUP = "x25519mlkem768";

class MemoryPipe : public StreamPeer {
	Vector<uint8_t> incoming;
	MemoryPipe *peer = nullptr;
	bool refused_last = false;

public:
	// SLOW takes a little and refuses every second write, like a socket with a full buffer.
	// DEAD takes nothing, like a connection whose other side is gone.
	enum Mode {
		FAST,
		SLOW,
		DEAD,
	};
	Mode mode = FAST;

	void pair_with(MemoryPipe *p_peer) { peer = p_peer; }

	Error put_partial_data(const uint8_t *p_data, int p_bytes, int &r_sent) override {
		r_sent = 0;
		ERR_FAIL_NULL_V(peer, ERR_UNAVAILABLE);
		if (p_bytes <= 0 || mode == DEAD) {
			return OK;
		}
		if (mode == SLOW) {
			refused_last = !refused_last;
			if (refused_last) {
				return OK;
			}
			p_bytes = MIN(p_bytes, 4096);
		}
		const int old = peer->incoming.size();
		peer->incoming.resize(old + p_bytes);
		memcpy(peer->incoming.ptrw() + old, p_data, p_bytes);
		r_sent = p_bytes;
		return OK;
	}

	Error put_data(const uint8_t *p_data, int p_bytes) override {
		int sent = 0;
		return put_partial_data(p_data, p_bytes, sent);
	}

	Error get_partial_data(uint8_t *p_buffer, int p_bytes, int &r_received) override {
		const int count = MIN(p_bytes, incoming.size());
		r_received = count;
		if (count <= 0) {
			return OK;
		}
		memcpy(p_buffer, incoming.ptr(), count);
		Vector<uint8_t> rest;
		rest.resize(incoming.size() - count);
		if (rest.size() > 0) {
			memcpy(rest.ptrw(), incoming.ptr() + count, rest.size());
		}
		incoming = rest;
		return OK;
	}

	Error get_data(uint8_t *p_buffer, int p_bytes) override {
		int got = 0;
		const Error err = get_partial_data(p_buffer, p_bytes, got);
		if (err != OK) {
			return err;
		}
		return got == p_bytes ? OK : ERR_UNAVAILABLE;
	}

	int get_available_bytes() const override { return incoming.size(); }
};

Ref<CryptoKey> make_key() {
	Ref<Crypto> crypto = Crypto::create();
	REQUIRE(crypto.is_valid());
	Ref<CryptoKey> key = crypto->generate_rsa(2048);
	REQUIRE(key.is_valid());
	return key;
}

Ref<X509Certificate> make_cert(const Ref<CryptoKey> &p_key) {
	Ref<Crypto> crypto = Crypto::create();
	Ref<X509Certificate> cert = crypto->generate_self_signed_certificate(p_key, "CN=localhost,O=Blazium,C=US", "20240101000000", "20340101000000");
	REQUIRE(cert.is_valid());
	return cert;
}

bool drive_tls(StreamPeerOpenSSL *p_client, StreamPeerOpenSSL *p_server) {
	for (int i = 0; i < 32; i++) {
		p_client->poll();
		p_server->poll();
		if (p_client->get_status() == StreamPeerTLS::STATUS_CONNECTED && p_server->get_status() == StreamPeerTLS::STATUS_CONNECTED) {
			return true;
		}
		if (p_client->get_status() == StreamPeerTLS::STATUS_ERROR || p_server->get_status() == StreamPeerTLS::STATUS_ERROR || p_client->get_status() == StreamPeerTLS::STATUS_ERROR_HOSTNAME_MISMATCH || p_server->get_status() == StreamPeerTLS::STATUS_ERROR_HOSTNAME_MISMATCH) {
			return false;
		}
	}
	return p_client->get_status() == StreamPeerTLS::STATUS_CONNECTED && p_server->get_status() == StreamPeerTLS::STATUS_CONNECTED;
}
} // namespace

TEST_CASE("[OpenSSL] TLS 1.3 negotiates X25519MLKEM768") {
	const Ref<CryptoKey> key = make_key();
	const Ref<X509Certificate> cert = make_cert(key);
	const Ref<TLSOptions> server_options = TLSOptions::server(key, cert);
	const Ref<TLSOptions> client_options = TLSOptions::client(cert, "localhost");

	Ref<MemoryPipe> client_pipe;
	client_pipe.instantiate();
	Ref<MemoryPipe> server_pipe;
	server_pipe.instantiate();
	client_pipe->pair_with(server_pipe.ptr());
	server_pipe->pair_with(client_pipe.ptr());

	Ref<StreamPeerTLS> client_tls = StreamPeerTLS::create();
	Ref<StreamPeerTLS> server_tls = StreamPeerTLS::create();
	REQUIRE(client_tls.is_valid());
	REQUIRE(server_tls.is_valid());
	StreamPeerOpenSSL *client = static_cast<StreamPeerOpenSSL *>(client_tls.ptr());
	StreamPeerOpenSSL *server = static_cast<StreamPeerOpenSSL *>(server_tls.ptr());

	REQUIRE(client->connect_to_stream(client_pipe, "localhost", client_options) == OK);
	REQUIRE(server->accept_stream(server_pipe, server_options) == OK);
	REQUIRE(drive_tls(client, server));

	CHECK(client->get_negotiated_group().to_lower() == HYBRID_GROUP);
	CHECK(server->get_negotiated_group().to_lower() == HYBRID_GROUP);

	const uint8_t message[] = { 'p', 'i', 'n', 'g' };
	int sent = 0;
	REQUIRE(client->put_partial_data(message, 4, sent) == OK);
	CHECK(sent == 4);
	server->poll();
	CHECK(server->get_available_bytes() == 4);
	uint8_t received[4] = {};
	int got = 0;
	REQUIRE(server->get_partial_data(received, 4, got) == OK);
	CHECK(got == 4);
	CHECK(memcmp(received, message, 4) == 0);
}

TEST_CASE("[OpenSSL] A blocking write waits while the network buffer is full") {
	const Ref<CryptoKey> key = make_key();
	const Ref<X509Certificate> cert = make_cert(key);

	Ref<MemoryPipe> client_pipe;
	client_pipe.instantiate();
	Ref<MemoryPipe> server_pipe;
	server_pipe.instantiate();
	client_pipe->pair_with(server_pipe.ptr());
	server_pipe->pair_with(client_pipe.ptr());

	Ref<StreamPeerTLS> client_tls = StreamPeerTLS::create();
	Ref<StreamPeerTLS> server_tls = StreamPeerTLS::create();
	REQUIRE(client_tls.is_valid());
	REQUIRE(server_tls.is_valid());
	StreamPeerOpenSSL *client = static_cast<StreamPeerOpenSSL *>(client_tls.ptr());
	StreamPeerOpenSSL *server = static_cast<StreamPeerOpenSSL *>(server_tls.ptr());
	REQUIRE(client->connect_to_stream(client_pipe, "localhost", TLSOptions::client(cert, "localhost")) == OK);
	REQUIRE(server->accept_stream(server_pipe, TLSOptions::server(key, cert)) == OK);
	REQUIRE(drive_tls(client, server));

	// About the size of a crash dump, and larger than the buffer of a socket.
	Vector<uint8_t> message;
	message.resize(240000);
	for (int i = 0; i < message.size(); i++) {
		message.write[i] = uint8_t((i * 31 + i / 256) & 0xff);
	}
	// The whole message takes longer than the limit, which only counts time without progress.
	const uint64_t old_timeout = StreamPeerOpenSSL::write_timeout_msec;
	StreamPeerOpenSSL::write_timeout_msec = 40;
	client_pipe->mode = MemoryPipe::SLOW;
	const Error err = client->put_data(message.ptr(), message.size());
	StreamPeerOpenSSL::write_timeout_msec = old_timeout;
	REQUIRE(err == OK);

	Vector<uint8_t> received;
	received.resize(message.size());
	int total = 0;
	for (int i = 0; i < 1000 && total < received.size(); i++) {
		server->poll();
		int got = 0;
		REQUIRE(server->get_partial_data(received.ptrw() + total, received.size() - total, got) == OK);
		total += got;
	}
	CHECK(total == message.size());
	CHECK(received == message);
}

TEST_CASE("[OpenSSL] A blocking write ends when the other side takes nothing") {
	const Ref<CryptoKey> key = make_key();
	const Ref<X509Certificate> cert = make_cert(key);

	Ref<MemoryPipe> client_pipe;
	client_pipe.instantiate();
	Ref<MemoryPipe> server_pipe;
	server_pipe.instantiate();
	client_pipe->pair_with(server_pipe.ptr());
	server_pipe->pair_with(client_pipe.ptr());

	Ref<StreamPeerTLS> client_tls = StreamPeerTLS::create();
	Ref<StreamPeerTLS> server_tls = StreamPeerTLS::create();
	REQUIRE(client_tls.is_valid());
	REQUIRE(server_tls.is_valid());
	StreamPeerOpenSSL *client = static_cast<StreamPeerOpenSSL *>(client_tls.ptr());
	StreamPeerOpenSSL *server = static_cast<StreamPeerOpenSSL *>(server_tls.ptr());
	REQUIRE(client->connect_to_stream(client_pipe, "localhost", TLSOptions::client(cert, "localhost")) == OK);
	REQUIRE(server->accept_stream(server_pipe, TLSOptions::server(key, cert)) == OK);
	REQUIRE(drive_tls(client, server));

	Vector<uint8_t> message;
	message.resize(240000);
	memset(message.ptrw(), 65, message.size());
	const uint64_t old_timeout = StreamPeerOpenSSL::write_timeout_msec;
	StreamPeerOpenSSL::write_timeout_msec = 50;
	client_pipe->mode = MemoryPipe::DEAD;
	const uint64_t start = OS::get_singleton()->get_ticks_msec();
	const Error err = client->put_data(message.ptr(), message.size());
	StreamPeerOpenSSL::write_timeout_msec = old_timeout;
	CHECK(err == ERR_TIMEOUT);
	CHECK(OS::get_singleton()->get_ticks_msec() - start < 5000);
	CHECK(client->get_status() == StreamPeerTLS::STATUS_DISCONNECTED);
}

TEST_CASE("[OpenSSL] DTLS negotiates X25519MLKEM768") {
	const Ref<CryptoKey> key = make_key();
	const Ref<X509Certificate> cert = make_cert(key);
	const Ref<TLSOptions> server_options = TLSOptions::server(key, cert);
	const Ref<TLSOptions> client_options = TLSOptions::client(cert, "localhost");

	Ref<PacketPeerUDP> client_udp;
	client_udp.instantiate();
	Ref<PacketPeerUDP> server_udp;
	server_udp.instantiate();
	const IPAddress localhost("127.0.0.1");
	REQUIRE(client_udp->bind(0, localhost) == OK);
	REQUIRE(server_udp->bind(0, localhost) == OK);
	REQUIRE(client_udp->get_local_port() > 0);
	REQUIRE(server_udp->get_local_port() > 0);
	REQUIRE(client_udp->connect_to_host(localhost, server_udp->get_local_port()) == OK);
	REQUIRE(server_udp->connect_to_host(localhost, client_udp->get_local_port()) == OK);
	client_udp->set_blocking_mode(false);
	server_udp->set_blocking_mode(false);

	Ref<DTLSServer> dtls_server = DTLSServer::create();
	REQUIRE(dtls_server.is_valid());
	REQUIRE(dtls_server->setup(server_options) == OK);
	Ref<PacketPeerDTLS> server_peer = dtls_server->take_connection(server_udp);
	REQUIRE(server_peer.is_valid());

	Ref<PacketPeerDTLS> client_peer = PacketPeerDTLS::create();
	REQUIRE(client_peer.is_valid());
	REQUIRE(client_peer->connect_to_peer(client_udp, "localhost", client_options) == OK);

	PacketPeerOpenSSLDTLS *client = static_cast<PacketPeerOpenSSLDTLS *>(client_peer.ptr());
	PacketPeerOpenSSLDTLS *server = static_cast<PacketPeerOpenSSLDTLS *>(server_peer.ptr());

	bool connected = false;
	for (int i = 0; i < 50; i++) {
		client->poll();
		server->poll();
		if (client->get_status() == PacketPeerDTLS::STATUS_CONNECTED && server->get_status() == PacketPeerDTLS::STATUS_CONNECTED) {
			connected = true;
			break;
		}
		if (client->get_status() >= PacketPeerDTLS::STATUS_ERROR || server->get_status() >= PacketPeerDTLS::STATUS_ERROR) {
			break;
		}
		OS::get_singleton()->delay_usec(20000);
	}
	REQUIRE(connected);
	CHECK(client->get_negotiated_group().to_lower() == HYBRID_GROUP);
	CHECK(server->get_negotiated_group().to_lower() == HYBRID_GROUP);

	const uint8_t message[] = { 'd', 't', 'l', 's' };
	REQUIRE(client->put_packet(message, 4) == OK);
	const uint8_t *received = nullptr;
	int got = 0;
	for (int i = 0; i < 20 && server->get_available_packet_count() == 0; i++) {
		server->poll();
		if (server->get_available_packet_count() == 0) {
			OS::get_singleton()->delay_usec(10000);
		}
	}
	REQUIRE(server->get_available_packet_count() == 1);
	REQUIRE(server->get_packet(&received, got) == OK);
	CHECK(got == 4);
	CHECK(memcmp(received, message, 4) == 0);
}
