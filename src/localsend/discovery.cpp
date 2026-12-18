// SPDX-FileCopyrightText: 2026 Ice Cube Labs
//
// SPDX-License-Identifier: Apache-2.0

#include "discovery.h"

#include "client.h"
#include "util.h"

#include <algorithm>
#include <cerrno>
#include <chrono>
#include <cstring>
#include <deque>

#include <arpa/inet.h>
#include <netinet/in.h>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>

namespace localsend {
namespace {

constexpr int kScanWorkers = 24;
constexpr int kScanConnectTimeoutMs = 450;

} // namespace

Discovery::Discovery(SelfInfo self_info, PeerStore& peers)
    : self_info_(std::move(self_info)), peers_(peers) {}

Discovery::~Discovery() {
    stop();
}

bool Discovery::start(std::string& error) {
    if (running_) {
        return true;
    }
    socket_ = ::socket(AF_INET, SOCK_DGRAM | SOCK_CLOEXEC, 0);
    if (socket_ < 0) {
        error = std::string("udp socket: ") + std::strerror(errno);
        return false;
    }
    int one = 1;
    setsockopt(socket_, SOL_SOCKET, SO_REUSEADDR, &one, sizeof(one));
    setsockopt(socket_, SOL_SOCKET, SO_REUSEPORT, &one, sizeof(one));
    unsigned char ttl = 1;
    setsockopt(socket_, IPPROTO_IP, IP_MULTICAST_TTL, &ttl, sizeof(ttl));
    unsigned char loop = 1; // lets two instances on one host find each other
    setsockopt(socket_, IPPROTO_IP, IP_MULTICAST_LOOP, &loop, sizeof(loop));

    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_port = htons(kDefaultPort);
    addr.sin_addr.s_addr = htonl(INADDR_ANY);
    if (::bind(socket_, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) != 0) {
        error = std::string("udp bind 53317: ") + std::strerror(errno);
        ::close(socket_);
        socket_ = -1;
        return false;
    }
    join_groups();

    running_ = true;
    receiver_ = std::thread([this] { receive_loop(); });
    return true;
}

void Discovery::stop() {
    if (!running_.exchange(false)) {
        return;
    }
    if (receiver_.joinable()) {
        receiver_.join();
    }
    std::vector<Worker> workers;
    {
        std::lock_guard lock(workers_mutex_);
        workers.swap(workers_);
    }
    for (auto& worker : workers) {
        if (worker.thread.joinable()) {
            worker.thread.join();
        }
    }
    if (socket_ >= 0) {
        ::close(socket_);
        socket_ = -1;
    }
}

void Discovery::join_groups() {
    for (const auto& iface : local_ipv4_interfaces()) {
        if (std::find(joined_ips_.begin(), joined_ips_.end(), iface.ip) != joined_ips_.end()) {
            continue;
        }
        ip_mreq request{};
        request.imr_multiaddr.s_addr = inet_addr(kMulticastGroup);
        request.imr_interface.s_addr = iface.addr;
        if (setsockopt(socket_, IPPROTO_IP, IP_ADD_MEMBERSHIP, &request, sizeof(request)) == 0 ||
            errno == EADDRINUSE) {
            joined_ips_.push_back(iface.ip);
        }
    }
}

void Discovery::send_multicast(bool announce_flag) {
    if (socket_ < 0) {
        return;
    }
    auto json = to_json(self_info_());
    json["announce"] = announce_flag;
    json["announcement"] = announce_flag; // protocol v1 field name
    const auto payload = json.dump();

    sockaddr_in group{};
    group.sin_family = AF_INET;
    group.sin_port = htons(kDefaultPort);
    group.sin_addr.s_addr = inet_addr(kMulticastGroup);

    const auto interfaces = local_ipv4_interfaces();
    if (interfaces.empty()) {
        ::sendto(socket_, payload.data(), payload.size(), 0, reinterpret_cast<sockaddr*>(&group), sizeof(group));
        return;
    }
    for (const auto& iface : interfaces) {
        in_addr out{};
        out.s_addr = iface.addr;
        setsockopt(socket_, IPPROTO_IP, IP_MULTICAST_IF, &out, sizeof(out));
        ::sendto(socket_, payload.data(), payload.size(), 0, reinterpret_cast<sockaddr*>(&group), sizeof(group));
    }
}

void Discovery::announce() {
    if (!running_) {
        return;
    }
    spawn([this] {
        // Same cadence as the official apps: a few packets in case one drops.
        for (int delay_ms : {0, 400, 1500}) {
            std::this_thread::sleep_for(std::chrono::milliseconds(delay_ms));
            if (!running_) {
                return;
            }
            join_groups();
            send_multicast(true);
        }
    });
}

void Discovery::scan() {
    if (!running_ || scanning_.exchange(true)) {
        return;
    }
    spawn([this] {
        const auto self = self_info_();
        std::deque<std::string> queue;
        for (const auto& iface : local_ipv4_interfaces()) {
            // Sweep at most a /24 around our address, even on wider networks.
            uint32_t mask = ntohl(iface.netmask);
            if (mask < 0xFFFFFF00U) {
                mask = 0xFFFFFF00U;
            }
            const uint32_t own = ntohl(iface.addr);
            const uint32_t base = own & mask;
            const uint32_t broadcast = base | ~mask;
            for (uint32_t host = base + 1; host < broadcast; ++host) {
                if (host == own) {
                    continue;
                }
                in_addr addr{};
                addr.s_addr = htonl(host);
                queue.emplace_back(inet_ntoa(addr));
            }
        }

        std::mutex queue_mutex;
        std::vector<std::thread> pool;
        for (int i = 0; i < kScanWorkers; ++i) {
            pool.emplace_back([&] {
                while (running_) {
                    std::string ip;
                    {
                        std::lock_guard lock(queue_mutex);
                        if (queue.empty()) {
                            return;
                        }
                        ip = std::move(queue.front());
                        queue.pop_front();
                    }
                    for (const char* protocol : {"https", "http"}) {
                        DeviceInfo peer;
                        if (register_with(Target{ip, kDefaultPort, protocol, {}}, self, peer, kScanConnectTimeoutMs)) {
                            peers_.upsert(peer, ip);
                            break;
                        }
                    }
                }
            });
        }
        for (auto& thread : pool) {
            thread.join();
        }
        scanning_ = false;
    });
}

void Discovery::receive_loop() {
    std::vector<char> buffer(64 * 1024);
    auto last_rejoin = std::chrono::steady_clock::now();
    while (running_) {
        pollfd descriptor{socket_, POLLIN, 0};
        const int ready = ::poll(&descriptor, 1, 400);

        const auto now = std::chrono::steady_clock::now();
        if (now - last_rejoin > std::chrono::seconds(10)) {
            // Wi-Fi may come up after we start: join any new interface.
            join_groups();
            last_rejoin = now;
        }
        reap_workers();
        if (ready <= 0 || !(descriptor.revents & POLLIN)) {
            continue;
        }

        sockaddr_in sender{};
        socklen_t sender_len = sizeof(sender);
        const auto received = ::recvfrom(socket_, buffer.data(), buffer.size(), 0,
                                         reinterpret_cast<sockaddr*>(&sender), &sender_len);
        if (received <= 0) {
            continue;
        }
        char ip[INET_ADDRSTRLEN] = {};
        inet_ntop(AF_INET, &sender.sin_addr, ip, sizeof(ip));
        handle_packet(std::string(buffer.data(), static_cast<std::size_t>(received)), ip);
    }
}

void Discovery::handle_packet(const std::string& payload, const std::string& sender_ip) {
    const auto json = nlohmann::json::parse(payload, nullptr, false);
    if (json.is_discarded() || !json.is_object()) {
        return;
    }
    const auto info = device_from_json(json);
    const auto self = self_info_();
    if (info.fingerprint.empty() || info.fingerprint == self.fingerprint) {
        return;
    }
    peers_.upsert(info, sender_ip);

    const bool wants_reply = json.value("announce", false) || json.value("announcement", false);
    if (!wants_reply) {
        return;
    }
    // Answer over HTTP like the official apps; fall back to a multicast reply.
    spawn([this, info, sender_ip, self] {
        DeviceInfo ignored;
        if (!register_with(Target{sender_ip, info.port, info.protocol, info.fingerprint}, self, ignored, 1500)) {
            send_multicast(false);
        }
    });
}

void Discovery::spawn(std::function<void()> task) {
    auto done = std::make_shared<std::atomic<bool>>(false);
    std::lock_guard lock(workers_mutex_);
    workers_.push_back(Worker{std::thread([task = std::move(task), done] {
                                  task();
                                  done->store(true);
                              }),
                              done});
}

void Discovery::reap_workers() {
    std::vector<Worker> finished;
    {
        std::lock_guard lock(workers_mutex_);
        for (auto it = workers_.begin(); it != workers_.end();) {
            if (it->done->load()) {
                finished.push_back(std::move(*it));
                it = workers_.erase(it);
            } else {
                ++it;
            }
        }
    }
    for (auto& worker : finished) {
        worker.thread.join();
    }
}

} // namespace localsend
