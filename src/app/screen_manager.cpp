/*
 * SPDX-FileCopyrightText: 2026 M5Stack Technology CO LTD
 * SPDX-FileCopyrightText: 2026 Ice Cube Labs
 *
 * SPDX-License-Identifier: MIT
 */

#include "screen_manager.h"

#include "screens.h"
#include "service.h"
#include "theme.h"

namespace app {
namespace {

constexpr uint32_t kPollMs = 100;
constexpr uint32_t kFullRefreshMs = 1000;

void flush_requested_page_async(void* user_data) {
    auto* manager = static_cast<ScreenManager*>(user_data);
    if (manager) {
        manager->flush_requested_page();
    }
}

void current_page_observer(lv_observer_t* observer, lv_subject_t* subject) {
    auto* manager = static_cast<ScreenManager*>(lv_observer_get_target(observer));
    if (manager) {
        manager->request_page(static_cast<model::AppPage>(lv_subject_get_int(subject)));
    }
}

void dark_mode_observer(lv_observer_t* observer, lv_subject_t* subject) {
    auto* manager = static_cast<ScreenManager*>(lv_observer_get_target(observer));
    if (!manager) {
        return;
    }
    if (auto* display = lv_display_get_default()) {
        view::apply_lvgl_theme(display, lv_subject_get_int(subject) != 0);
    }
    manager->request_rebuild();
}

uint32_t navigation_alias(uint32_t key) {
    // Same aliases as the CardputerZero launcher on non-text pages.
    switch (key) {
        case 'f': case 'F': return LV_KEY_UP;
        case 'x': case 'X': return LV_KEY_DOWN;
        case 'z': case 'Z': return LV_KEY_LEFT;
        case 'c': case 'C': return LV_KEY_RIGHT;
        default: return key;
    }
}

} // namespace

ScreenManager::ScreenManager(viewmodel::BaseViewModel& view_model, AssetManager& assets)
    : view_model_(view_model), assets_(assets) {}

ScreenManager::~ScreenManager() {
    lv_async_call_cancel(flush_requested_page_async, this);
    if (poll_timer_) {
        lv_timer_delete(poll_timer_);
    }
    if (page_observer_) {
        lv_observer_remove(page_observer_);
    }
    if (theme_observer_) {
        lv_observer_remove(theme_observer_);
    }
    current_screen_.reset();
}

void ScreenManager::start() {
    if (page_observer_) {
        return;
    }
    // Both observers fire once on registration, which loads the first page.
    page_observer_ = lv_subject_add_observer_with_target(view_model_.current_page_subject(),
                                                         current_page_observer, this, nullptr);
    theme_observer_ = lv_subject_add_observer_with_target(view_model_.dark_mode_subject(),
                                                          dark_mode_observer, this, nullptr);
    poll_timer_ = lv_timer_create(poll_timer_cb, kPollMs, this);
}

void ScreenManager::request_page(model::AppPage page) {
    requested_page_ = page;
    if (!page_switch_scheduled_) {
        page_switch_scheduled_ = lv_async_call(flush_requested_page_async, this) == LV_RESULT_OK;
    }
}

void ScreenManager::request_rebuild() {
    rebuild_requested_ = true;
    request_page(requested_page_);
}

void ScreenManager::flush_requested_page() {
    page_switch_scheduled_ = false;
    if (has_loaded_page_ && requested_page_ == loaded_page_ && !rebuild_requested_) {
        return;
    }
    rebuild_requested_ = false;

    auto next = create_screen(requested_page_);
    if (!next || !next->root()) {
        return;
    }
    lv_screen_load(next->root());
    current_screen_ = std::move(next); // deletes the previous screen's objects
    loaded_page_ = requested_page_;
    has_loaded_page_ = true;
    poll(true);
}

std::unique_ptr<screen::BaseScreen> ScreenManager::create_screen(model::AppPage page) {
    using model::AppPage;
    switch (page) {
        case AppPage::Home: return std::make_unique<screen::HomeScreen>(view_model_, assets_);
        case AppPage::Files: return std::make_unique<screen::FilesScreen>(view_model_, assets_);
        case AppPage::Peers: return std::make_unique<screen::PeersScreen>(view_model_, assets_);
        case AppPage::Text: return std::make_unique<screen::TextScreen>(view_model_, assets_);
        case AppPage::Transfer: return std::make_unique<screen::TransferScreen>(view_model_, assets_);
        case AppPage::Incoming: return std::make_unique<screen::IncomingScreen>(view_model_, assets_);
        case AppPage::Received: return std::make_unique<screen::ReceivedScreen>(view_model_, assets_);
        case AppPage::Settings: return std::make_unique<screen::SettingsScreen>(view_model_, assets_);
        case AppPage::Message: return std::make_unique<screen::MessageScreen>(view_model_, assets_);
    }
    return std::make_unique<screen::HomeScreen>(view_model_, assets_);
}

bool ScreenManager::handle_key(uint32_t key) {
    if (!current_screen_ || page_switch_scheduled_) {
        return false;
    }
    if (!current_screen_->wants_text_input()) {
        key = navigation_alias(key);
    }
    return current_screen_->handle_key(key);
}

void ScreenManager::poll_timer_cb(lv_timer_t* timer) {
    auto* manager = static_cast<ScreenManager*>(lv_timer_get_user_data(timer));
    if (manager) {
        manager->poll(false);
    }
}

void ScreenManager::poll(bool force) {
    auto& service = view_model_.service();
    const auto revision = service.revision();
    if (!force && revision == last_revision_ && lv_tick_elaps(last_full_refresh_) < kFullRefreshMs) {
        return;
    }
    last_revision_ = revision;
    last_full_refresh_ = lv_tick_get();

    const auto snapshot = service.snapshot();
    automate(snapshot);
    if (current_screen_ && !page_switch_scheduled_) {
        current_screen_->refresh(snapshot);
    }
}

void ScreenManager::show_received_text(const localsend::Snapshot& snapshot) {
    for (const auto& entry : snapshot.history) {
        if (entry.incoming && entry.text) {
            view_model_.message_title = "From " + entry.peer_alias;
            view_model_.message_body = entry.content;
            break;
        }
    }
    view_model_.message_return = return_page_;
    view_model_.service().dismiss_transfer();
    view_model_.navigate(model::AppPage::Message);
}

void ScreenManager::automate(const localsend::Snapshot& snapshot) {
    using model::AppPage;
    const auto page = view_model_.current_page();
    const auto& transfer = snapshot.transfer;
    const auto remember = [&] {
        if (page != AppPage::Incoming && page != AppPage::Transfer && page != AppPage::Message) {
            return_page_ = page;
        }
    };

    // Someone wants to send us something: ask, whatever page is open.
    if (snapshot.incoming) {
        if (page != AppPage::Incoming) {
            remember();
            view_model_.navigate(AppPage::Incoming);
        }
        return;
    }

    if (page == AppPage::Incoming) {
        handled_transfer_id_ = transfer.id;
        if (transfer.direction != localsend::Direction::Receive || transfer.phase == localsend::Phase::Idle) {
            view_model_.navigate(return_page_);
        } else if (transfer.phase == localsend::Phase::Declined && transfer.message == "Declined") {
            view_model_.service().dismiss_transfer(); // our own choice, nothing to report
            view_model_.navigate(return_page_);
        } else if (transfer.text && transfer.phase == localsend::Phase::Done) {
            show_received_text(snapshot);
        } else {
            view_model_.navigate(AppPage::Transfer);
        }
        return;
    }

    // Auto-accepted transfers never show the prompt: jump to progress.
    if (transfer.direction == localsend::Direction::Receive && transfer.id != handled_transfer_id_ &&
        transfer.phase != localsend::Phase::Idle && transfer.phase != localsend::Phase::Incoming) {
        handled_transfer_id_ = transfer.id;
        if (page != AppPage::Transfer) {
            remember();
            if (transfer.text && transfer.phase == localsend::Phase::Done) {
                show_received_text(snapshot);
            } else {
                view_model_.navigate(AppPage::Transfer);
            }
        }
    }
}

} // namespace app
