// SPDX-FileCopyrightText: 2026 Ice Cube Labs
//
// SPDX-License-Identifier: Apache-2.0

#include "identity.h"

#include <openssl/evp.h>
#include <openssl/pem.h>
#include <openssl/rand.h>
#include <openssl/ssl.h>
#include <openssl/x509.h>

#include <cstdio>
#include <sys/stat.h>

namespace localsend {
namespace {

struct FileCloser {
    void operator()(FILE* file) const {
        if (file) {
            std::fclose(file);
        }
    }
};
using FilePtr = std::unique_ptr<FILE, FileCloser>;

X509* read_certificate(const std::filesystem::path& path) {
    FilePtr file(std::fopen(path.c_str(), "r"));
    return file ? PEM_read_X509(file.get(), nullptr, nullptr, nullptr) : nullptr;
}

EVP_PKEY* read_private_key(const std::filesystem::path& path) {
    FilePtr file(std::fopen(path.c_str(), "r"));
    return file ? PEM_read_PrivateKey(file.get(), nullptr, nullptr, nullptr) : nullptr;
}

X509* create_certificate(EVP_PKEY* key, const std::string& common_name) {
    X509* cert = X509_new();
    if (!cert) {
        return nullptr;
    }
    X509_set_version(cert, 2);

    unsigned char serial[16];
    RAND_bytes(serial, sizeof(serial));
    serial[0] &= 0x7F;
    BIGNUM* serial_bn = BN_bin2bn(serial, sizeof(serial), nullptr);
    BN_to_ASN1_INTEGER(serial_bn, X509_get_serialNumber(cert));
    BN_free(serial_bn);

    X509_gmtime_adj(X509_getm_notBefore(cert), -24L * 3600L);
    X509_gmtime_adj(X509_getm_notAfter(cert), 10L * 365L * 24L * 3600L);
    X509_set_pubkey(cert, key);

    X509_NAME* name = X509_get_subject_name(cert);
    X509_NAME_add_entry_by_txt(name, "CN", MBSTRING_UTF8,
                               reinterpret_cast<const unsigned char*>(common_name.c_str()), -1, -1, 0);
    X509_NAME_add_entry_by_txt(name, "O", MBSTRING_ASC,
                               reinterpret_cast<const unsigned char*>("sendCard"), -1, -1, 0);
    X509_set_issuer_name(cert, name);

    if (X509_sign(cert, key, EVP_sha256()) == 0) {
        X509_free(cert);
        return nullptr;
    }
    return cert;
}

} // namespace

Identity::Identity() = default;

Identity::~Identity() {
    X509_free(cert_);
    EVP_PKEY_free(key_);
}

bool Identity::load_or_create(const std::filesystem::path& dir,
                              const std::string& common_name,
                              std::string& error) {
    const auto cert_path = dir / "cert.pem";
    const auto key_path = dir / "key.pem";

    cert_ = read_certificate(cert_path);
    key_ = read_private_key(key_path);
    if (cert_ && key_ && X509_check_private_key(cert_, key_) == 1) {
        fingerprint_ = certificate_fingerprint(cert_);
        return true;
    }
    X509_free(cert_);
    EVP_PKEY_free(key_);
    cert_ = nullptr;
    key_ = nullptr;

    // P-256 keeps key generation fast on the Pi Zero class CPU.
    key_ = EVP_EC_gen("P-256");
    if (!key_) {
        error = "key generation failed";
        return false;
    }
    cert_ = create_certificate(key_, common_name);
    if (!cert_) {
        error = "certificate creation failed";
        return false;
    }
    fingerprint_ = certificate_fingerprint(cert_);

    std::error_code ec;
    std::filesystem::create_directories(dir, ec);
    {
        const auto old_mask = umask(077);
        FilePtr key_file(std::fopen(key_path.c_str(), "w"));
        umask(old_mask);
        if (!key_file || !PEM_write_PrivateKey(key_file.get(), key_, nullptr, nullptr, 0, nullptr, nullptr)) {
            error = "could not store " + key_path.string() + " (identity is temporary)";
            return true;
        }
    }
    FilePtr cert_file(std::fopen(cert_path.c_str(), "w"));
    if (!cert_file || !PEM_write_X509(cert_file.get(), cert_)) {
        error = "could not store " + cert_path.string() + " (identity is temporary)";
    }
    return true;
}

std::string certificate_fingerprint(X509* cert) {
    if (!cert) {
        return {};
    }
    unsigned char digest[EVP_MAX_MD_SIZE];
    unsigned int length = 0;
    if (X509_digest(cert, EVP_sha256(), digest, &length) != 1) {
        return {};
    }
    static constexpr char kDigits[] = "0123456789abcdef";
    std::string out;
    out.reserve(length * 2);
    for (unsigned int i = 0; i < length; ++i) {
        out.push_back(kDigits[digest[i] >> 4]);
        out.push_back(kDigits[digest[i] & 0xF]);
    }
    return out;
}

std::string peer_certificate_fingerprint(SSL* ssl) {
    if (!ssl) {
        return {};
    }
    X509* cert = SSL_get1_peer_certificate(ssl);
    auto fingerprint = certificate_fingerprint(cert);
    X509_free(cert);
    return fingerprint;
}

} // namespace localsend
