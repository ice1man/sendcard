// SPDX-FileCopyrightText: 2026 Ice Cube Labs
//
// SPDX-License-Identifier: Apache-2.0
//
// TLS identity: a persistent self-signed certificate. As in the official
// LocalSend apps, the device fingerprint is the SHA-256 of the certificate DER
// in lowercase hex, which lets peers pin our certificate.

#pragma once

#include <filesystem>
#include <memory>
#include <string>

typedef struct x509_st X509;
typedef struct evp_pkey_st EVP_PKEY;
typedef struct ssl_st SSL;

namespace localsend {

class Identity {
public:
    Identity();
    ~Identity();
    Identity(const Identity&) = delete;
    Identity& operator=(const Identity&) = delete;

    // Loads cert.pem/key.pem from dir or generates and stores a new pair.
    bool load_or_create(const std::filesystem::path& dir, const std::string& common_name, std::string& error);

    X509* certificate() const { return cert_; }
    EVP_PKEY* private_key() const { return key_; }
    const std::string& fingerprint() const { return fingerprint_; }

private:
    X509* cert_{nullptr};
    EVP_PKEY* key_{nullptr};
    std::string fingerprint_;
};

std::string certificate_fingerprint(X509* cert);
// Fingerprint of the certificate presented by the peer of a TLS connection.
std::string peer_certificate_fingerprint(SSL* ssl);

} // namespace localsend
