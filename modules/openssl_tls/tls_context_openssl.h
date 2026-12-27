/**************************************************************************/
/*  tls_context_openssl.h                                                 */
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

#include "core/crypto/crypto.h"
#include "core/object/ref_counted.h"

#ifdef MINGW_ENABLED
// gdscript_tokenizer.h undefines these Windows macros so its token names
// compile. OpenSSL's public headers include winsock2.h, which needs them.
#ifndef VOID
#define VOID void
#endif
#ifndef CONST
#define CONST const
#endif
#ifndef IN
#define IN
#endif
#endif

#include <openssl/ssl.h>

// Blazium glue only. OpenSSL itself stays Apache 2.0. See LICENSE.OpenSSL.txt.
// Group list prefers the TLS 1.3 hybrid and still offers classical groups.
// A leading "*" asks OpenSSL to send that key share.
static constexpr const char *OPENSSL_TLS_GROUPS = "*X25519MLKEM768:*X25519:secp384r1:secp256r1:secp521r1";

class TLSContextOpenSSL : public RefCounted {
	SSL_CTX *ctx = nullptr;
	SSL *ssl = nullptr;

	Error _create(bool p_server, bool p_dtls);
	Error _use_certificate(const String &p_pem);
	Error _use_private_key(const String &p_pem);
	Error _add_trust(const String &p_pem);
	void _set_versions(bool p_dtls);
	static bool _tls13_enabled();

public:
	static void print_error(const char *p_where);

	// Adds each certificate of a PEM text to the store, skips those that cannot be read, and returns how many were added.
	static int add_trusted_certificates(X509_STORE *p_store, const String &p_pem);

	Error init_server(bool p_dtls, const Ref<TLSOptions> &p_options);
	Error init_client(bool p_dtls, const String &p_hostname, const Ref<TLSOptions> &p_options);
	void clear();

	SSL *get_ssl() const { return ssl; }
	SSL_CTX *get_context() const { return ctx; }
	String get_negotiated_group() const;

	~TLSContextOpenSSL();
};
