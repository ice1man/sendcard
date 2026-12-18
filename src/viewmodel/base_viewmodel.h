/*
 * SPDX-FileCopyrightText: 2026 M5Stack Technology CO LTD
 * SPDX-FileCopyrightText: 2026 Ice Cube Labs
 *
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include "base_model.h"
#include "subjects.h"

#include "lvgl.h"

#include <filesystem>
#include <functional>
#include <string>
#include <vector>

namespace localsend {
class Service;
struct Settings;
}

namespace viewmodel {

class BaseViewModel {
public:
    explicit BaseViewModel(localsend::Service& service);
    ~BaseViewModel();

    BaseViewModel(const BaseViewModel&) = delete;
    BaseViewModel& operator=(const BaseViewModel&) = delete;

    lv_subject_t* title_subject();
    lv_subject_t* dark_mode_subject();
    lv_subject_t* current_page_subject();
    lv_subject_t* quit_requested_subject();

    bool is_dark_mode() const;
    void set_dark_mode(bool enabled);

    model::AppPage current_page() const;
    void navigate(model::AppPage page);
    void request_quit();

    localsend::Service& service();
    // Applies settings to the service and persists them with the theme.
    void save_settings(const localsend::Settings& settings);
    std::function<void(const localsend::Settings&, bool dark_mode)> on_save_settings;

    // What the next send will deliver, chosen on the Files or Text page.
    std::vector<std::filesystem::path> pending_files;
    std::string pending_text;
    bool pending_is_text{false};
    // Last folder browsed in the file picker.
    std::filesystem::path browse_dir;

    // Content for the Message page.
    std::string message_title;
    std::string message_body;
    model::AppPage message_return{model::AppPage::Home};

private:
    localsend::Service& service_;
    model::BaseModel model_;
    reactive::StringSubject<32> title_subject_;
    reactive::BoolSubject dark_mode_subject_;
    reactive::IntSubject current_page_subject_;
    reactive::BoolSubject quit_requested_subject_;
};

} // namespace viewmodel
