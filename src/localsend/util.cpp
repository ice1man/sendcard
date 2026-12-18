// SPDX-FileCopyrightText: 2026 Ice Cube Labs
//
// SPDX-License-Identifier: Apache-2.0

#include "util.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cstdio>
#include <random>
#include <unordered_map>

#include <arpa/inet.h>
#include <ifaddrs.h>
#include <net/if.h>
#include <netinet/in.h>

namespace localsend {

std::string random_hex(std::size_t bytes) {
    static thread_local std::random_device device;
    static constexpr char kDigits[] = "0123456789abcdef";
    std::string out;
    out.reserve(bytes * 2);
    for (std::size_t i = 0; i < bytes; ++i) {
        const auto value = static_cast<unsigned>(device()) & 0xFFU;
        out.push_back(kDigits[value >> 4]);
        out.push_back(kDigits[value & 0xF]);
    }
    return out;
}

std::string random_id() {
    auto hex = random_hex(16);
    // UUID v4 layout, which is what the official apps produce.
    hex[12] = '4';
    hex[16] = "89ab"[std::stoi(hex.substr(16, 1), nullptr, 16) & 0x3];
    return hex.substr(0, 8) + "-" + hex.substr(8, 4) + "-" + hex.substr(12, 4) + "-" +
           hex.substr(16, 4) + "-" + hex.substr(20, 12);
}

std::string to_lower(std::string value) {
    std::transform(value.begin(), value.end(), value.begin(), [](unsigned char c) {
        return static_cast<char>(std::tolower(c));
    });
    return value;
}

std::string mime_from_file_name(const std::string& file_name) {
    static const std::unordered_map<std::string, std::string> kTypes = {
        {"txt", "text/plain"},        {"md", "text/markdown"},
        {"html", "text/html"},        {"csv", "text/csv"},
        {"json", "application/json"}, {"pdf", "application/pdf"},
        {"zip", "application/zip"},   {"gz", "application/gzip"},
        {"tar", "application/x-tar"}, {"apk", "application/vnd.android.package-archive"},
        {"deb", "application/vnd.debian.binary-package"},
        {"jpg", "image/jpeg"},        {"jpeg", "image/jpeg"},
        {"png", "image/png"},         {"gif", "image/gif"},
        {"webp", "image/webp"},       {"bmp", "image/bmp"},
        {"heic", "image/heic"},       {"svg", "image/svg+xml"},
        {"mp3", "audio/mpeg"},        {"wav", "audio/wav"},
        {"ogg", "audio/ogg"},         {"flac", "audio/flac"},
        {"m4a", "audio/mp4"},         {"mp4", "video/mp4"},
        {"mkv", "video/x-matroska"},  {"webm", "video/webm"},
        {"mov", "video/quicktime"},
    };
    const auto dot = file_name.rfind('.');
    if (dot != std::string::npos) {
        const auto it = kTypes.find(to_lower(file_name.substr(dot + 1)));
        if (it != kTypes.end()) {
            return it->second;
        }
    }
    return "application/octet-stream";
}

std::string human_size(uint64_t bytes) {
    static constexpr std::array<const char*, 5> kUnits = {"B", "KB", "MB", "GB", "TB"};
    double value = static_cast<double>(bytes);
    std::size_t unit = 0;
    while (value >= 1024.0 && unit + 1 < kUnits.size()) {
        value /= 1024.0;
        ++unit;
    }
    char buffer[32];
    if (unit == 0) {
        std::snprintf(buffer, sizeof(buffer), "%llu B", static_cast<unsigned long long>(bytes));
    } else {
        std::snprintf(buffer, sizeof(buffer), value < 10.0 ? "%.1f %s" : "%.0f %s", value, kUnits[unit]);
    }
    return buffer;
}

std::vector<LocalInterface> local_ipv4_interfaces() {
    std::vector<LocalInterface> result;
    ifaddrs* list = nullptr;
    if (getifaddrs(&list) != 0) {
        return result;
    }
    for (auto* it = list; it; it = it->ifa_next) {
        if (!it->ifa_addr || it->ifa_addr->sa_family != AF_INET) {
            continue;
        }
        if (!(it->ifa_flags & IFF_UP) || (it->ifa_flags & IFF_LOOPBACK)) {
            continue;
        }
        LocalInterface entry;
        entry.name = it->ifa_name ? it->ifa_name : "";
        entry.addr = reinterpret_cast<sockaddr_in*>(it->ifa_addr)->sin_addr.s_addr;
        entry.netmask = it->ifa_netmask
                            ? reinterpret_cast<sockaddr_in*>(it->ifa_netmask)->sin_addr.s_addr
                            : htonl(0xFFFFFF00U);
        char text[INET_ADDRSTRLEN] = {};
        inet_ntop(AF_INET, &entry.addr, text, sizeof(text));
        entry.ip = text;
        // Skip docker/podman style bridges; they never host LocalSend peers.
        if (entry.name.rfind("docker", 0) == 0 || entry.name.rfind("br-", 0) == 0 ||
            entry.name.rfind("veth", 0) == 0) {
            continue;
        }
        result.push_back(entry);
    }
    freeifaddrs(list);
    // Real LAN interfaces first (Wi-Fi/Ethernet), VPNs and bridges last.
    const auto rank = [](const std::string& name) {
        if (name.rfind("wl", 0) == 0 || name.rfind("eth", 0) == 0 || name.rfind("en", 0) == 0) {
            return 0;
        }
        if (name.rfind("usb", 0) == 0) {
            return 1;
        }
        return 2;
    };
    std::stable_sort(result.begin(), result.end(), [&](const LocalInterface& a, const LocalInterface& b) {
        return rank(a.name) < rank(b.name);
    });
    return result;
}

std::filesystem::path sanitize_relative_path(const std::string& file_name) {
    std::string normalized = file_name;
    std::replace(normalized.begin(), normalized.end(), '\\', '/');

    std::filesystem::path out;
    std::size_t start = 0;
    while (start <= normalized.size()) {
        const auto end = normalized.find('/', start);
        auto part = normalized.substr(start, end == std::string::npos ? std::string::npos : end - start);
        start = end == std::string::npos ? normalized.size() + 1 : end + 1;

        if (part.empty() || part == "." || part == "..") {
            continue;
        }
        for (auto& c : part) {
            if (static_cast<unsigned char>(c) < 0x20 || c == ':') {
                c = '_';
            }
        }
        out /= part;
    }
    if (out.empty()) {
        out = "file";
    }
    return out;
}

std::filesystem::path unique_path(const std::filesystem::path& wanted) {
    std::error_code ec;
    if (!std::filesystem::exists(wanted, ec)) {
        return wanted;
    }
    const auto parent = wanted.parent_path();
    const auto stem = wanted.stem().string();
    const auto ext = wanted.extension().string();
    for (int i = 1; i < 10000; ++i) {
        auto candidate = parent / (stem + " (" + std::to_string(i) + ")" + ext);
        if (!std::filesystem::exists(candidate, ec)) {
            return candidate;
        }
    }
    return parent / (stem + "-" + random_hex(4) + ext);
}

} // namespace localsend
