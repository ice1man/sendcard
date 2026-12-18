// SPDX-FileCopyrightText: 2026 Ice Cube Labs
//
// SPDX-License-Identifier: Apache-2.0

#include "screens.h"

#include "util.h"

#include <ctime>

namespace screen {

std::string tail_ellipsis(const std::string& text, std::size_t max_chars) {
    if (text.size() <= max_chars || max_chars < 4) {
        return text;
    }
    return "..." + text.substr(text.size() - (max_chars - 3));
}

std::string format_time(std::time_t when) {
    char buffer[32] = {};
    std::tm local{};
    localtime_r(&when, &local);
    std::strftime(buffer, sizeof(buffer), "%H:%M", &local);
    return buffer;
}

HomeScreen::HomeScreen(viewmodel::BaseViewModel& view_model, app::AssetManager& assets)
    : BaseScreen(view_model, assets) {
    init();
}

void HomeScreen::build_content(lv_obj_t* content) {
    // Stack the header lines by real font height (fonts differ per platform).
    int32_t y = 0;
    const auto add_line = [&](lv_obj_t* label) {
        lv_label_set_long_mode(label, LV_LABEL_LONG_DOT);
        lv_obj_set_width(label, LV_PCT(100));
        lv_obj_align(label, LV_ALIGN_TOP_LEFT, 0, y);
        y += lv_font_get_line_height(lv_obj_get_style_text_font(label, LV_PART_MAIN)) + 1;
    };
    alias_label_ = make_label(content, 16, true);
    add_line(alias_label_);
    address_label_ = make_label(content, 11, false, true);
    add_line(address_label_);
    status_label_ = make_label(content, 11);
    add_line(status_label_);

    const int32_t height = view::kScreenHeight - view::kTitleBarHeight - view::kNavBarHeight - 6 - y - 2;
    menu_ = std::make_unique<view::widgets::SelectList>(content, 308, height, font(13), colors(), 18);
    lv_obj_align(menu_->root(), LV_ALIGN_TOP_LEFT, 0, y + 2);
    menu_->set_items({{"Send files"}, {"Send message"}, {"History"}, {"Settings"}});
}

void HomeScreen::refresh(const localsend::Snapshot& snap) {
    lv_label_set_text(alias_label_, snap.self.alias.c_str());

    std::string address = snap.addresses.empty() ? "No network" : snap.addresses.front();
    if (snap.addresses.size() > 1) {
        address += " (+" + std::to_string(snap.addresses.size() - 1) + ")";
    }
    address += "  :" + std::to_string(snap.self.port) + (snap.self.protocol == "https" ? "  HTTPS" : "  HTTP");
    lv_label_set_text(address_label_, address.c_str());

    if (!snap.server_error.empty()) {
        lv_label_set_text(status_label_, ("Error: " + snap.server_error).c_str());
        lv_obj_set_style_text_color(status_label_, colors().error, 0);
    } else if (snap.addresses.empty()) {
        lv_label_set_text(status_label_, "Waiting for Wi-Fi...");
        lv_obj_set_style_text_color(status_label_, colors().warning, 0);
    } else {
        const auto peers = snap.peers.size();
        const std::string text = "Visible in LocalSend  -  " + std::to_string(peers) + (peers == 1 ? " device" : " devices") + " nearby";
        lv_label_set_text(status_label_, text.c_str());
        lv_obj_set_style_text_color(status_label_, colors().success, 0);
    }

    if (snap.history.size() != history_count_ || snap.peers.size() != peer_count_) {
        history_count_ = snap.history.size();
        peer_count_ = snap.peers.size();
        const int selected = menu_->selected();
        menu_->set_items({
            {"Send files", "1"},
            {"Send message", "2"},
            {"History", history_count_ ? std::to_string(history_count_) + "  3" : "3"},
            {"Settings", "4"},
        });
        menu_->set_selected(selected);
    }
}

void HomeScreen::activate(int index) {
    auto& vm = view_model();
    switch (index) {
        case 0: vm.navigate(model::AppPage::Files); break;
        case 1: vm.navigate(model::AppPage::Text); break;
        case 2: vm.navigate(model::AppPage::Received); break;
        case 3: vm.navigate(model::AppPage::Settings); break;
        default: break;
    }
}

bool HomeScreen::handle_key(uint32_t key) {
    switch (key) {
        case LV_KEY_UP: menu_->move(-1); return true;
        case LV_KEY_DOWN: menu_->move(1); return true;
        case LV_KEY_ENTER: activate(menu_->selected()); return true;
        case '1': case '2': case '3': case '4': activate(static_cast<int>(key - '1')); return true;
        case 'r': case 'R': service().refresh_peers(); return true;
        default: return false;
    }
}

HelpRows HomeScreen::help_rows() const {
    return {
        {"UP / DOWN", "Move (or F / X)"},
        {"ENTER, 1-4", "Open"},
        {"R", "Announce to nearby devices"},
        {"HOLD ESC", "Exit"},
    };
}

} // namespace screen
