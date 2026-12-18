// SPDX-FileCopyrightText: 2026 Ice Cube Labs
//
// SPDX-License-Identifier: Apache-2.0
//
// LocalSend v2 HTTP(S) receiver endpoints.

#pragma once

#include "protocol.h"

#include <atomic>
#include <cstddef>
#include <functional>
#include <memory>
#include <string>
#include <thread>
#include <vector>

namespace httplib {
class Server;
}

namespace localsend {

class Identity;

// Streams the request body: calls the receiver per chunk until it returns
// false or the body ends. Returns false if the body was cut short.
using ChunkReceiver = std::function<bool(const char* data, std::size_t length)>;
using BodyReader = std::function<bool(const ChunkReceiver& receiver)>;

class ServerHandler {
public:
    virtual ~ServerHandler() = default;

    virtual DeviceInfo self_info() = 0;
    virtual void on_register(const DeviceInfo& peer, const std::string& ip) = 0;
    // Returns the HTTP status. On 200 fills `response` with {sessionId, files}.
    virtual int on_prepare_upload(const DeviceInfo& sender,
                                  const std::string& ip,
                                  const std::vector<FileMeta>& files,
                                  nlohmann::json& response) = 0;
    virtual int on_upload(const std::string& session_id,
                          const std::string& file_id,
                          const std::string& token,
                          const std::string& ip,
                          const BodyReader& body) = 0;
    virtual void on_cancel(const std::string& session_id, const std::string& ip) = 0;
};

class Server {
public:
    explicit Server(ServerHandler& handler);
    ~Server();
    Server(const Server&) = delete;
    Server& operator=(const Server&) = delete;

    // identity is required when https is true.
    bool start(bool https, const Identity* identity, int port, std::string& error);
    void stop();
    bool running() const { return running_.load(); }

private:
    void install_routes();

    ServerHandler& handler_;
    std::unique_ptr<httplib::Server> server_;
    std::thread thread_;
    std::atomic<bool> running_{false};
};

} // namespace localsend
