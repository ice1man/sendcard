// SPDX-FileCopyrightText: 2026 Ice Cube Labs
//
// SPDX-License-Identifier: Apache-2.0

#include "protocol.h"

namespace localsend {
namespace {

std::string get_string(const nlohmann::json& json, const char* key, const std::string& fallback = {}) {
    const auto it = json.find(key);
    if (it != json.end() && it->is_string()) {
        return it->get<std::string>();
    }
    return fallback;
}

} // namespace

nlohmann::json to_json(const DeviceInfo& info) {
    auto json = to_json_short(info);
    json["port"] = info.port;
    json["protocol"] = info.protocol;
    return json;
}

nlohmann::json to_json_short(const DeviceInfo& info) {
    return nlohmann::json{
        {"alias", info.alias},
        {"version", info.version},
        {"deviceModel", info.device_model},
        {"deviceType", info.device_type},
        {"fingerprint", info.fingerprint},
        {"download", info.download},
    };
}

DeviceInfo device_from_json(const nlohmann::json& json) {
    DeviceInfo info;
    if (!json.is_object()) {
        return info;
    }
    info.alias = get_string(json, "alias", "Unknown");
    info.version = get_string(json, "version", "1.0");
    info.device_model = get_string(json, "deviceModel");
    info.device_type = get_string(json, "deviceType", "desktop");
    info.fingerprint = get_string(json, "fingerprint");
    info.protocol = get_string(json, "protocol", "https");
    if (const auto it = json.find("port"); it != json.end() && it->is_number_integer()) {
        info.port = it->get<int>();
    }
    if (const auto it = json.find("download"); it != json.end() && it->is_boolean()) {
        info.download = it->get<bool>();
    }
    return info;
}

nlohmann::json to_json(const FileMeta& file) {
    nlohmann::json json{
        {"id", file.id},
        {"fileName", file.file_name},
        {"size", file.size},
        {"fileType", file.file_type},
    };
    if (!file.sha256.empty()) {
        json["sha256"] = file.sha256;
    }
    if (!file.preview.empty()) {
        json["preview"] = file.preview;
    }
    return json;
}

FileMeta file_from_json(const nlohmann::json& json) {
    FileMeta file;
    if (!json.is_object()) {
        return file;
    }
    file.id = get_string(json, "id");
    file.file_name = get_string(json, "fileName");
    file.file_type = get_string(json, "fileType");
    file.sha256 = get_string(json, "sha256");
    file.preview = get_string(json, "preview");
    if (const auto it = json.find("size"); it != json.end() && it->is_number()) {
        const auto size = it->get<double>();
        file.size = size > 0 ? static_cast<uint64_t>(size) : 0;
    }
    return file;
}

bool is_text_message(const std::vector<FileMeta>& files) {
    if (files.size() != 1) {
        return false;
    }
    const auto& file = files.front();
    return file.file_type.rfind("text/", 0) == 0 && !file.preview.empty();
}

} // namespace localsend
