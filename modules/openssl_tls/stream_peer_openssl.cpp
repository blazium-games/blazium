/**************************************************************************/
/*  stream_peer_openssl.cpp                                               */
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

#include "stream_peer_openssl.h"

#include "core/io/stream_peer_tcp.h"
#include "core/object/class_db.h"
#include "core/os/os.h"

#include <openssl/bio.h>

BIO_METHOD *StreamPeerOpenSSL::bio_method() {
	static BIO_METHOD *method = nullptr;
	if (method == nullptr) {
		method = BIO_meth_new(BIO_get_new_index() | BIO_TYPE_SOURCE_SINK, "godot-stream");
		BIO_meth_set_write(method, bio_write);
		BIO_meth_set_read(method, bio_read);
		BIO_meth_set_ctrl(method, bio_ctrl);
		BIO_meth_set_create(method, bio_create);
		BIO_meth_set_destroy(method, bio_destroy);
	}
	return method;
}

int StreamPeerOpenSSL::bio_create(BIO *p_bio) {
	BIO_set_init(p_bio, 1);
	return 1;
}

int StreamPeerOpenSSL::bio_destroy(BIO *p_bio) {
	BIO_set_data(p_bio, nullptr);
	BIO_set_init(p_bio, 0);
	return 1;
}

int StreamPeerOpenSSL::bio_read(BIO *p_bio, char *p_buf, int p_len) {
	if (p_buf == nullptr || p_len <= 0) {
		return 0;
	}
	StreamPeerOpenSSL *self = static_cast<StreamPeerOpenSSL *>(BIO_get_data(p_bio));
	if (self == nullptr || self->base.is_null()) {
		return -1;
	}
	int got = 0;
	const Error err = self->base->get_partial_data(reinterpret_cast<uint8_t *>(p_buf), p_len, got);
	if (err != OK) {
		return -1;
	}
	if (got == 0) {
		BIO_set_retry_read(p_bio);
		return -1;
	}
	return got;
}

int StreamPeerOpenSSL::bio_write(BIO *p_bio, const char *p_buf, int p_len) {
	if (p_buf == nullptr || p_len <= 0) {
		return 0;
	}
	StreamPeerOpenSSL *self = static_cast<StreamPeerOpenSSL *>(BIO_get_data(p_bio));
	if (self == nullptr || self->base.is_null()) {
		return -1;
	}
	int sent = 0;
	const Error err = self->base->put_partial_data(reinterpret_cast<const uint8_t *>(p_buf), p_len, sent);
	if (err != OK) {
		return -1;
	}
	if (sent == 0) {
		BIO_set_retry_write(p_bio);
		return -1;
	}
	self->bytes_written += sent;
	return sent;
}

long StreamPeerOpenSSL::bio_ctrl(BIO *p_bio, int p_cmd, long p_num, void *p_ptr) {
	(void)p_bio;
	(void)p_num;
	(void)p_ptr;
	switch (p_cmd) {
		case BIO_CTRL_FLUSH:
			return 1;
		default:
			return 0;
	}
}

void StreamPeerOpenSSL::_attach_bio() {
	BIO *rbio = BIO_new(bio_method());
	BIO *wbio = BIO_new(bio_method());
	BIO_set_data(rbio, this);
	BIO_set_data(wbio, this);
	// Distinct BIOs so SSL_set_bio frees each one. Both talk to the same stream.
	SSL_set_bio(tls_ctx->get_ssl(), rbio, wbio);
}

void StreamPeerOpenSSL::_cleanup() {
	if (tls_ctx.is_valid()) {
		tls_ctx->clear();
	}
	base.unref();
	status = STATUS_DISCONNECTED;
}

Error StreamPeerOpenSSL::_do_handshake() {
	SSL *ssl = tls_ctx->get_ssl();
	ERR_FAIL_NULL_V(ssl, FAILED);
	const int rc = SSL_do_handshake(ssl);
	if (rc == 1) {
		status = STATUS_CONNECTED;
		return OK;
	}
	const int err = SSL_get_error(ssl, rc);
	if (err == SSL_ERROR_WANT_READ || err == SSL_ERROR_WANT_WRITE) {
		return OK;
	}
	const long verify_result = SSL_get_verify_result(ssl);
	if (verify_result == X509_V_ERR_HOSTNAME_MISMATCH) {
		status = STATUS_ERROR_HOSTNAME_MISMATCH;
	} else {
		if (verify_result != X509_V_OK) {
			ERR_PRINT(vformat("OpenSSL certificate verify failed: %s", X509_verify_cert_error_string(verify_result)));
		}
		TLSContextOpenSSL::print_error("SSL_do_handshake");
		status = STATUS_ERROR;
	}
	return FAILED;
}

