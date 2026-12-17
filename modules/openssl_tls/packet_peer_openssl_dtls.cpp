/**************************************************************************/
/*  packet_peer_openssl_dtls.cpp                                          */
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

#include "packet_peer_openssl_dtls.h"

#include "core/object/class_db.h"

#include <string.h>
// Windows receives struct timeval from winsock2.h via the OpenSSL headers.
#ifndef _WIN32
#include <sys/time.h>
#endif

BIO_METHOD *PacketPeerOpenSSLDTLS::bio_method() {
	static BIO_METHOD *method = nullptr;
	if (method == nullptr) {
		method = BIO_meth_new(BIO_get_new_index() | BIO_TYPE_SOURCE_SINK, "godot-dgram");
		BIO_meth_set_write(method, bio_write);
		BIO_meth_set_read(method, bio_read);
		BIO_meth_set_ctrl(method, bio_ctrl);
		BIO_meth_set_create(method, bio_create);
		BIO_meth_set_destroy(method, bio_destroy);
	}
	return method;
}

int PacketPeerOpenSSLDTLS::bio_create(BIO *p_bio) {
	BIO_set_init(p_bio, 1);
	return 1;
}

int PacketPeerOpenSSLDTLS::bio_destroy(BIO *p_bio) {
	BIO_set_data(p_bio, nullptr);
	BIO_set_init(p_bio, 0);
	return 1;
}

int PacketPeerOpenSSLDTLS::bio_read(BIO *p_bio, char *p_buf, int p_len) {
	if (p_buf == nullptr || p_len <= 0) {
		return 0;
	}
	PacketPeerOpenSSLDTLS *self = static_cast<PacketPeerOpenSSLDTLS *>(BIO_get_data(p_bio));
	if (self == nullptr || self->base.is_null()) {
		return -1;
	}
	if (self->base->get_available_packet_count() <= 0) {
		BIO_set_retry_read(p_bio);
		return -1;
	}
	const uint8_t *packet = nullptr;
	int packet_size = 0;
	const Error err = self->base->get_packet(&packet, packet_size);
	if (err != OK || packet == nullptr || packet_size <= 0) {
		BIO_set_retry_read(p_bio);
		return -1;
	}
	if (packet_size > p_len) {
		return -1;
	}
	memcpy(p_buf, packet, packet_size);
	return packet_size;
}

int PacketPeerOpenSSLDTLS::bio_write(BIO *p_bio, const char *p_buf, int p_len) {
	if (p_buf == nullptr || p_len <= 0) {
		return 0;
	}
	PacketPeerOpenSSLDTLS *self = static_cast<PacketPeerOpenSSLDTLS *>(BIO_get_data(p_bio));
	if (self == nullptr || self->base.is_null()) {
		return -1;
	}
	const Error err = self->base->put_packet(reinterpret_cast<const uint8_t *>(p_buf), p_len);
	if (err != OK) {
		BIO_set_retry_write(p_bio);
		return -1;
	}
	return p_len;
}

long PacketPeerOpenSSLDTLS::bio_ctrl(BIO *p_bio, int p_cmd, long p_num, void *p_ptr) {
	(void)p_bio;
	(void)p_num;
	(void)p_ptr;
	switch (p_cmd) {
		case BIO_CTRL_FLUSH:
		case BIO_CTRL_DGRAM_SET_MTU:
		case BIO_CTRL_DGRAM_SET_NEXT_TIMEOUT:
			return 1;
		case BIO_CTRL_DGRAM_QUERY_MTU:
			return 1400;
		case BIO_CTRL_DGRAM_GET_MTU_OVERHEAD:
			return 48;
		default:
			return 0;
	}
}

void PacketPeerOpenSSLDTLS::_attach_bio() {
	BIO *rbio = BIO_new(bio_method());
	BIO *wbio = BIO_new(bio_method());
	BIO_set_data(rbio, this);
	BIO_set_data(wbio, this);
	SSL_set_bio(tls_ctx->get_ssl(), rbio, wbio);
}

void PacketPeerOpenSSLDTLS::_cleanup() {
	if (tls_ctx.is_valid()) {
		tls_ctx->clear();
	}
	base.unref();
	status = STATUS_DISCONNECTED;
}

void PacketPeerOpenSSLDTLS::_pump_timeout() {
	if (tls_ctx.is_null() || tls_ctx->get_ssl() == nullptr) {
		return;
	}
	struct timeval tv;
	if (DTLSv1_get_timeout(tls_ctx->get_ssl(), &tv) == 1 && tv.tv_sec == 0 && tv.tv_usec == 0) {
		DTLSv1_handle_timeout(tls_ctx->get_ssl());
	}
}

Error PacketPeerOpenSSLDTLS::_do_handshake() {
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
		TLSContextOpenSSL::print_error("DTLS handshake");
		status = STATUS_ERROR;
	}
	return FAILED;
}

