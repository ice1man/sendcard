// SPDX-FileCopyrightText: 2026 Ice Cube Labs
//
// SPDX-License-Identifier: Apache-2.0

#include "screens.h"

#include "util.h"

#include <algorithm>
#include <cstdlib>

namespace screen {
namespace {

constexpr std::size_t kMaxEntries = 400;

std::filesystem::path home_dir() {
    const char* home = std::getenv("HOME");
    return home && *home ? std::filesystem::path(home) : std::filesystem::path("/");
}

} // namespace

FilesScreen::FilesScreen(viewmodel::BaseViewModel& view_model, app::AssetManager& assets)
    : BaseScreen(view_model, assets) {
    for (const auto& path : view_model.pending_is_text ? std::vector<std::filesystem::path>{} : view_model.pending_files) {
        marked_.insert(path);
    }
    init();
}

void FilesScreen::build_content(lv_obj_t* content) {
    path_label_ = make_label(content, 11, false, true);
    lv_obj_set_width(path_label_, 308);
    lv_label_set_long_mode(path_label_, LV_LABEL_LONG_CLIP);
    lv_obj_align(path_label_, LV_ALIGN_TOP_LEFT, 0, 0);

    count_label_ = make_label(content, 11, true);
    lv_obj_set_style_text_color(count_label_, colors().primary, 0);
    lv_obj_align(count_label_, LV_ALIGN_TOP_RIGHT, 0, 0);

    list_ = std::make_unique<view::widgets::SelectList>(content, 308, 108, font(12), colors(), 18);
    lv_obj_align(list_->root(), LV_ALIGN_TOP_LEFT, 0, 16);

    std::error_code ec;
    auto start = view_model().browse_dir;
    if (start.empty() || !std::filesystem::is_directory(start, ec)) {
        start = home_dir();
    }
    load(start);
}

void FilesScreen::load(const std::filesystem::path& dir, const std::string& select_name) {
    std::error_code ec;
    std::vector<Entry> entries;
    std::filesystem::directory_iterator it(dir, std::filesystem::directory_options::skip_permission_denied, ec);
    if (ec) {
        list_->set_empty_text("Cannot open folder: " + ec.message());
    } else {
        list_->set_empty_text("Empty folder");
        for (; it != std::filesystem::directory_iterator() && entries.size() < kMaxEntries; it.increment(ec)) {
            if (ec) {
                break;
            }
            const auto name = it->path().filename().string();
            if (name.empty() || name.front() == '.') {
                continue;
            }
            Entry entry;
            entry.path = it->path();
            entry.name = name;
            entry.directory = it->is_directory(ec);
            if (!entry.directory) {
                if (!it->is_regular_file(ec)) {
                    continue;
                }
                entry.size = it->file_size(ec);
            }
            entries.push_back(std::move(entry));
        }
    }
    std::sort(entries.begin(), entries.end(), [](const Entry& a, const Entry& b) {
        if (a.directory != b.directory) {
            return a.directory;
        }
        return localsend::to_lower(a.name) < localsend::to_lower(b.name);
    });

    dir_ = dir;
    view_model().browse_dir = dir;
    entries_ = std::move(entries);

    int selected = 0;
    for (std::size_t i = 0; i < entries_.size(); ++i) {
        if (entries_[i].name == select_name) {
            selected = static_cast<int>(i);
        }
    }
    render();
    list_->set_selected(selected);
}

void FilesScreen::render() {
    const int selected = list_->selected();
    std::vector<view::widgets::ListItem> items;
    items.reserve(entries_.size());
    for (const auto& entry : entries_) {
        view::widgets::ListItem item;
        item.text = entry.directory ? entry.name + "/" : entry.name;
        item.detail = entry.directory ? "" : localsend::human_size(entry.size);
        item.accent = entry.directory;
        item.marked = marked_.count(entry.path) != 0;
        items.push_back(std::move(item));
    }
    list_->set_items(std::move(items));
    list_->set_selected(selected);

    lv_label_set_text(count_label_, marked_.empty() ? "" : (std::to_string(marked_.size()) + " marked").c_str());
    lv_label_set_text(path_label_, tail_ellipsis(dir_.string(), marked_.empty() ? 44 : 32).c_str());
}

void FilesScreen::toggle_current() {
    const int index = list_->selected();
    if (index < 0 || index >= static_cast<int>(entries_.size())) {
        return;
    }
    const auto& path = entries_[static_cast<std::size_t>(index)].path;
    if (!marked_.erase(path)) {
        marked_.insert(path);
    }
    render();
    list_->move(1);
}

void FilesScreen::go_up() {
    const auto parent = dir_.parent_path();
    if (!parent.empty() && parent != dir_) {
        load(parent, dir_.filename().string());
    }
}

void FilesScreen::continue_to_peers() {
    if (marked_.empty()) {
        // Nothing marked: send the highlighted entry.
        const int index = list_->selected();
        if (index < 0 || index >= static_cast<int>(entries_.size())) {
            return;
        }
        marked_.insert(entries_[static_cast<std::size_t>(index)].path);
    }
    auto& vm = view_model();
    vm.pending_files.assign(marked_.begin(), marked_.end());
    vm.pending_is_text = false;
    vm.navigate(model::AppPage::Peers);
}

bool FilesScreen::handle_key(uint32_t key) {
    switch (key) {
        case LV_KEY_UP: list_->move(-1); return true;
        case LV_KEY_DOWN: list_->move(1); return true;
        case LV_KEY_LEFT:
        case LV_KEY_BACKSPACE:
            go_up();
            return true;
        case LV_KEY_RIGHT:
        case LV_KEY_ENTER: {
            const int index = list_->selected();
            if (index < 0 || index >= static_cast<int>(entries_.size())) {
                return true;
            }
            const auto& entry = entries_[static_cast<std::size_t>(index)];
            if (entry.directory) {
                load(entry.path);
            } else if (key == LV_KEY_ENTER) {
                toggle_current();
            }
            return true;
        }
        case ' ':
            toggle_current();
            return true;
        case 's': case 'S': case LV_KEY_NEXT: // Tab
            continue_to_peers();
            return true;
        case 'h': case 'H':
            load(home_dir());
            return true;
        case 'm': case 'M': {
            std::error_code ec;
            load(std::filesystem::is_directory("/media", ec) ? "/media" : "/mnt");
            return true;
        }
        case 'u': case 'U':
            marked_.clear();
            render();
            return true;
        case LV_KEY_ESC:
            view_model().navigate(model::AppPage::Home);
            return true;
        default:
            return false;
    }
}

HelpRows FilesScreen::help_rows() const {
    return {
        {"ENTER", "Open folder / mark file"},
        {"SPACE", "Mark file or whole folder"},
        {"BS / LEFT", "Parent folder"},
        {"S / TAB", "Continue: choose device"},
        {"H / M / U", "Home / media / unmark all"},
    };
}

} // namespace screen
