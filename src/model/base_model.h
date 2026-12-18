/*
 * SPDX-FileCopyrightText: 2026 M5Stack Technology CO LTD
 * SPDX-FileCopyrightText: 2026 Ice Cube Labs
 *
 * SPDX-License-Identifier: MIT
 */

#pragma once

namespace model {

enum class AppPage {
    Home = 0,
    Files,
    Peers,
    Text,
    Transfer,
    Incoming,
    Received,
    Settings,
    Message,
};

const char* page_title(AppPage page);

class BaseModel {
public:
    bool dark_mode() const;
    void set_dark_mode(bool enabled);

    AppPage current_page() const;
    void set_current_page(AppPage page);

private:
    bool dark_mode_ = false;
    AppPage current_page_ = AppPage::Home;
};

} // namespace model