Error StreamPeerOpenSSL::connect_to_stream(Ref<StreamPeer> p_base, const String &p_common_name, Ref<TLSOptions> p_options) {
	ERR_FAIL_COND_V(p_base.is_null(), ERR_INVALID_PARAMETER);
	base = p_base;
	const Error err = tls_ctx->init_client(false, p_common_name, p_options.is_valid() ? p_options : TLSOptions::client());
	if (err != OK) {
		_cleanup();
		return err;
	}
	_attach_bio();
	status = STATUS_HANDSHAKING;
	if (_do_handshake() != OK) {
		const Status failed = status == STATUS_ERROR_HOSTNAME_MISMATCH ? STATUS_ERROR_HOSTNAME_MISMATCH : STATUS_ERROR;
		_cleanup();
		status = failed;
		return FAILED;
	}
	return OK;
}

Error StreamPeerOpenSSL::accept_stream(Ref<StreamPeer> p_base, Ref<TLSOptions> p_options) {
	ERR_FAIL_COND_V(p_base.is_null(), ERR_INVALID_PARAMETER);
	ERR_FAIL_COND_V(p_options.is_null() || !p_options->is_server(), ERR_INVALID_PARAMETER);
	base = p_base;
	const Error err = tls_ctx->init_server(false, p_options);
	if (err != OK) {
		_cleanup();
		return err;
	}
	_attach_bio();
	status = STATUS_HANDSHAKING;
	if (_do_handshake() != OK) {
		_cleanup();
		status = STATUS_ERROR;
		return FAILED;
	}
	return OK;
}

Error StreamPeerOpenSSL::put_partial_data(const uint8_t *p_data, int p_bytes, int &r_sent) {
	ERR_FAIL_COND_V(status != STATUS_CONNECTED, ERR_UNCONFIGURED);
	r_sent = 0;
	if (p_bytes == 0) {
		return OK;
	}
	const int ret = SSL_write(tls_ctx->get_ssl(), p_data, p_bytes);
	if (ret > 0) {
		r_sent = ret;
		return OK;
	}
	const int err = SSL_get_error(tls_ctx->get_ssl(), ret);
	if (err == SSL_ERROR_WANT_READ || err == SSL_ERROR_WANT_WRITE) {
		return OK;
	}
	if (err == SSL_ERROR_ZERO_RETURN) {
		disconnect_from_stream();
		return ERR_FILE_EOF;
	}
	TLSContextOpenSSL::print_error("SSL_write");
	disconnect_from_stream();
	return ERR_CONNECTION_ERROR;
}

Error StreamPeerOpenSSL::put_data(const uint8_t *p_data, int p_bytes) {
	ERR_FAIL_COND_V(status != STATUS_CONNECTED, ERR_UNCONFIGURED);
	// SSL_write() may only report success after the last byte, so count what reaches the network.
	uint64_t last_written = bytes_written;
	uint64_t last_progress = OS::get_singleton()->get_ticks_msec();
	while (p_bytes > 0) {
		int sent = 0;
		const Error err = put_partial_data(p_data, p_bytes, sent);
		if (err != OK) {
			return err;
		}
		if (sent == 0) {
			// The network buffer is full. Wait for room, but not for a connection that is dead.
			const uint64_t now = OS::get_singleton()->get_ticks_msec();
			if (bytes_written != last_written) {
				last_written = bytes_written;
				last_progress = now;
			} else if (now - last_progress > write_timeout_msec) {
				disconnect_from_stream();
				return ERR_TIMEOUT;
			}
			OS::get_singleton()->delay_usec(1000);
			continue;
		}
		p_data += sent;
		p_bytes -= sent;
	}
	return OK;
}

