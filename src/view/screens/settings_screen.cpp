// SPDX-FileCopyrightText: 2026 Ice Cube Labs
//
// SPDX-License-Identifier: Apache-2.0

#include "screens.h"

namespace screen {
namespace {

// Survives the page rebuild that a theme change causes.
int g_selected_row = 0;

enum Row { kAlias = 0, kFolder, kHttps, kAutoAccept, kDarkMode, kFingerprint, kRowCount };

const char* on_off(bool value) {
    return value ? "On" : "Off";
}

} // namespace

SettingsScreen::SettingsScreen(viewmodel::BaseViewModel& view_model, app::AssetManager& assets)
    : BaseScreen(view_model, assets) {
    init();
}

void SettingsScreen::build_content(lv_obj_t* content) {
    list_ = std::make_unique<view::widgets::SelectList>(content, 308, 124, font(12), colors(), 20);
    lv_obj_align(list_->root(), LV_ALIGN_TOP_LEFT, 0, 0);

    editor_ = lv_obj_create(content);
    lv_obj_remove_style_all(editor_);
    lv_obj_set_size(editor_, 308, 56);
    lv_obj_align(editor_, LV_ALIGN_BOTTOM_LEFT, 0, 0);
    lv_obj_set_style_bg_color(editor_, colors().surface, 0);
    lv_obj_set_style_bg_opa(editor_, LV_OPA_COVER, 0);
    lv_obj_clear_flag(editor_, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_flag(editor_, LV_OBJ_FLAG_HIDDEN);

    textarea_ = lv_textarea_create(editor_);
    lv_textarea_set_one_line(textarea_, true);
    lv_obj_set_size(textarea_, 308, 34);
    lv_obj_align(textarea_, LV_ALIGN_TOP_LEFT, 0, 4);
    lv_obj_set_style_text_font(textarea_, font(13), 0);
    lv_obj_set_style_text_color(textarea_, colors().text, 0);
    lv_obj_set_style_bg_color(textarea_, colors().button, 0);
    lv_obj_set_style_border_color(textarea_, colors().primary, 0);
    lv_obj_set_style_border_width(textarea_, 1, 0);
    lv_obj_add_state(textarea_, LV_STATE_FOCUSED);

    auto* hint = make_label(editor_, 10, false, true);
    lv_label_set_text(hint, "ENTER save   ESC cancel");
    lv_obj_align(hint, LV_ALIGN_BOTTOM_LEFT, 2, 0);

    render();
    list_->set_selected(g_selected_row);
}

void SettingsScreen::refresh(const localsend::Snapshot& snap) {
    if (fingerprint_ != snap.self.fingerprint) {
        fingerprint_ = snap.self.fingerprint;
        render();
    }
}

void SettingsScreen::render() {
    const auto settings = service().settings();
    const int selected = list_->selected();
    list_->set_items({
        {"Device name", settings.alias},
        {"Save to", tail_ellipsis(settings.download_dir.string(), 26)},
        {"Encryption (HTTPS)", on_off(settings.https)},
        {"Auto-accept incoming", on_off(settings.auto_accept)},
        {"Dark mode", on_off(view_model().is_dark_mode())},
        {"Fingerprint", fingerprint_.substr(0, 12)},
    });
    list_->set_selected(selected);
}

void SettingsScreen::activate(int index) {
    auto settings = service().settings();
    auto& vm = view_model();
    switch (index) {
        case kAlias:
            begin_edit(index, settings.alias);
            return;
        case kFolder:
            begin_edit(index, settings.download_dir.string());
            return;
        case kHttps:
            settings.https = !settings.https;
            break;
        case kAutoAccept:
            settings.auto_accept = !settings.auto_accept;
            break;
        case kDarkMode:
            // The screen manager rebuilds pages when the theme changes.
            vm.set_dark_mode(!vm.is_dark_mode());
            vm.save_settings(settings);
            return;
        default:
            return;
    }
    vm.save_settings(settings);
    render();
}

void SettingsScreen::begin_edit(int index, const std::string& value) {
    editing_ = index;
    lv_textarea_set_text(textarea_, value.c_str());
    lv_textarea_set_max_length(textarea_, index == kAlias ? 32 : 200);
    lv_obj_remove_flag(editor_, LV_OBJ_FLAG_HIDDEN);
    set_hint(index == kAlias ? "Name shown on other devices" : "Folder for received files");
}

void SettingsScreen::finish_edit(bool commit) {
    if (commit) {
        std::string value = lv_textarea_get_text(textarea_);
        while (!value.empty() && value.back() == ' ') {
            value.pop_back();
        }
        auto settings = service().settings();
        if (editing_ == kAlias && !value.empty()) {
            settings.alias = value;
            view_model().save_settings(settings);
        } else if (editing_ == kFolder && !value.empty()) {
            std::error_code ec;
            std::filesystem::create_directories(value, ec);
            if (ec && !std::filesystem::is_directory(value, ec)) {
                set_hint("Cannot create that folder");
                return;
            }
            settings.download_dir = value;
            view_model().save_settings(settings);
        }
    }
    editing_ = -1;
    lv_obj_add_flag(editor_, LV_OBJ_FLAG_HIDDEN);
    set_hint(hint_text());
    render();
}

bool SettingsScreen::handle_key(uint32_t key) {
    if (editing_ >= 0) {
        switch (key) {
            case LV_KEY_ENTER: finish_edit(true); return true;
            case LV_KEY_ESC: finish_edit(false); return true;
            case LV_KEY_BACKSPACE: lv_textarea_delete_char(textarea_); return true;
            case LV_KEY_DEL: lv_textarea_delete_char_forward(textarea_); return true;
            case LV_KEY_LEFT: lv_textarea_cursor_left(textarea_); return true;
            case LV_KEY_RIGHT: lv_textarea_cursor_right(textarea_); return true;
            default: break;
        }
        if (key >= 0x20 && key < 0x7F) {
            lv_textarea_add_char(textarea_, key);
        }
        return true;
    }
    switch (key) {
        case LV_KEY_UP: list_->move(-1); g_selected_row = list_->selected(); return true;
        case LV_KEY_DOWN: list_->move(1); g_selected_row = list_->selected(); return true;
        case LV_KEY_ENTER: activate(list_->selected()); return true;
        case LV_KEY_ESC: g_selected_row = 0; view_model().navigate(model::AppPage::Home); return true;
        default: return false;
    }
}

HelpRows SettingsScreen::help_rows() const {
    return {
        {"UP / DOWN", "Move"},
        {"ENTER", "Toggle or edit"},
        {"HTTPS", "Off only for old peers"},
        {"Auto-accept", "Skip the prompt"},
        {"ESC", "Back"},
    };
}

} // namespace screen
