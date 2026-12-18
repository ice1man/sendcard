/*
 * SPDX-FileCopyrightText: 2026 M5Stack Technology CO LTD
 * SPDX-FileCopyrightText: 2026 Ice Cube Labs
 *
 * SPDX-License-Identifier: MIT
 */

#include "base_screen.h"

#include "asset_manager.h"
#include "bindings.h"
#include "service.h"

namespace screen {

BaseScreen::BaseScreen(viewmodel::BaseViewModel& view_model, app::AssetManager& assets)
    : view_model_(view_model), assets_(assets), colors_(view::palette(view_model.is_dark_mode())) {}

BaseScreen::~BaseScreen() {
    title_bar_.reset();
    if (root_ && lv_obj_is_valid(root_)) {
        lv_obj_delete(root_);
    }
}

void BaseScreen::init() {
    if (root_) {
        return;
    }

    root_ = lv_obj_create(nullptr);
    lv_obj_remove_style_all(root_);
    lv_obj_clear_flag(root_, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_size(root_, view::kScreenWidth, view::kScreenHeight);
    reactive::bind_theme(root_, view_model_.dark_mode_subject(), reactive::ThemeRole::Screen);

    title_bar_ = std::make_unique<view::widgets::TitleBar>(root_, view_model_, assets_);
    title_bar_->build();

    content_ = lv_obj_create(root_);
    lv_obj_remove_style_all(content_);
    lv_obj_set_size(content_, LV_PCT(100), view::kScreenHeight - view::kTitleBarHeight - view::kNavBarHeight);
    lv_obj_align(content_, LV_ALIGN_TOP_MID, 0, view::kTitleBarHeight);
    lv_obj_clear_flag(content_, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_style_pad_hor(content_, 6, 0);
    lv_obj_set_style_pad_ver(content_, 3, 0);
    reactive::bind_theme(content_, view_model_.dark_mode_subject(), reactive::ThemeRole::Surface);

    auto* hint_bar = lv_obj_create(root_);
    lv_obj_remove_style_all(hint_bar);
    lv_obj_set_size(hint_bar, LV_PCT(100), view::kNavBarHeight);
    lv_obj_align(hint_bar, LV_ALIGN_BOTTOM_MID, 0, 0);
    lv_obj_clear_flag(hint_bar, LV_OBJ_FLAG_SCROLLABLE);
    reactive::bind_theme(hint_bar, view_model_.dark_mode_subject(), reactive::ThemeRole::Bar);

    hint_label_ = lv_label_create(hint_bar);
    lv_label_set_long_mode(hint_label_, LV_LABEL_LONG_DOT);
    lv_obj_set_width(hint_label_, view::kScreenWidth - 10);
    lv_obj_set_style_text_font(hint_label_, font(10), 0);
    lv_obj_set_style_text_color(hint_label_, colors_.text_disabled, 0);
    lv_obj_align(hint_label_, LV_ALIGN_LEFT_MID, 5, 0);

    build_content(content_);
    set_hint(hint_text());
}

void BaseScreen::refresh(const localsend::Snapshot&) {}

void BaseScreen::set_hint(const char* text) {
    if (hint_label_) {
        lv_label_set_text(hint_label_, text ? text : "");
    }
}

lv_obj_t* BaseScreen::root() const {
    return root_;
}

viewmodel::BaseViewModel& BaseScreen::view_model() {
    return view_model_;
}

localsend::Service& BaseScreen::service() {
    return view_model_.service();
}

app::AssetManager& BaseScreen::assets() {
    return assets_;
}

const lv_font_t* BaseScreen::font(uint32_t size, bool bold) {
    auto* loaded = assets_.load_standard_font(size, bold ? app::StandardFontWeight::Bold : app::StandardFontWeight::Regular);
    if (loaded) {
        return loaded;
    }
    if (size <= 10) return &lv_font_montserrat_10;
    if (size <= 12) return &lv_font_montserrat_12;
    if (size <= 14) return &lv_font_montserrat_14;
    if (size <= 16) return &lv_font_montserrat_16;
    if (size <= 18) return &lv_font_montserrat_18;
    return &lv_font_montserrat_20;
}

lv_obj_t* BaseScreen::make_label(lv_obj_t* parent, uint32_t size, bool bold, bool dim) {
    auto* label = lv_label_create(parent);
    lv_obj_set_style_text_font(label, font(size, bold), 0);
    lv_obj_set_style_text_color(label, dim ? colors_.text_disabled : colors_.text, 0);
    return label;
}

} // namespace screen
