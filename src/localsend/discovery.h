// SPDX-FileCopyrightText: 2026 Ice Cube Labs
//
// SPDX-License-Identifier: Apache-2.0
//
// LocalSend multicast discovery (UDP 224.0.0.167:53317) plus an HTTP
// /register sweep of the local /24 for networks that drop multicast.

#pragma once

#include "peer_store.h"
#include "protocol.h"

#include <atomic>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace localsend {

class Discovery {
public:
    using SelfInfo = std::function<DeviceInfo()>;

    Discovery(SelfInfo self_info, PeerStore& peers);
    ~Discovery();
    Discovery(const Discovery&) = delete;
    Discovery& operator=(const Discovery&) = delete;

    bool start(std::string& error);
    void stop();

    // Sends a burst of announcements on every interface (non-blocking).
    void announce();
    // Starts an HTTP sweep of the local subnets in the background.
    void scan();
    bool scanning() const { return scanning_.load(); }

private:
    void receive_loop();
    void handle_packet(const std::string& payload, const std::string& sender_ip);
    void send_multicast(bool announce_flag);
    void join_groups();
    void spawn(std::function<void()> task);
    void reap_workers();

    SelfInfo self_info_;
    PeerStore& peers_;
    int socket_{-1};
    std::atomic<bool> running_{false};
    std::atomic<bool> scanning_{false};
    std::thread receiver_;
    struct Worker {
        std::thread thread;
        std::shared_ptr<std::atomic<bool>> done;
    };
    std::mutex workers_mutex_;
    std::vector<Worker> workers_;
    std::vector<std::string> joined_ips_;
};

} // namespace localsend
