// SPDX-FileCopyrightText: 2026 Ice Cube Labs
//
// SPDX-License-Identifier: Apache-2.0

#include "screens.h"

#include "util.h"

namespace screen {

ReceivedScreen::ReceivedScreen(viewmodel::BaseViewModel& view_model, app::AssetManager& assets)
    : BaseScreen(view_model, assets) {
    init();
}

void ReceivedScreen::build_content(lv_obj_t* content) {
    list_ = std::make_unique<view::widgets::SelectList>(content, 308, 124, font(12), colors(), 20);
    lv_obj_align(list_->root(), LV_ALIGN_TOP_LEFT, 0, 0);
    list_->set_empty_text("Nothing sent or received yet.\nFiles are saved to the folder set in Settings.");
}

void ReceivedScreen::refresh(const localsend::Snapshot& snap) {
    const std::time_t newest = snap.history.empty() ? 0 : snap.history.front().when;
    if (snap.history.size() == count_ && newest == newest_) {
        return;
    }
    count_ = snap.history.size();
    newest_ = newest;
    history_ = snap.history;

    std::vector<view::widgets::ListItem> items;
    for (const auto& entry : history_) {
        view::widgets::ListItem item;
        item.text = std::string(entry.incoming ? "IN   " : "OUT  ") +
                    (entry.text ? "\"" + entry.content.substr(0, 60) + "\"" : entry.name);
        item.detail = (entry.text ? std::string{} : localsend::human_size(entry.size) + "  ") + format_time(entry.when);
        item.accent = entry.incoming;
        items.push_back(std::move(item));
    }
    const int selected = list_->selected();
    list_->set_items(std::move(items));
    list_->set_selected(selected);
}

bool ReceivedScreen::handle_key(uint32_t key) {
    switch (key) {
        case LV_KEY_UP: list_->move(-1); return true;
        case LV_KEY_DOWN: list_->move(1); return true;
        case LV_KEY_ENTER: {
            const int index = list_->selected();
            if (index < 0 || index >= static_cast<int>(history_.size())) {
                return true;
            }
            const auto& entry = history_[static_cast<std::size_t>(index)];
            auto& vm = view_model();
            const std::string direction = entry.incoming ? "From " : "To ";
            if (entry.text) {
                vm.message_title = direction + entry.peer_alias + "  " + format_time(entry.when);
                vm.message_body = entry.content;
            } else {
                vm.message_title = entry.name;
                vm.message_body = direction + entry.peer_alias + " at " + format_time(entry.when) + "\n" +
                                  localsend::human_size(entry.size) + "\n\n" + entry.path;
            }
            vm.message_return = model::AppPage::Received;
            vm.navigate(model::AppPage::Message);
            return true;
        }
        case LV_KEY_ESC:
            view_model().navigate(model::AppPage::Home);
            return true;
        default:
            return false;
    }
}

HelpRows ReceivedScreen::help_rows() const {
    return {
        {"UP / DOWN", "Move"},
        {"ENTER", "Show message / file details"},
        {"ESC", "Back"},
    };
}

// ---------------------------------------------------------------------------

MessageScreen::MessageScreen(viewmodel::BaseViewModel& view_model, app::AssetManager& assets)
    : BaseScreen(view_model, assets) {
    init();
}

void MessageScreen::build_content(lv_obj_t* content) {
    auto* title = make_label(content, 13, true);
    lv_label_set_long_mode(title, LV_LABEL_LONG_DOT);
    lv_obj_set_width(title, LV_PCT(100));
    lv_obj_set_style_text_color(title, colors().primary, 0);
    lv_label_set_text(title, view_model().message_title.c_str());

    scroller_ = lv_obj_create(content);
    lv_obj_remove_style_all(scroller_);
    lv_obj_set_size(scroller_, 308, 104);
    lv_obj_align(scroller_, LV_ALIGN_TOP_LEFT, 0, 20);
    lv_obj_set_scrollbar_mode(scroller_, LV_SCROLLBAR_MODE_AUTO);

    auto* body = make_label(scroller_, 13);
    lv_label_set_long_mode(body, LV_LABEL_LONG_WRAP);
    lv_obj_set_width(body, 300);
    lv_label_set_text(body, view_model().message_body.c_str());
}

bool MessageScreen::handle_key(uint32_t key) {
    switch (key) {
        case LV_KEY_UP: lv_obj_scroll_by_bounded(scroller_, 0, 32, LV_ANIM_OFF); return true;
        case LV_KEY_DOWN: lv_obj_scroll_by_bounded(scroller_, 0, -32, LV_ANIM_OFF); return true;
        case LV_KEY_ENTER:
        case LV_KEY_ESC:
            view_model().navigate(view_model().message_return);
            return true;
        default:
            return false;
    }
}

HelpRows MessageScreen::help_rows() const {
    return {
        {"UP / DOWN", "Scroll"},
        {"ENTER / ESC", "Close"},
    };
}

} // namespace screen
