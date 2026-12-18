// SPDX-FileCopyrightText: 2026 Ice Cube Labs
//
// SPDX-License-Identifier: Apache-2.0

#include "select_list.h"

#include <algorithm>

namespace view::widgets {

SelectList::SelectList(lv_obj_t* parent,
                       int32_t width,
                       int32_t height,
                       const lv_font_t* font,
                       const ThemePalette& colors,
                       int32_t row_height)
    : font_(font), colors_(colors), row_height_(row_height) {
    container_ = lv_obj_create(parent);
    lv_obj_remove_style_all(container_);
    lv_obj_set_size(container_, width, height);
    lv_obj_set_flex_flow(container_, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_scrollbar_mode(container_, LV_SCROLLBAR_MODE_ACTIVE);
    lv_obj_set_style_pad_row(container_, 0, 0);
    lv_obj_add_flag(container_, LV_OBJ_FLAG_SCROLLABLE);

    empty_label_ = lv_label_create(container_);
    lv_obj_set_width(empty_label_, LV_PCT(100));
    lv_label_set_long_mode(empty_label_, LV_LABEL_LONG_WRAP);
    lv_obj_set_style_text_font(empty_label_, font_, 0);
    lv_obj_set_style_text_color(empty_label_, colors_.text_disabled, 0);
    lv_obj_set_style_pad_all(empty_label_, 6, 0);
    lv_label_set_text(empty_label_, "Nothing here");
}

void SelectList::set_empty_text(const std::string& text) {
    lv_label_set_text(empty_label_, text.c_str());
}

void SelectList::set_items(std::vector<ListItem> items) {
    items_ = std::move(items);
    selected_ = std::clamp(selected_, 0, std::max(0, size() - 1));
    rebuild();
}

void SelectList::rebuild() {
    for (auto* row : rows_) {
        lv_obj_delete(row);
    }
    rows_.clear();

    if (items_.empty()) {
        lv_obj_remove_flag(empty_label_, LV_OBJ_FLAG_HIDDEN);
        return;
    }
    lv_obj_add_flag(empty_label_, LV_OBJ_FLAG_HIDDEN);

    for (const auto& item : items_) {
        auto* row = lv_obj_create(container_);
        lv_obj_remove_style_all(row);
        lv_obj_set_size(row, LV_PCT(100), row_height_);
        lv_obj_set_style_radius(row, 4, 0);
        lv_obj_set_style_pad_hor(row, 6, 0);
        lv_obj_clear_flag(row, LV_OBJ_FLAG_SCROLLABLE);

        auto* detail = lv_label_create(row);
        lv_label_set_text(detail, item.detail.c_str());
        lv_obj_set_style_text_font(detail, font_, 0);
        lv_obj_set_style_text_color(detail, colors_.text_disabled, 0);
        lv_obj_align(detail, LV_ALIGN_RIGHT_MID, 0, 0);
        lv_obj_update_layout(detail);
        const int32_t detail_width = item.detail.empty() ? 0 : lv_obj_get_width(detail) + 8;

        auto* text = lv_label_create(row);
        const std::string prefix = item.marked ? "[x] " : "";
        lv_label_set_text(text, (prefix + item.text).c_str());
        lv_label_set_long_mode(text, LV_LABEL_LONG_DOT);
        lv_obj_set_width(text, std::max<int32_t>(40, lv_obj_get_content_width(container_) - 12 - detail_width));
        lv_obj_set_style_text_font(text, font_, 0);
        lv_obj_set_style_text_color(text, item.accent || item.marked ? colors_.primary : colors_.text, 0);
        lv_obj_align(text, LV_ALIGN_LEFT_MID, 0, 0);

        rows_.push_back(row);
    }
    apply_selection();
}

void SelectList::move(int delta) {
    if (items_.empty()) {
        return;
    }
    const int count = size();
    selected_ = ((selected_ + delta) % count + count) % count;
    apply_selection();
}

void SelectList::set_selected(int index) {
    selected_ = std::clamp(index, 0, std::max(0, size() - 1));
    apply_selection();
}

void SelectList::apply_selection() {
    for (int i = 0; i < static_cast<int>(rows_.size()); ++i) {
        auto* row = rows_[static_cast<std::size_t>(i)];
        const bool active = i == selected_;
        lv_obj_set_style_bg_opa(row, active ? LV_OPA_COVER : LV_OPA_TRANSP, 0);
        lv_obj_set_style_bg_color(row, colors_.button, 0);
        lv_obj_set_style_border_width(row, active ? 1 : 0, 0);
        lv_obj_set_style_border_color(row, colors_.primary, 0);
    }
    if (selected_ >= 0 && selected_ < static_cast<int>(rows_.size())) {
        lv_obj_scroll_to_view(rows_[static_cast<std::size_t>(selected_)], LV_ANIM_OFF);
    }
}

} // namespace view::widgets
