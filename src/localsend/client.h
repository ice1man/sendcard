// SPDX-FileCopyrightText: 2026 Ice Cube Labs
//
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include "protocol.h"

#include <memory>
#include <string>

namespace httplib {
class Client;
}

namespace localsend {

struct Target {
    std::string ip;
    int port{kDefaultPort};
    std::string protocol{"https"};
    // When set and the protocol is https, the peer certificate must hash to it.
    std::string fingerprint;
};

Target target_for(const Peer& peer);

class Identity;
// Certificate that every HTTPS client presents. LocalSend 1.19+ receivers
// require one (mutual TLS) and abort the handshake without it. Set once,
// before any client is made; the identity must outlive all clients.
void set_client_identity(const Identity* identity);

std::unique_ptr<httplib::Client> make_client(const Target& target,
                                             int connect_timeout_ms,
                                             int read_timeout_s);

// POST /register. On success fills `peer` with the peer's info (port and
// protocol taken from the target).
bool register_with(const Target& target, const DeviceInfo& self, DeviceInfo& peer, int connect_timeout_ms);

} // namespace localsend
