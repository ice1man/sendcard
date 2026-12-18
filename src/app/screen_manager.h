/*
 * SPDX-FileCopyrightText: 2026 M5Stack Technology CO LTD
 * SPDX-FileCopyrightText: 2026 Ice Cube Labs
 *
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include "asset_manager.h"
#include "base_screen.h"
#include "base_viewmodel.h"
#include "lvgl.h"

#include <cstdint>
#include <memory>

namespace localsend {
struct Snapshot;
}

namespace app {

class ScreenManager {
public:
    ScreenManager(viewmodel::BaseViewModel& view_model, AssetManager& assets);
    ~ScreenManager();

    ScreenManager(const ScreenManager&) = delete;
    ScreenManager& operator=(const ScreenManager&) = delete;

    void start();
    bool handle_key(uint32_t key);
    screen::BaseScreen* current() const { return current_screen_.get(); }

    void request_page(model::AppPage page);
    void request_rebuild();
    void flush_requested_page();

private:
    std::unique_ptr<screen::BaseScreen> create_screen(model::AppPage page);
    void poll(bool force);
    void automate(const localsend::Snapshot& snapshot);
    void show_received_text(const localsend::Snapshot& snapshot);
    static void poll_timer_cb(lv_timer_t* timer);

    viewmodel::BaseViewModel& view_model_;
    AssetManager& assets_;
    std::unique_ptr<screen::BaseScreen> current_screen_;
    lv_observer_t* page_observer_ = nullptr;
    lv_observer_t* theme_observer_ = nullptr;
    lv_timer_t* poll_timer_ = nullptr;
    model::AppPage requested_page_ = model::AppPage::Home;
    model::AppPage loaded_page_ = model::AppPage::Home;
    model::AppPage return_page_ = model::AppPage::Home;
    bool has_loaded_page_ = false;
    bool rebuild_requested_ = false;
    bool page_switch_scheduled_ = false;
    uint64_t last_revision_ = 0;
    uint32_t last_full_refresh_ = 0;
    uint64_t handled_transfer_id_ = 0;
};

} // namespace app
