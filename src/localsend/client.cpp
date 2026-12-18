// SPDX-FileCopyrightText: 2026 Ice Cube Labs
//
// SPDX-License-Identifier: Apache-2.0

#include "client.h"

#include "identity.h"
#include "util.h"

#include <httplib.h>

#include <atomic>

namespace localsend {

namespace {
std::atomic<const Identity*> g_client_identity{nullptr};
}

void set_client_identity(const Identity* identity) {
    g_client_identity.store(identity);
}

Target target_for(const Peer& peer) {
    return Target{peer.ip, peer.info.port, peer.info.protocol, peer.info.fingerprint};
}

std::unique_ptr<httplib::Client> make_client(const Target& target,
                                             int connect_timeout_ms,
                                             int read_timeout_s) {
    const bool https = target.protocol == "https";
    auto url = std::string(https ? "https://" : "http://") + target.ip + ":" + std::to_string(target.port);
    auto client = std::make_unique<httplib::Client>(url);
    client->set_connection_timeout(connect_timeout_ms / 1000, (connect_timeout_ms % 1000) * 1000);
    client->set_read_timeout(read_timeout_s, 0);
    client->set_write_timeout(30, 0);
    client->set_keep_alive(true);
    if (https) {
        // LocalSend peers use self-signed certificates: trust is the
        // fingerprint they advertise, not a CA chain or hostname.
        if (const auto* identity = g_client_identity.load();
            identity && identity->certificate() && identity->private_key()) {
            if (auto* ctx = client->ssl_context()) {
                SSL_CTX_use_certificate(ctx, identity->certificate());
                SSL_CTX_use_PrivateKey(ctx, identity->private_key());
            }
        }
        client->enable_server_certificate_verification(true);
        client->enable_server_hostname_verification(false);
        const auto expected = to_lower(target.fingerprint);
        client->set_server_certificate_verifier([expected](SSL* ssl) {
            if (expected.empty()) {
                return httplib::SSLVerifierResponse::CertificateAccepted;
            }
            return peer_certificate_fingerprint(ssl) == expected
                       ? httplib::SSLVerifierResponse::CertificateAccepted
                       : httplib::SSLVerifierResponse::CertificateRejected;
        });
    }
    return client;
}

bool register_with(const Target& target, const DeviceInfo& self, DeviceInfo& peer, int connect_timeout_ms) {
    auto client = make_client(target, connect_timeout_ms, 3);
    client->set_keep_alive(false);
    const auto body = to_json(self).dump();
    auto result = client->Post(std::string(kApiBase) + "/register", body, "application/json");
    if (!result || result->status != 200) {
        return false;
    }
    const auto json = nlohmann::json::parse(result->body, nullptr, false);
    if (json.is_discarded() || !json.is_object()) {
        return false;
    }
    peer = device_from_json(json);
    peer.port = target.port;
    peer.protocol = target.protocol;
    return !peer.fingerprint.empty() && peer.fingerprint != self.fingerprint;
}

} // namespace localsend
