// SPDX-FileCopyrightText: 2026 Ice Cube Labs
//
// SPDX-License-Identifier: Apache-2.0
//
// sendCard pages. Every page is keyboard driven; see help_rows() for keys.

#pragma once

#include "base_screen.h"
#include "select_list.h"
#include "service.h"

#include <chrono>
#include <filesystem>
#include <memory>
#include <set>
#include <string>
#include <vector>

namespace screen {

using HelpRows = std::vector<view::widgets::HelpPopup::Row>;

class HomeScreen : public BaseScreen {
public:
    HomeScreen(viewmodel::BaseViewModel& view_model, app::AssetManager& assets);
    bool handle_key(uint32_t key) override;
    void refresh(const localsend::Snapshot& snapshot) override;
    const char* help_badge() const override { return "HOME"; }
    HelpRows help_rows() const override;

private:
    void build_content(lv_obj_t* content) override;
    const char* hint_text() const override { return "ENTER open   R announce   hold ESC exit"; }
    void activate(int index);

    lv_obj_t* alias_label_{nullptr};
    lv_obj_t* address_label_{nullptr};
    lv_obj_t* status_label_{nullptr};
    std::unique_ptr<view::widgets::SelectList> menu_;
    std::size_t history_count_{static_cast<std::size_t>(-1)};
    std::size_t peer_count_{static_cast<std::size_t>(-1)};
};

class FilesScreen : public BaseScreen {
public:
    FilesScreen(viewmodel::BaseViewModel& view_model, app::AssetManager& assets);
    bool handle_key(uint32_t key) override;
    const char* help_badge() const override { return "FILES"; }
    HelpRows help_rows() const override;

private:
    struct Entry {
        std::filesystem::path path;
        std::string name;
        bool directory{false};
        uint64_t size{0};
    };

    void build_content(lv_obj_t* content) override;
    const char* hint_text() const override { return "ENTER open/mark  SPACE mark  BS up  S send"; }
    void load(const std::filesystem::path& dir, const std::string& select_name = {});
    void render();
    void toggle_current();
    void go_up();
    void continue_to_peers();

    lv_obj_t* path_label_{nullptr};
    lv_obj_t* count_label_{nullptr};
    std::unique_ptr<view::widgets::SelectList> list_;
    std::filesystem::path dir_;
    std::vector<Entry> entries_;
    std::set<std::filesystem::path> marked_;
};

class PeersScreen : public BaseScreen {
public:
    PeersScreen(viewmodel::BaseViewModel& view_model, app::AssetManager& assets);
    bool handle_key(uint32_t key) override;
    void refresh(const localsend::Snapshot& snapshot) override;
    const char* help_badge() const override { return "SEND TO"; }
    HelpRows help_rows() const override;

private:
    void build_content(lv_obj_t* content) override;
    const char* hint_text() const override { return "ENTER send   R refresh   S scan   ESC back"; }
    void send_to_selected();

    lv_obj_t* summary_label_{nullptr};
    lv_obj_t* status_label_{nullptr};
    std::unique_ptr<view::widgets::SelectList> list_;
    std::vector<localsend::Peer> peers_;
    std::string error_;
    bool scanning_{false};
};

class TextScreen : public BaseScreen {
public:
    TextScreen(viewmodel::BaseViewModel& view_model, app::AssetManager& assets);
    bool handle_key(uint32_t key) override;
    bool wants_text_input() const override { return true; }
    const char* help_badge() const override { return "MESSAGE"; }
    HelpRows help_rows() const override;

private:
    void build_content(lv_obj_t* content) override;
    const char* hint_text() const override { return "Type a message   ENTER choose device   ESC back"; }

    lv_obj_t* textarea_{nullptr};
};

class TransferScreen : public BaseScreen {
public:
    TransferScreen(viewmodel::BaseViewModel& view_model, app::AssetManager& assets);
    bool handle_key(uint32_t key) override;
    void refresh(const localsend::Snapshot& snapshot) override;
    const char* help_badge() const override { return "TRANSFER"; }
    HelpRows help_rows() const override;

private:
    void build_content(lv_obj_t* content) override;
    void close();

    lv_obj_t* heading_label_{nullptr};
    lv_obj_t* file_label_{nullptr};
    lv_obj_t* bar_{nullptr};
    lv_obj_t* stats_label_{nullptr};
    lv_obj_t* message_label_{nullptr};
    localsend::TransferStatus last_;
    bool final_{false};
    uint64_t speed_bytes_{0};
    std::chrono::steady_clock::time_point speed_time_{};
    double speed_{0.0};
};

class IncomingScreen : public BaseScreen {
public:
    IncomingScreen(viewmodel::BaseViewModel& view_model, app::AssetManager& assets);
    bool handle_key(uint32_t key) override;
    void refresh(const localsend::Snapshot& snapshot) override;
    const char* help_badge() const override { return "INCOMING"; }
    HelpRows help_rows() const override;

private:
    void build_content(lv_obj_t* content) override;
    const char* hint_text() const override { return "ENTER / Y accept      ESC / N decline"; }

    lv_obj_t* from_label_{nullptr};
    lv_obj_t* summary_label_{nullptr};
    lv_obj_t* body_label_{nullptr};
    uint64_t request_id_{0};
};

class ReceivedScreen : public BaseScreen {
public:
    ReceivedScreen(viewmodel::BaseViewModel& view_model, app::AssetManager& assets);
    bool handle_key(uint32_t key) override;
    void refresh(const localsend::Snapshot& snapshot) override;
    const char* help_badge() const override { return "HISTORY"; }
    HelpRows help_rows() const override;

private:
    void build_content(lv_obj_t* content) override;
    const char* hint_text() const override { return "ENTER details   ESC back"; }

    std::unique_ptr<view::widgets::SelectList> list_;
    std::deque<localsend::HistoryEntry> history_;
    std::time_t newest_{-1};
    std::size_t count_{static_cast<std::size_t>(-1)};
};

class SettingsScreen : public BaseScreen {
public:
    SettingsScreen(viewmodel::BaseViewModel& view_model, app::AssetManager& assets);
    bool handle_key(uint32_t key) override;
    void refresh(const localsend::Snapshot& snapshot) override;
    bool wants_text_input() const override { return editing_ >= 0; }
    const char* help_badge() const override { return "SETTINGS"; }
    HelpRows help_rows() const override;

private:
    void build_content(lv_obj_t* content) override;
    const char* hint_text() const override { return "ENTER change   ESC back"; }
    void render();
    void activate(int index);
    void begin_edit(int index, const std::string& value);
    void finish_edit(bool commit);

    std::unique_ptr<view::widgets::SelectList> list_;
    lv_obj_t* editor_{nullptr};
    lv_obj_t* textarea_{nullptr};
    int editing_{-1};
    std::string fingerprint_;
};

class MessageScreen : public BaseScreen {
public:
    MessageScreen(viewmodel::BaseViewModel& view_model, app::AssetManager& assets);
    bool handle_key(uint32_t key) override;
    const char* help_badge() const override { return "MESSAGE"; }
    HelpRows help_rows() const override;

private:
    void build_content(lv_obj_t* content) override;
    const char* hint_text() const override { return "UP/DOWN scroll   ENTER / ESC close"; }

    lv_obj_t* scroller_{nullptr};
};

// Shared helpers
std::string tail_ellipsis(const std::string& text, std::size_t max_chars);
std::string format_time(std::time_t when);

} // namespace screen
