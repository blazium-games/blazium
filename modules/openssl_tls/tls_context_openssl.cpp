/**************************************************************************/
/*  tls_context_openssl.cpp                                               */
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

#include "tls_context_openssl.h"

#include "core/config/engine.h"
#include "core/config/project_settings.h"
#include "core/os/mutex.h"
#include "core/os/os.h"
#include "core/templates/hash_set.h"

#include "modules/mbedtls/crypto_mbedtls.h"

#ifdef TOOLS_ENABLED
#include "editor/settings/editor_settings.h"
#endif

#include <openssl/err.h>
#include <openssl/pem.h>
#include <openssl/x509.h>
#include <openssl/x509v3.h>

#if OPENSSL_VERSION_MAJOR < 4 || (OPENSSL_VERSION_MAJOR == 4 && OPENSSL_VERSION_MINOR < 1)
#error "OpenSSL 4.1.0 or newer is required for X25519MLKEM768 on TLS 1.3 and DTLS 1.3."
#endif

void TLSContextOpenSSL::print_error(const char *p_where) {
	ERR_print_errors_fp(stderr);
	ERR_clear_error();
	ERR_PRINT(vformat("OpenSSL error in %s", p_where));
}

bool TLSContextOpenSSL::_tls13_enabled() {
#ifdef TOOLS_ENABLED
	if (Engine::get_singleton() && Engine::get_singleton()->is_editor_hint() && EditorSettings::get_singleton()) {
		return EditorSettings::get_singleton()->get_setting("network/tls/enable_tls_v1.3").operator bool();
	}
#endif
	return GLOBAL_GET("network/tls/enable_tls_v1.3").operator bool();
}

Error TLSContextOpenSSL::_create(bool p_server, bool p_dtls) {
	ERR_FAIL_COND_V_MSG(ctx != nullptr, ERR_ALREADY_IN_USE, "OpenSSL context is already active.");

	static bool library_ready = false;
	if (!library_ready) {
		OPENSSL_init_ssl(OPENSSL_INIT_LOAD_SSL_STRINGS | OPENSSL_INIT_LOAD_CRYPTO_STRINGS, nullptr);
		library_ready = true;
	}

	const SSL_METHOD *method = p_dtls ? DTLS_method() : TLS_method();
	ctx = SSL_CTX_new(method);
	ERR_FAIL_NULL_V_MSG(ctx, FAILED, "SSL_CTX_new failed.");

	// Leave the library security level (2) alone so existing RSA-2048 leaves
	// still verify. This does not change certificate algorithms.
	if (SSL_CTX_set1_groups_list(ctx, OPENSSL_TLS_GROUPS) != 1) {
		print_error("SSL_CTX_set1_groups_list");
		clear();
		ERR_FAIL_V_MSG(FAILED, "OpenSSL rejected the X25519MLKEM768 group list.");
	}

	_set_versions(p_dtls);

	ssl = SSL_new(ctx);
	if (ssl == nullptr) {
		print_error("SSL_new");
		clear();
		ERR_FAIL_V_MSG(FAILED, "SSL_new failed.");
	}
	if (p_server) {
		SSL_set_accept_state(ssl);
	} else {
		SSL_set_connect_state(ssl);
	}
	SSL_set_mode(ssl, SSL_MODE_ENABLE_PARTIAL_WRITE | SSL_MODE_ACCEPT_MOVING_WRITE_BUFFER);
	if (p_dtls) {
		SSL_set_read_ahead(ssl, 1);
		SSL_set_options(ssl, SSL_OP_NO_QUERY_MTU);
		SSL_set_mtu(ssl, 1400);
	}
	return OK;
}

void TLSContextOpenSSL::_set_versions(bool p_dtls) {
	const bool tls13 = _tls13_enabled();
	if (p_dtls) {
		SSL_CTX_set_min_proto_version(ctx, DTLS1_2_VERSION);
		SSL_CTX_set_max_proto_version(ctx, tls13 ? DTLS1_3_VERSION : DTLS1_2_VERSION);
	} else {
		SSL_CTX_set_min_proto_version(ctx, TLS1_2_VERSION);
		SSL_CTX_set_max_proto_version(ctx, tls13 ? TLS1_3_VERSION : TLS1_2_VERSION);
	}
}

