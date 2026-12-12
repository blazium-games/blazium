# OpenSSL 4.1.0 is Apache 2.0. Linking it does not relicense this MIT
# module: Apache 2.0 section 1 excludes works that merely link. The
# library is not vendored and is not relicensed. See LICENSE.OpenSSL.txt.
# A GPL Perl helper in the OpenSSL tarball is build-time only and is not linked.


def can_build(env, platform):
    # Web export uses the browser TLS stack. PS2 stays on mbedTLS. Every other
    # native platform builds the same OpenSSL 4.1.0 static library as Linux.
    return platform in ("linuxbsd", "windows", "macos", "android", "ios")


def configure(env):
    # Crypto, X.509 objects, and the CA bundle stay in the mbedtls module.
    env.module_add_dependencies("openssl_tls", ["mbedtls"], True)


def get_doc_classes():
    return []


def get_doc_path():
    return "doc_classes"