Error PacketPeerOpenSSLDTLS::connect_to_peer(Ref<PacketPeerUDP> p_base, const String &p_hostname, Ref<TLSOptions> p_options) {
	ERR_FAIL_COND_V(p_base.is_null() || !p_base->is_socket_connected(), ERR_INVALID_PARAMETER);
	base = p_base;
	base->set_blocking_mode(false);
	const Error err = tls_ctx->init_client(true, p_hostname, p_options.is_valid() ? p_options : TLSOptions::client());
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

Error PacketPeerOpenSSLDTLS::accept_peer(Ref<PacketPeerUDP> p_base, Ref<TLSOptions> p_options) {
	ERR_FAIL_COND_V(p_base.is_null() || !p_base->is_socket_connected(), ERR_INVALID_PARAMETER);
	ERR_FAIL_COND_V(p_options.is_null() || !p_options->is_server(), ERR_INVALID_PARAMETER);
	base = p_base;
	base->set_blocking_mode(false);
	const Error err = tls_ctx->init_server(true, p_options);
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

Error PacketPeerOpenSSLDTLS::put_packet(const uint8_t *p_buffer, int p_buffer_size) {
	ERR_FAIL_COND_V(status != STATUS_CONNECTED, ERR_UNCONFIGURED);
	if (p_buffer_size == 0) {
		return OK;
	}
	const int ret = SSL_write(tls_ctx->get_ssl(), p_buffer, p_buffer_size);
	if (ret > 0) {
		return OK;
	}
	const int err = SSL_get_error(tls_ctx->get_ssl(), ret);
	if (err == SSL_ERROR_WANT_READ || err == SSL_ERROR_WANT_WRITE) {
		return ERR_BUSY;
	}
	TLSContextOpenSSL::print_error("DTLS write");
	_cleanup();
	status = STATUS_ERROR;
	return ERR_CONNECTION_ERROR;
}

Error PacketPeerOpenSSLDTLS::get_packet(const uint8_t **r_buffer, int &r_buffer_size) {
	ERR_FAIL_COND_V(status != STATUS_CONNECTED, ERR_UNCONFIGURED);
	r_buffer_size = 0;
	const int ret = SSL_read(tls_ctx->get_ssl(), packet_buffer, PACKET_BUFFER_SIZE);
	if (ret > 0) {
		*r_buffer = packet_buffer;
		r_buffer_size = ret;
		return OK;
	}
	const int err = SSL_get_error(tls_ctx->get_ssl(), ret);
	if (err == SSL_ERROR_WANT_READ || err == SSL_ERROR_WANT_WRITE) {
		return ERR_UNAVAILABLE;
	}
	if (err == SSL_ERROR_ZERO_RETURN) {
		disconnect_from_peer();
		return ERR_FILE_EOF;
	}
	TLSContextOpenSSL::print_error("DTLS read");
	_cleanup();
	status = STATUS_ERROR;
	return ERR_CONNECTION_ERROR;
}

void PacketPeerOpenSSLDTLS::poll() {
	if (status == STATUS_HANDSHAKING) {
		if (_do_handshake() != OK) {
			const Status failed = status;
			_cleanup();
			status = failed == STATUS_ERROR_HOSTNAME_MISMATCH ? STATUS_ERROR_HOSTNAME_MISMATCH : STATUS_ERROR;
			return;
		}
		if (status == STATUS_HANDSHAKING) {
			_pump_timeout();
		}
		return;
	}
	if (status != STATUS_CONNECTED) {
		return;
	}
	_pump_timeout();
	SSL *ssl = tls_ctx->get_ssl();
	if (ssl != nullptr && SSL_pending(ssl) == 0) {
		uint8_t probe = 0;
		const int ret = SSL_peek(ssl, &probe, 1);
		if (ret <= 0) {
			const int err = SSL_get_error(ssl, ret);
			if (err == SSL_ERROR_WANT_READ || err == SSL_ERROR_WANT_WRITE) {
				// Idle.
			} else if (err == SSL_ERROR_ZERO_RETURN) {
				disconnect_from_peer();
			} else {
				TLSContextOpenSSL::print_error("DTLS poll");
				_cleanup();
				status = STATUS_ERROR;
			}
		}
	}
}

int PacketPeerOpenSSLDTLS::get_available_packet_count() const {
	ERR_FAIL_COND_V(status != STATUS_CONNECTED || tls_ctx.is_null() || tls_ctx->get_ssl() == nullptr, 0);
	return SSL_pending(tls_ctx->get_ssl()) > 0 ? 1 : 0;
}

int PacketPeerOpenSSLDTLS::get_max_packet_size() const {
	return 488;
}

PacketPeerDTLS::Status PacketPeerOpenSSLDTLS::get_status() const {
	return status;
}

String PacketPeerOpenSSLDTLS::get_negotiated_group() const {
	if (tls_ctx.is_null()) {
		return String();
	}
	return tls_ctx->get_negotiated_group();
}

void PacketPeerOpenSSLDTLS::disconnect_from_peer() {
	if (status != STATUS_CONNECTED && status != STATUS_HANDSHAKING) {
		return;
	}
	if (status == STATUS_CONNECTED && tls_ctx.is_valid() && tls_ctx->get_ssl() != nullptr) {
		SSL_shutdown(tls_ctx->get_ssl());
	}
	_cleanup();
}

PacketPeerOpenSSLDTLS::PacketPeerOpenSSLDTLS() {
	tls_ctx.instantiate();
}

PacketPeerOpenSSLDTLS::~PacketPeerOpenSSLDTLS() {
	disconnect_from_peer();
}

PacketPeerDTLS *PacketPeerOpenSSLDTLS::_create_func(bool p_notify_postinitialize) {
	return static_cast<PacketPeerDTLS *>(ClassDB::creator<PacketPeerOpenSSLDTLS>(p_notify_postinitialize));
}

void PacketPeerOpenSSLDTLS::initialize_dtls() {
	_create = _create_func;
	available = true;
}

void PacketPeerOpenSSLDTLS::finalize_dtls() {
	_create = nullptr;
	available = false;
}
