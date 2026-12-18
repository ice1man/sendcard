// SPDX-FileCopyrightText: 2026 Ice Cube Labs
//
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include "protocol.h"

#include <atomic>
#include <map>
#include <mutex>
#include <optional>
#include <vector>

namespace localsend {

class PeerStore {
public:
    // Returns true if the peer was not known before.
    bool upsert(const DeviceInfo& info, const std::string& ip);
    void remove_stale(std::chrono::seconds max_age);
    void clear();

    std::vector<Peer> list() const;
    std::optional<Peer> find(const std::string& fingerprint) const;
    uint64_t revision() const { return revision_.load(); }

private:
    mutable std::mutex mutex_;
    std::map<std::string, Peer> peers_; // keyed by fingerprint
    std::atomic<uint64_t> revision_{0};
};

} // namespace localsend