Error TLSContextOpenSSL::_use_certificate(const String &p_pem) {
	CharString cs = p_pem.utf8();
	ERR_FAIL_COND_V_MSG(cs.size() <= 1, ERR_INVALID_DATA, "Empty certificate PEM.");
	BIO *bio = BIO_new_mem_buf(cs.ptr(), cs.size() - 1);
	ERR_FAIL_NULL_V(bio, ERR_CANT_CREATE);

	X509 *leaf = PEM_read_bio_X509(bio, nullptr, nullptr, nullptr);
	if (leaf == nullptr) {
		BIO_free(bio);
		print_error("PEM certificate");
		ERR_FAIL_V_MSG(ERR_INVALID_DATA, "Could not parse the certificate PEM.");
	}
	const int used = SSL_use_certificate(ssl, leaf);
	X509_free(leaf);
	if (used != 1) {
		BIO_free(bio);
		print_error("SSL_use_certificate");
		ERR_FAIL_V(FAILED);
	}
	while (true) {
		X509 *extra = PEM_read_bio_X509(bio, nullptr, nullptr, nullptr);
		if (extra == nullptr) {
			break;
		}
		SSL_add1_chain_cert(ssl, extra);
		X509_free(extra);
	}
	BIO_free(bio);
	ERR_clear_error();
	return OK;
}

Error TLSContextOpenSSL::_use_private_key(const String &p_pem) {
	CharString cs = p_pem.utf8();
	ERR_FAIL_COND_V_MSG(cs.size() <= 1, ERR_INVALID_DATA, "Empty private key PEM.");
	BIO *bio = BIO_new_mem_buf(cs.ptr(), cs.size() - 1);
	ERR_FAIL_NULL_V(bio, ERR_CANT_CREATE);
	EVP_PKEY *key = PEM_read_bio_PrivateKey(bio, nullptr, nullptr, nullptr);
	BIO_free(bio);
	if (key == nullptr) {
		print_error("PEM private key");
		ERR_FAIL_V_MSG(ERR_INVALID_DATA, "Could not parse the private key PEM.");
	}
	const int used = SSL_use_PrivateKey(ssl, key);
	EVP_PKEY_free(key);
	if (used != 1 || SSL_check_private_key(ssl) != 1) {
		print_error("private key");
		ERR_FAIL_V_MSG(FAILED, "Certificate and private key do not match.");
	}
	return OK;
}

// Names a certificate that OpenSSL cannot read. The same one is named once, not for each connection.
static void _print_skipped_certificate(const unsigned char *p_der, long p_length) {
	if (!OS::get_singleton()->is_stdout_verbose()) {
		return;
	}
	String subject;
	if (p_der != nullptr && p_length > 0) {
		mbedtls_x509_crt cert;
		mbedtls_x509_crt_init(&cert);
		if (mbedtls_x509_crt_parse_der(&cert, p_der, size_t(p_length)) == 0) {
			char name[512];
			if (mbedtls_x509_dn_gets(name, sizeof(name), &cert.subject) > 0) {
				subject = String::utf8(name);
			}
		}
		mbedtls_x509_crt_free(&cert);
	}
	if (subject.is_empty()) {
		subject = vformat("a certificate without a readable name (%d bytes)", int64_t(p_length));
	}

	static Mutex mutex;
	static HashSet<String> named;
	{
		MutexLock lock(mutex);
		if (named.has(subject)) {
			return;
		}
		named.insert(subject);
	}
	print_verbose(vformat("TLS: Skipped a trusted certificate that cannot be read: %s", subject));
}

int TLSContextOpenSSL::add_trusted_certificates(X509_STORE *p_store, const String &p_pem) {
	CharString cs = p_pem.utf8();
	if (cs.size() <= 1) {
		return 0;
	}
	BIO *bio = BIO_new_mem_buf(cs.ptr(), cs.size() - 1);
	ERR_FAIL_NULL_V(bio, 0);
	int count = 0;
	while (true) {
		const size_t left = BIO_ctrl_pending(bio);
		if (left == 0) {
			break;
		}
		ERR_clear_error();
		unsigned char *der = nullptr;
		long length = 0;
		X509 *cert = nullptr;
		if (PEM_bytes_read_bio(&der, &length, nullptr, PEM_STRING_X509, bio, nullptr, nullptr) == 1) {
			const unsigned char *at = der;
			cert = d2i_X509(nullptr, &at, length);
		} else if (ERR_GET_REASON(ERR_peek_last_error()) == PEM_R_NO_START_LINE || BIO_ctrl_pending(bio) >= left) {
			break; // No certificate follows.
		}
		// One that cannot be read must not take the certificates after it away.
		if (cert == nullptr) {
			_print_skipped_certificate(der, length);
		} else if (X509_STORE_add_cert(p_store, cert) == 1) {
			count++;
		}
		X509_free(cert);
		OPENSSL_free(der);
	}
	BIO_free(bio);
	ERR_clear_error();
	return count;
}

