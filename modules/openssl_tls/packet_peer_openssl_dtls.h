/**************************************************************************/
/*  packet_peer_openssl_dtls.h                                            */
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

#include "tls_context_openssl.h"

#include "core/io/packet_peer_dtls.h"

class PacketPeerOpenSSLDTLS : public PacketPeerDTLS {
	enum {
		PACKET_BUFFER_SIZE = 65536,
	};

	uint8_t packet_buffer[PACKET_BUFFER_SIZE];
	Status status = STATUS_DISCONNECTED;
	Ref<PacketPeerUDP> base;
	Ref<TLSContextOpenSSL> tls_ctx;

	static PacketPeerDTLS *_create_func(bool p_notify_postinitialize);
	static BIO_METHOD *bio_method();
	static int bio_read(BIO *p_bio, char *p_buf, int p_len);
	static int bio_write(BIO *p_bio, const char *p_buf, int p_len);
	static long bio_ctrl(BIO *p_bio, int p_cmd, long p_num, void *p_ptr);
	static int bio_create(BIO *p_bio);
	static int bio_destroy(BIO *p_bio);

	void _attach_bio();
	void _cleanup();
	void _pump_timeout();
	Error _do_handshake();

public:
	void poll() override;
	Error connect_to_peer(Ref<PacketPeerUDP> p_base, const String &p_hostname, Ref<TLSOptions> p_options = Ref<TLSOptions>()) override;
	Error accept_peer(Ref<PacketPeerUDP> p_base, Ref<TLSOptions> p_options);
	void disconnect_from_peer() override;
	Status get_status() const override;

	Error get_packet(const uint8_t **r_buffer, int &r_buffer_size) override;
	Error put_packet(const uint8_t *p_buffer, int p_buffer_size) override;
	int get_available_packet_count() const override;
	int get_max_packet_size() const override;

	String get_negotiated_group() const;

	static void initialize_dtls();
	static void finalize_dtls();

	PacketPeerOpenSSLDTLS();
	~PacketPeerOpenSSLDTLS();
};
