/*
 * SPDX-FileCopyrightText: 2026 M5Stack Technology CO LTD
 * SPDX-FileCopyrightText: 2026 Ice Cube Labs
 *
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include "base_viewmodel.h"
#include "help_popup.h"
#include "theme.h"
#include "titlebar.h"
#include "lvgl.h"

#include <cstdint>
#include <memory>
#include <vector>

namespace app {
class AssetManager;
}

namespace localsend {
struct Snapshot;
class Service;
}

namespace screen {

class BaseScreen {
public:
    BaseScreen(viewmodel::BaseViewModel& view_model, app::AssetManager& assets);
    virtual ~BaseScreen();

    BaseScreen(const BaseScreen&) = delete;
    BaseScreen& operator=(const BaseScreen&) = delete;

    void init();
    lv_obj_t* root() const;

    // Keys arrive already translated (LV_KEY_* or a character). Return true
    // when handled.
    virtual bool handle_key(uint32_t key) = 0;
    // Called whenever LocalSend state changed (and periodically).
    virtual void refresh(const localsend::Snapshot& snapshot);
    // Text screens receive F/X/Z/C as letters instead of arrow aliases.
    virtual bool wants_text_input() const { return false; }
    virtual const char* help_badge() const { return ""; }
    virtual std::vector<view::widgets::HelpPopup::Row> help_rows() const { return {}; }

protected:
    virtual void build_content(lv_obj_t* content) = 0;
    virtual const char* hint_text() const { return ""; }
    void set_hint(const char* text);

    viewmodel::BaseViewModel& view_model();
    localsend::Service& service();
    app::AssetManager& assets();
    const view::ThemePalette& colors() const { return colors_; }
    const lv_font_t* font(uint32_t size, bool bold = false);
    lv_obj_t* make_label(lv_obj_t* parent, uint32_t size, bool bold = false, bool dim = false);

private:
    viewmodel::BaseViewModel& view_model_;
    app::AssetManager& assets_;
    view::ThemePalette colors_;
    lv_obj_t* root_{nullptr};
    lv_obj_t* content_{nullptr};
    lv_obj_t* hint_label_{nullptr};
    std::unique_ptr<view::widgets::TitleBar> title_bar_;
};

} // namespace screen
