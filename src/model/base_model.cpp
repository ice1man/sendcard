/*
 * SPDX-FileCopyrightText: 2026 M5Stack Technology CO LTD
 * SPDX-FileCopyrightText: 2026 Ice Cube Labs
 *
 * SPDX-License-Identifier: MIT
 */

#include "base_model.h"

namespace model {

const char* page_title(AppPage page) {
    switch (page) {
        case AppPage::Home: return "sendCard";
        case AppPage::Files: return "Pick files";
        case AppPage::Peers: return "Send to";
        case AppPage::Text: return "Message";
        case AppPage::Transfer: return "Transfer";
        case AppPage::Incoming: return "Incoming";
        case AppPage::Received: return "History";
        case AppPage::Settings: return "Settings";
        case AppPage::Message: return "Message";
    }
    return "sendCard";
}

bool BaseModel::dark_mode() const {
    return dark_mode_;
}

void BaseModel::set_dark_mode(bool enabled) {
    dark_mode_ = enabled;
}

AppPage BaseModel::current_page() const {
    return current_page_;
}

void BaseModel::set_current_page(AppPage page) {
    current_page_ = page;
}

} // namespace model
