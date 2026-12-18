/*
 * SPDX-FileCopyrightText: 2026 M5Stack Technology CO LTD
 * SPDX-FileCopyrightText: 2026 Ice Cube Labs
 *
 * SPDX-License-Identifier: MIT
 */

#include "base_viewmodel.h"

#include "service.h"

namespace viewmodel {

BaseViewModel::BaseViewModel(localsend::Service& service)
    : service_(service),
      title_subject_(model::page_title(model::AppPage::Home)),
      dark_mode_subject_(false),
      current_page_subject_(static_cast<int>(model::AppPage::Home)),
      quit_requested_subject_(false) {}

BaseViewModel::~BaseViewModel() = default;

lv_subject_t* BaseViewModel::title_subject() {
    return title_subject_.native();
}

lv_subject_t* BaseViewModel::dark_mode_subject() {
    return dark_mode_subject_.native();
}

lv_subject_t* BaseViewModel::current_page_subject() {
    return current_page_subject_.native();
}

lv_subject_t* BaseViewModel::quit_requested_subject() {
    return quit_requested_subject_.native();
}

bool BaseViewModel::is_dark_mode() const {
    return model_.dark_mode();
}

void BaseViewModel::set_dark_mode(bool enabled) {
    model_.set_dark_mode(enabled);
    dark_mode_subject_.set(enabled);
}

model::AppPage BaseViewModel::current_page() const {
    return model_.current_page();
}

void BaseViewModel::navigate(model::AppPage page) {
    model_.set_current_page(page);
    title_subject_.set(model::page_title(page));
    current_page_subject_.set(static_cast<int>(page));
}

void BaseViewModel::request_quit() {
    quit_requested_subject_.set(true);
}

localsend::Service& BaseViewModel::service() {
    return service_;
}

void BaseViewModel::save_settings(const localsend::Settings& settings) {
    service_.update_settings(settings);
    if (on_save_settings) {
        on_save_settings(settings, model_.dark_mode());
    }
}

} // namespace viewmodel
