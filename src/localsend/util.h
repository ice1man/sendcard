// SPDX-FileCopyrightText: 2026 Ice Cube Labs
//
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace localsend {

struct LocalInterface {
    std::string name;
    std::string ip;
    uint32_t addr{0};    // network byte order
    uint32_t netmask{0}; // network byte order
};

std::string random_hex(std::size_t bytes);
std::string random_id();
std::string to_lower(std::string value);

std::string mime_from_file_name(const std::string& file_name);
std::string human_size(uint64_t bytes);

std::vector<LocalInterface> local_ipv4_interfaces();

// Turns a peer-supplied relative file name (may contain sub folders) into a
// safe relative path: no absolute paths, no "..", no empty components.
std::filesystem::path sanitize_relative_path(const std::string& file_name);

// Returns base / name, or "name (1).ext", "name (2).ext", ... if it exists.
std::filesystem::path unique_path(const std::filesystem::path& wanted);

} // namespace localsend
