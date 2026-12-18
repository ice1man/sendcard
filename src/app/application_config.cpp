/*
 * SPDX-FileCopyrightText: 2026 M5Stack Technology CO LTD
 * SPDX-FileCopyrightText: 2026 Ice Cube Labs
 *
 * SPDX-License-Identifier: MIT
 */

#include "application_config.h"

#include <algorithm>
#include <cctype>
#include <filesystem>
#include <fstream>

namespace app {
namespace {

std::string trim(std::string value) {
    const auto is_not_space = [](unsigned char character) {
        return !std::isspace(character);
    };
    value.erase(value.begin(), std::find_if(value.begin(), value.end(), is_not_space));
    value.erase(std::find_if(value.rbegin(), value.rend(), is_not_space).base(), value.end());
    return value;
}

std::string lowercase(std::string value) {
    std::transform(value.begin(), value.end(), value.begin(), [](unsigned char character) {
        return static_cast<char>(std::tolower(character));
    });
    return value;
}

bool parse_bool(const std::string& value, bool& result) {
    const auto normalized = lowercase(trim(value));
    if (normalized == "yes" || normalized == "true" || normalized == "1" || normalized == "on") {
        result = true;
        return true;
    }
    if (normalized == "no" || normalized == "false" || normalized == "0" || normalized == "off") {
        result = false;
        return true;
    }
    return false;
}

const char* yes_no(bool value) {
    return value ? "yes" : "no";
}

} // namespace

bool load_application_config(const std::string& path,
                             ApplicationConfig& config,
                             std::string& error) {
    error.clear();
    std::ifstream input(path);
    if (!input) {
        error = "could not open file";
        return false;
    }

    std::string section;
    std::string line;
    std::size_t line_number = 0;
    while (std::getline(input, line)) {
        ++line_number;
        line = trim(line);
        if (line.empty() || line.front() == '#' || line.front() == ';') {
            continue;
        }
        if (line.front() == '[' && line.back() == ']') {
            section = lowercase(trim(line.substr(1, line.size() - 2)));
            continue;
        }
        const auto separator = line.find('=');
        if (separator == std::string::npos) {
            continue;
        }
        const auto key = lowercase(trim(line.substr(0, separator)));
        const auto value = trim(line.substr(separator + 1));
        bool ok = true;
        if (section == "application" && key == "dark_mode") {
            ok = parse_bool(value, config.dark_mode);
        } else if (section == "localsend" && key == "alias") {
            config.alias = value;
        } else if (section == "localsend" && key == "download_dir") {
            config.download_dir = value;
        } else if (section == "localsend" && key == "https") {
            ok = parse_bool(value, config.https);
        } else if (section == "localsend" && key == "auto_accept") {
            ok = parse_bool(value, config.auto_accept);
        }
        if (!ok) {
            error = "invalid " + key + " value at line " + std::to_string(line_number);
            return false;
        }
    }
    return true;
}

bool save_application_config(const std::string& path,
                             const ApplicationConfig& config,
                             std::string& error) {
    error.clear();
    const std::filesystem::path config_path(path);
    if (const auto parent = config_path.parent_path(); !parent.empty()) {
        std::error_code filesystem_error;
        std::filesystem::create_directories(parent, filesystem_error);
        if (filesystem_error) {
            error = "could not create parent directory: " + filesystem_error.message();
            return false;
        }
    }

    std::ofstream output(path, std::ios::trunc);
    if (!output) {
        error = "could not open file for writing";
        return false;
    }
    output << "[application]\n"
           << "dark_mode=" << yes_no(config.dark_mode) << "\n\n"
           << "[localsend]\n"
           << "alias=" << config.alias << "\n"
           << "download_dir=" << config.download_dir << "\n"
           << "https=" << yes_no(config.https) << "\n"
           << "auto_accept=" << yes_no(config.auto_accept) << "\n";
    if (!output) {
        error = "failed while writing file";
        return false;
    }
    return true;
}

} // namespace app
