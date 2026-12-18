// SPDX-FileCopyrightText: 2026 Ice Cube Labs
//
// SPDX-License-Identifier: Apache-2.0
//
// LocalSend v2 protocol data types.
// Reference: https://github.com/localsend/protocol

#pragma once

#include <nlohmann/json.hpp>

#include <chrono>
#include <cstdint>
#include <string>
#include <vector>

namespace localsend {

constexpr int kDefaultPort = 53317;
constexpr const char* kMulticastGroup = "224.0.0.167";
constexpr const char* kProtocolVersion = "2.1";
constexpr const char* kApiBase = "/api/localsend/v2";

struct DeviceInfo {
    std::string alias;
    std::string version{kProtocolVersion};
    std::string device_model;
    std::string device_type{"mobile"};
    std::string fingerprint;
    int port{kDefaultPort};
    std::string protocol{"https"};
    bool download{false};
};

// Full form used by announcements, /register requests and prepare-upload "info".
nlohmann::json to_json(const DeviceInfo& info);
// Short form returned by /register and /info (no port/protocol).
nlohmann::json to_json_short(const DeviceInfo& info);
// Tolerant parser: missing fields keep their defaults.
DeviceInfo device_from_json(const nlohmann::json& json);

struct FileMeta {
    std::string id;
    std::string file_name;
    uint64_t size{0};
    std::string file_type;
    std::string sha256;
    std::string preview;
};

nlohmann::json to_json(const FileMeta& file);
FileMeta file_from_json(const nlohmann::json& json);

// A text message is sent as a single text/plain "file" whose content is in
// preview; the receiver answers 204 and no upload follows.
bool is_text_message(const std::vector<FileMeta>& files);

struct Peer {
    DeviceInfo info;
    std::string ip;
    std::chrono::steady_clock::time_point last_seen;
};

} // namespace localsend
