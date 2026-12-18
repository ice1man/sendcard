// SPDX-FileCopyrightText: 2026 Ice Cube Labs
//
// SPDX-License-Identifier: Apache-2.0
//
// Keyboard driven list: one highlighted row, scrolls to keep it visible.

#pragma once

#include "theme.h"

#include "lvgl.h"

#include <string>
#include <vector>

namespace view::widgets {

struct ListItem {
    std::string text;
    std::string detail;   // right aligned, dimmed
    bool marked{false};   // drawn with a check mark (multi-select)
    bool accent{false};   // drawn in the primary color
};

class SelectList {
public:
    SelectList(lv_obj_t* parent,
               int32_t width,
               int32_t height,
               const lv_font_t* font,
               const ThemePalette& colors,
               int32_t row_height = 20);

    void set_items(std::vector<ListItem> items);
    void set_empty_text(const std::string& text);
    void move(int delta);
    void set_selected(int index);
    int selected() const { return selected_; }
    int size() const { return static_cast<int>(items_.size()); }
    lv_obj_t* root() const { return container_; }

private:
    void rebuild();
    void apply_selection();

    lv_obj_t* container_{nullptr};
    lv_obj_t* empty_label_{nullptr};
    std::vector<lv_obj_t*> rows_;
    std::vector<ListItem> items_;
    const lv_font_t* font_;
    ThemePalette colors_;
    int32_t row_height_;
    int selected_{0};
};

} // namespace view::widgets
