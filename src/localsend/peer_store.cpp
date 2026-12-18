// SPDX-FileCopyrightText: 2026 Ice Cube Labs
//
// SPDX-License-Identifier: Apache-2.0

#include "peer_store.h"

#include "util.h"

#include <algorithm>

namespace localsend {

bool PeerStore::upsert(const DeviceInfo& info, const std::string& ip) {
    if (info.fingerprint.empty()) {
        return false;
    }
    std::lock_guard lock(mutex_);
    const auto now = std::chrono::steady_clock::now();
    auto it = peers_.find(info.fingerprint);
    if (it == peers_.end()) {
        peers_.emplace(info.fingerprint, Peer{info, ip, now});
        ++revision_;
        return true;
    }
    const bool changed = it->second.ip != ip || it->second.info.alias != info.alias ||
                         it->second.info.port != info.port ||
                         it->second.info.protocol != info.protocol;
    it->second.info = info;
    it->second.ip = ip;
    it->second.last_seen = now;
    if (changed) {
        ++revision_;
    }
    return false;
}

void PeerStore::remove_stale(std::chrono::seconds max_age) {
    std::lock_guard lock(mutex_);
    const auto now = std::chrono::steady_clock::now();
    bool removed = false;
    for (auto it = peers_.begin(); it != peers_.end();) {
        if (now - it->second.last_seen > max_age) {
            it = peers_.erase(it);
            removed = true;
        } else {
            ++it;
        }
    }
    if (removed) {
        ++revision_;
    }
}

void PeerStore::clear() {
    std::lock_guard lock(mutex_);
    if (!peers_.empty()) {
        peers_.clear();
        ++revision_;
    }
}

std::vector<Peer> PeerStore::list() const {
    std::vector<Peer> out;
    {
        std::lock_guard lock(mutex_);
        out.reserve(peers_.size());
        for (const auto& [_, peer] : peers_) {
            out.push_back(peer);
        }
    }
    std::sort(out.begin(), out.end(), [](const Peer& a, const Peer& b) {
        return to_lower(a.info.alias) < to_lower(b.info.alias);
    });
    return out;
}

std::optional<Peer> PeerStore::find(const std::string& fingerprint) const {
    std::lock_guard lock(mutex_);
    const auto it = peers_.find(fingerprint);
    if (it == peers_.end()) {
        return std::nullopt;
    }
    return it->second;
}

} // namespace localsend