Error StreamPeerOpenSSL::get_partial_data(uint8_t *p_buffer, int p_bytes, int &r_received) {
	ERR_FAIL_COND_V(status != STATUS_CONNECTED, ERR_UNCONFIGURED);
	r_received = 0;
	if (p_bytes == 0) {
		return OK;
	}
	const int ret = SSL_read(tls_ctx->get_ssl(), p_buffer, p_bytes);
	if (ret > 0) {
		r_received = ret;
		return OK;
	}
	const int err = SSL_get_error(tls_ctx->get_ssl(), ret);
	if (err == SSL_ERROR_WANT_READ || err == SSL_ERROR_WANT_WRITE) {
		return OK;
	}
	if (err == SSL_ERROR_ZERO_RETURN) {
		disconnect_from_stream();
		return ERR_FILE_EOF;
	}
	TLSContextOpenSSL::print_error("SSL_read");
	disconnect_from_stream();
	return ERR_CONNECTION_ERROR;
}

Error StreamPeerOpenSSL::get_data(uint8_t *p_buffer, int p_bytes) {
	ERR_FAIL_COND_V(status != STATUS_CONNECTED, ERR_UNCONFIGURED);
	while (p_bytes > 0) {
		int got = 0;
		const Error err = get_partial_data(p_buffer, p_bytes, got);
		if (err != OK) {
			return err;
		}
		if (got == 0) {
			return ERR_BUSY;
		}
		p_buffer += got;
		p_bytes -= got;
	}
	return OK;
}

void StreamPeerOpenSSL::poll() {
	ERR_FAIL_COND(status != STATUS_CONNECTED && status != STATUS_HANDSHAKING);
	if (status == STATUS_HANDSHAKING) {
		if (_do_handshake() != OK) {
			const Status failed = status;
			_cleanup();
			status = failed == STATUS_ERROR_HOSTNAME_MISMATCH ? STATUS_ERROR_HOSTNAME_MISMATCH : STATUS_ERROR;
		}
		return;
	}
	SSL *ssl = tls_ctx->get_ssl();
	if (SSL_pending(ssl) == 0) {
		uint8_t probe = 0;
		const int ret = SSL_peek(ssl, &probe, 1);
		if (ret <= 0) {
			const int err = SSL_get_error(ssl, ret);
			if (err == SSL_ERROR_WANT_READ || err == SSL_ERROR_WANT_WRITE) {
				// Idle.
			} else if (err == SSL_ERROR_ZERO_RETURN) {
				disconnect_from_stream();
				return;
			} else {
				TLSContextOpenSSL::print_error("SSL_peek poll");
				disconnect_from_stream();
				return;
			}
		}
	}
	Ref<StreamPeerTCP> tcp = base;
	if (tcp.is_valid() && tcp->get_status() != StreamPeerTCP::STATUS_CONNECTED) {
		disconnect_from_stream();
	}
}

int StreamPeerOpenSSL::get_available_bytes() const {
	ERR_FAIL_COND_V(status != STATUS_CONNECTED || tls_ctx.is_null() || tls_ctx->get_ssl() == nullptr, 0);
	return SSL_pending(tls_ctx->get_ssl());
}

StreamPeerTLS::Status StreamPeerOpenSSL::get_status() const {
	return status;
}

Ref<StreamPeer> StreamPeerOpenSSL::get_stream() const {
	return base;
}

String StreamPeerOpenSSL::get_negotiated_group() const {
	if (tls_ctx.is_null()) {
		return String();
	}
	return tls_ctx->get_negotiated_group();
}

void StreamPeerOpenSSL::disconnect_from_stream() {
	if (status != STATUS_CONNECTED && status != STATUS_HANDSHAKING) {
		return;
	}
	if (status == STATUS_CONNECTED && tls_ctx.is_valid() && tls_ctx->get_ssl() != nullptr) {
		SSL_shutdown(tls_ctx->get_ssl());
	}
	_cleanup();
}

StreamPeerOpenSSL::StreamPeerOpenSSL() {
	tls_ctx.instantiate();
}

StreamPeerOpenSSL::~StreamPeerOpenSSL() {
	disconnect_from_stream();
}

StreamPeerTLS *StreamPeerOpenSSL::_create_func(bool p_notify_postinitialize) {
	return static_cast<StreamPeerTLS *>(ClassDB::creator<StreamPeerOpenSSL>(p_notify_postinitialize));
}

void StreamPeerOpenSSL::initialize_tls() {
	_create = _create_func;
}

void StreamPeerOpenSSL::finalize_tls() {
	_create = nullptr;
}
