// SPDX-FileCopyrightText: 2026 Ice Cube Labs
//
// SPDX-License-Identifier: Apache-2.0

#include "screens.h"

#include "util.h"

namespace screen {

PeersScreen::PeersScreen(viewmodel::BaseViewModel& view_model, app::AssetManager& assets)
    : BaseScreen(view_model, assets) {
    init();
}

void PeersScreen::build_content(lv_obj_t* content) {
    summary_label_ = make_label(content, 12, true);
    lv_label_set_long_mode(summary_label_, LV_LABEL_LONG_DOT);
    lv_obj_set_width(summary_label_, LV_PCT(100));
    lv_obj_align(summary_label_, LV_ALIGN_TOP_LEFT, 0, 0);

    status_label_ = make_label(content, 11, false, true);
    lv_label_set_long_mode(status_label_, LV_LABEL_LONG_DOT);
    lv_obj_set_width(status_label_, LV_PCT(100));
    lv_obj_align(status_label_, LV_ALIGN_TOP_LEFT, 0, 18);

    list_ = std::make_unique<view::widgets::SelectList>(content, 308, 88, font(13), colors(), 22);
    lv_obj_align(list_->root(), LV_ALIGN_TOP_LEFT, 0, 36);
    list_->set_empty_text("Looking for devices...\nOpen LocalSend on your phone or PC (same Wi-Fi). S scans the network.");

    const auto& vm = view_model();
    std::string summary;
    if (vm.pending_is_text) {
        summary = "Message (" + std::to_string(vm.pending_text.size()) + " chars)";
    } else {
        uint64_t total = 0;
        std::error_code ec;
        for (const auto& path : vm.pending_files) {
            if (std::filesystem::is_regular_file(path, ec)) {
                total += std::filesystem::file_size(path, ec);
            }
        }
        summary = vm.pending_files.size() == 1
                      ? vm.pending_files.front().filename().string()
                      : std::to_string(vm.pending_files.size()) + " items";
        if (total) {
            summary += "  (" + localsend::human_size(total) + (vm.pending_files.size() > 1 ? "+" : "") + ")";
        }
    }
    lv_label_set_text(summary_label_, ("Send " + summary).c_str());
}

void PeersScreen::refresh(const localsend::Snapshot& snap) {
    scanning_ = snap.scanning;
    if (!error_.empty()) {
        lv_label_set_text(status_label_, error_.c_str());
        lv_obj_set_style_text_color(status_label_, colors().error, 0);
    } else {
        std::string status = std::to_string(snap.peers.size()) + (snap.peers.size() == 1 ? " device" : " devices");
        if (snap.scanning) {
            status += "  -  scanning network...";
        }
        lv_label_set_text(status_label_, status.c_str());
        lv_obj_set_style_text_color(status_label_, colors().text_disabled, 0);
    }

    // Keep the highlighted device when the list changes.
    std::string selected_fingerprint;
    if (list_->selected() < static_cast<int>(peers_.size())) {
        selected_fingerprint = peers_[static_cast<std::size_t>(list_->selected())].info.fingerprint;
    }
    bool changed = snap.peers.size() != peers_.size();
    for (std::size_t i = 0; !changed && i < peers_.size(); ++i) {
        changed = peers_[i].info.fingerprint != snap.peers[i].info.fingerprint ||
                  peers_[i].info.alias != snap.peers[i].info.alias || peers_[i].ip != snap.peers[i].ip;
    }
    if (!changed) {
        return;
    }
    peers_ = snap.peers;
    std::vector<view::widgets::ListItem> items;
    int selected = 0;
    for (std::size_t i = 0; i < peers_.size(); ++i) {
        const auto& peer = peers_[i];
        const auto model = peer.info.device_model.empty() ? peer.info.device_type : peer.info.device_model;
        items.push_back({peer.info.alias, model + "  " + peer.ip});
        if (peer.info.fingerprint == selected_fingerprint) {
            selected = static_cast<int>(i);
        }
    }
    list_->set_items(std::move(items));
    list_->set_selected(selected);
}

void PeersScreen::send_to_selected() {
    const int index = list_->selected();
    if (index < 0 || index >= static_cast<int>(peers_.size())) {
        return;
    }
    const auto& fingerprint = peers_[static_cast<std::size_t>(index)].info.fingerprint;
    auto& vm = view_model();
    service().dismiss_transfer();
    std::string error;
    const bool ok = vm.pending_is_text ? service().send_text(fingerprint, vm.pending_text, error)
                                       : service().send_files(fingerprint, vm.pending_files, error);
    if (!ok) {
        error_ = error;
        lv_label_set_text(status_label_, error_.c_str());
        lv_obj_set_style_text_color(status_label_, colors().error, 0);
        return;
    }
    vm.navigate(model::AppPage::Transfer);
}

bool PeersScreen::handle_key(uint32_t key) {
    switch (key) {
        case LV_KEY_UP: list_->move(-1); return true;
        case LV_KEY_DOWN: list_->move(1); return true;
        case LV_KEY_ENTER: send_to_selected(); return true;
        case 'r': case 'R':
            error_.clear();
            service().refresh_peers();
            return true;
        case 's': case 'S':
            error_.clear();
            service().scan_subnet();
            return true;
        case LV_KEY_ESC:
            view_model().navigate(view_model().pending_is_text ? model::AppPage::Text : model::AppPage::Files);
            return true;
        default:
            return false;
    }
}

HelpRows PeersScreen::help_rows() const {
    return {
        {"UP / DOWN", "Choose device"},
        {"ENTER", "Send"},
        {"R", "Refresh (announce again)"},
        {"S", "Scan subnet (no multicast)"},
        {"ESC", "Back"},
    };
}

// ---------------------------------------------------------------------------

TextScreen::TextScreen(viewmodel::BaseViewModel& view_model, app::AssetManager& assets)
    : BaseScreen(view_model, assets) {
    init();
}

void TextScreen::build_content(lv_obj_t* content) {
    textarea_ = lv_textarea_create(content);
    lv_obj_set_size(textarea_, 308, 122);
    lv_obj_align(textarea_, LV_ALIGN_TOP_LEFT, 0, 0);
    lv_obj_set_style_text_font(textarea_, font(14), 0);
    lv_obj_set_style_text_color(textarea_, colors().text, 0);
    lv_obj_set_style_bg_color(textarea_, colors().button, 0);
    lv_obj_set_style_border_color(textarea_, colors().primary, 0);
    lv_obj_set_style_border_width(textarea_, 1, 0);
    lv_obj_set_style_pad_all(textarea_, 6, 0);
    lv_textarea_set_placeholder_text(textarea_, "Type your message...");
    lv_textarea_set_text(textarea_, view_model().pending_text.c_str());
    lv_obj_add_state(textarea_, LV_STATE_FOCUSED); // shows the cursor
}

bool TextScreen::handle_key(uint32_t key) {
    auto& vm = view_model();
    switch (key) {
        case LV_KEY_ESC:
            vm.pending_text = lv_textarea_get_text(textarea_);
            vm.navigate(model::AppPage::Home);
            return true;
        case LV_KEY_ENTER: {
            vm.pending_text = lv_textarea_get_text(textarea_);
            if (vm.pending_text.empty()) {
                return true;
            }
            vm.pending_is_text = true;
            vm.navigate(model::AppPage::Peers);
            return true;
        }
        case LV_KEY_BACKSPACE: lv_textarea_delete_char(textarea_); return true;
        case LV_KEY_DEL: lv_textarea_delete_char_forward(textarea_); return true;
        case LV_KEY_LEFT: lv_textarea_cursor_left(textarea_); return true;
        case LV_KEY_RIGHT: lv_textarea_cursor_right(textarea_); return true;
        case LV_KEY_UP: lv_textarea_cursor_up(textarea_); return true;
        case LV_KEY_DOWN: lv_textarea_cursor_down(textarea_); return true;
        case LV_KEY_HOME: lv_textarea_set_cursor_pos(textarea_, 0); return true;
        case LV_KEY_END: lv_textarea_set_cursor_pos(textarea_, LV_TEXTAREA_CURSOR_LAST); return true;
        default:
            break;
    }
    if ((key & 0xFFU) >= 0xC0U) {
        // Non-ASCII keys arrive as packed UTF-8 bytes (simulator).
        char utf8[5] = {};
        for (int i = 0; i < 4; ++i) {
            utf8[i] = static_cast<char>((key >> (8 * i)) & 0xFFU);
        }
        lv_textarea_add_text(textarea_, utf8);
        return true;
    }
    if (key >= 0x20 && key < 0x7F) {
        lv_textarea_add_char(textarea_, key);
        return true;
    }
    return false;
}

HelpRows TextScreen::help_rows() const {
    return {
        {"Type", "Write the message"},
        {"ENTER", "Choose device to send to"},
        {"FN + Z / C", "Move cursor"},
        {"BS", "Delete"},
        {"ESC", "Back (keeps draft)"},
    };
}

} // namespace screen
