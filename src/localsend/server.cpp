// SPDX-FileCopyrightText: 2026 Ice Cube Labs
//
// SPDX-License-Identifier: Apache-2.0

#include "server.h"

#include "identity.h"

#include <httplib.h>

#include <limits>

namespace localsend {
namespace {

constexpr std::size_t kServerThreads = 6;

void reply_json(httplib::Response& res, int status, const nlohmann::json& body) {
    res.status = status;
    res.set_content(body.dump(), "application/json");
}

void reply_error(httplib::Response& res, int status, const char* message) {
    reply_json(res, status, nlohmann::json{{"message", message}});
}

} // namespace

Server::Server(ServerHandler& handler) : handler_(handler) {}

Server::~Server() {
    stop();
}

bool Server::start(bool https, const Identity* identity, int port, std::string& error) {
    stop();

    if (https) {
        if (!identity || !identity->certificate() || !identity->private_key()) {
            error = "no TLS identity";
            return false;
        }
        auto ssl = std::make_unique<httplib::SSLServer>(identity->certificate(), identity->private_key());
        if (!ssl->is_valid()) {
            error = "TLS setup failed";
            return false;
        }
        server_ = std::move(ssl);
    } else {
        server_ = std::make_unique<httplib::Server>();
    }

    server_->new_task_queue = [] { return new httplib::ThreadPool(kServerThreads); };
    server_->set_payload_max_length((std::numeric_limits<std::size_t>::max)());
    server_->set_read_timeout(30, 0);
    server_->set_write_timeout(30, 0);
    server_->set_keep_alive_timeout(10);
    install_routes();

    if (!server_->bind_to_port("0.0.0.0", port)) {
        error = "port " + std::to_string(port) + " is in use";
        server_.reset();
        return false;
    }
    running_ = true;
    thread_ = std::thread([this] {
        server_->listen_after_bind();
        running_ = false;
    });
    return true;
}

void Server::stop() {
    if (server_) {
        server_->stop();
    }
    if (thread_.joinable()) {
        thread_.join();
    }
    server_.reset();
    running_ = false;
}

void Server::install_routes() {
    const std::string base = kApiBase;

    server_->Get(base + "/info", [this](const httplib::Request&, httplib::Response& res) {
        reply_json(res, 200, to_json_short(handler_.self_info()));
    });

    server_->Post(base + "/register", [this](const httplib::Request& req, httplib::Response& res) {
        const auto json = nlohmann::json::parse(req.body, nullptr, false);
        if (json.is_discarded() || !json.is_object()) {
            reply_error(res, 400, "Invalid body");
            return;
        }
        const auto self = handler_.self_info();
        const auto peer = device_from_json(json);
        if (!peer.fingerprint.empty() && peer.fingerprint != self.fingerprint) {
            handler_.on_register(peer, req.remote_addr);
        }
        reply_json(res, 200, to_json_short(self));
    });

    server_->Post(base + "/prepare-upload", [this](const httplib::Request& req, httplib::Response& res) {
        const auto json = nlohmann::json::parse(req.body, nullptr, false);
        if (json.is_discarded() || !json.is_object() || !json.contains("info") || !json.contains("files") ||
            !json["files"].is_object()) {
            reply_error(res, 400, "Invalid body");
            return;
        }
        const auto sender = device_from_json(json["info"]);
        std::vector<FileMeta> files;
        for (const auto& [key, value] : json["files"].items()) {
            auto file = file_from_json(value);
            if (file.id.empty()) {
                file.id = key;
            }
            files.push_back(std::move(file));
        }
        if (files.empty()) {
            reply_error(res, 400, "No files");
            return;
        }
        nlohmann::json response;
        const int status = handler_.on_prepare_upload(sender, req.remote_addr, files, response);
        if (status == 200) {
            reply_json(res, 200, response);
        } else if (status == 204) {
            res.status = 204;
        } else {
            reply_error(res, status, status == 403 ? "Rejected" : status == 409 ? "Blocked by another session" : "Error");
        }
    });

    server_->Post(base + "/upload",
                  [this](const httplib::Request& req, httplib::Response& res, const httplib::ContentReader& reader) {
                      const BodyReader body = [&reader](const ChunkReceiver& receiver) {
                          return reader([&receiver](const char* data, std::size_t length) {
                              return receiver(data, length);
                          });
                      };
                      const int status = handler_.on_upload(req.get_param_value("sessionId"),
                                                            req.get_param_value("fileId"),
                                                            req.get_param_value("token"),
                                                            req.remote_addr,
                                                            body);
                      if (status == 200) {
                          res.status = 200;
                      } else {
                          reply_error(res, status, status == 403 ? "Invalid token" : "Upload failed");
                      }
                  });

    server_->Post(base + "/cancel", [this](const httplib::Request& req, httplib::Response& res) {
        handler_.on_cancel(req.get_param_value("sessionId"), req.remote_addr);
        res.status = 200;
    });
}

} // namespace localsend