Error TLSContextOpenSSL::_add_trust(const String &p_pem) {
	ERR_FAIL_COND_V_MSG(p_pem.is_empty(), ERR_INVALID_DATA, "Empty trust anchor PEM.");
	const int count = add_trusted_certificates(SSL_CTX_get_cert_store(ctx), p_pem);
	// Without a trusted certificate the connection fails. It never goes on unchecked.
	ERR_FAIL_COND_V_MSG(count == 0, ERR_INVALID_DATA, "No certificates found in the trust PEM.");
	return OK;
}

Error TLSContextOpenSSL::init_server(bool p_dtls, const Ref<TLSOptions> &p_options) {
	ERR_FAIL_COND_V(p_options.is_null() || !p_options->is_server(), ERR_INVALID_PARAMETER);
	ERR_FAIL_COND_V(p_options->get_private_key().is_null() || p_options->get_own_certificate().is_null(), ERR_INVALID_PARAMETER);

	Error err = _create(true, p_dtls);
	ERR_FAIL_COND_V(err != OK, err);

	SSL_set_verify(ssl, SSL_VERIFY_NONE, nullptr);
	err = _use_certificate(p_options->get_own_certificate()->save_to_string());
	if (err != OK) {
		clear();
		return err;
	}
	err = _use_private_key(p_options->get_private_key()->save_to_string(false));
	if (err != OK) {
		clear();
		return err;
	}
	if (p_options->get_trusted_ca_chain().is_valid()) {
		err = _add_trust(p_options->get_trusted_ca_chain()->save_to_string());
		if (err != OK) {
			clear();
			return err;
		}
	}
	return OK;
}

Error TLSContextOpenSSL::init_client(bool p_dtls, const String &p_hostname, const Ref<TLSOptions> &p_options) {
	ERR_FAIL_COND_V(p_options.is_null() || p_options->is_server(), ERR_INVALID_PARAMETER);

	Error err = _create(false, p_dtls);
	ERR_FAIL_COND_V(err != OK, err);

	const bool unsafe = p_options->is_unsafe_client();
	if (unsafe && p_options->get_trusted_ca_chain().is_null()) {
		SSL_set_verify(ssl, SSL_VERIFY_NONE, nullptr);
	} else {
		SSL_set_verify(ssl, SSL_VERIFY_PEER, nullptr);
		String pem;
		if (p_options->get_trusted_ca_chain().is_valid()) {
			pem = p_options->get_trusted_ca_chain()->save_to_string();
		} else {
			Ref<X509CertificateMbedTLS> defaults = CryptoMbedTLS::get_default_certificates();
			if (defaults.is_null()) {
				clear();
				ERR_FAIL_V_MSG(ERR_UNCONFIGURED, "TLS trust store is not initialized.");
			}
			pem = defaults->save_to_string();
		}
		err = _add_trust(pem);
		if (err != OK) {
			clear();
			return err;
		}
	}

	if (!unsafe) {
		String cn = p_options->get_common_name_override();
		if (cn.is_empty()) {
			cn = p_hostname;
		}
		CharString host = cn.utf8();
		if (host.size() > 1) {
			// OpenSSL 4 does not match a subject CN unless this flag is set.
			// Engine certificates identify the host in the CN, which is what
			// the previous TLS stack accepted.
			SSL_set_hostflags(ssl, X509_CHECK_FLAG_ALWAYS_CHECK_SUBJECT);
			if (cn.is_valid_ip_address()) {
				SSL_set1_ipaddr(ssl, host.ptr());
			} else {
				SSL_set_tlsext_host_name(ssl, host.ptr());
				SSL_set1_dnsname(ssl, host.ptr());
			}
		}
	}
	return OK;
}

String TLSContextOpenSSL::get_negotiated_group() const {
	if (ssl == nullptr) {
		return String();
	}
	const int group = static_cast<int>(SSL_get_negotiated_group(ssl));
	if (group == 0) {
		return String();
	}
	const char *name = SSL_group_to_name(ssl, group);
	if (name == nullptr) {
		return String();
	}
	return String::utf8(name);
}

void TLSContextOpenSSL::clear() {
	if (ssl != nullptr) {
		SSL_free(ssl);
		ssl = nullptr;
	}
	if (ctx != nullptr) {
		SSL_CTX_free(ctx);
		ctx = nullptr;
	}
}

TLSContextOpenSSL::~TLSContextOpenSSL() {
	clear();
}
