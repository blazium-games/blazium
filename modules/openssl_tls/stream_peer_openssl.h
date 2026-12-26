/**************************************************************************/
/*  stream_peer_openssl.h                                                 */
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

#include "core/io/stream_peer_tls.h"

class StreamPeerOpenSSL : public StreamPeerTLS {
	Status status = STATUS_DISCONNECTED;
	Ref<StreamPeer> base;
	Ref<TLSContextOpenSSL> tls_ctx;
	uint64_t bytes_written = 0;

	static StreamPeerTLS *_create_func(bool p_notify_postinitialize);
	static BIO_METHOD *bio_method();
	static int bio_read(BIO *p_bio, char *p_buf, int p_len);
	static int bio_write(BIO *p_bio, const char *p_buf, int p_len);
	static long bio_ctrl(BIO *p_bio, int p_cmd, long p_num, void *p_ptr);
	static int bio_create(BIO *p_bio);
	static int bio_destroy(BIO *p_bio);

	void _attach_bio();
	void _cleanup();
	Error _do_handshake();

public:
	// put_data() gives up when the other side takes nothing for this long.
	static inline uint64_t write_timeout_msec = 30000;

	void poll() override;
	Error accept_stream(Ref<StreamPeer> p_base, Ref<TLSOptions> p_options) override;
	Error connect_to_stream(Ref<StreamPeer> p_base, const String &p_common_name, Ref<TLSOptions> p_options) override;
	Status get_status() const override;
	Ref<StreamPeer> get_stream() const override;
	void disconnect_from_stream() override;

	Error put_data(const uint8_t *p_data, int p_bytes) override;
	Error put_partial_data(const uint8_t *p_data, int p_bytes, int &r_sent) override;
	Error get_data(uint8_t *p_buffer, int p_bytes) override;
	Error get_partial_data(uint8_t *p_buffer, int p_bytes, int &r_received) override;
	int get_available_bytes() const override;

	String get_negotiated_group() const;

	static void initialize_tls();
	static void finalize_tls();

	StreamPeerOpenSSL();
	~StreamPeerOpenSSL();
};
