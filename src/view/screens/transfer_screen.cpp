// SPDX-FileCopyrightText: 2026 Ice Cube Labs
//
// SPDX-License-Identifier: Apache-2.0

#include "screens.h"

#include "util.h"

#include <algorithm>
#include <cstdio>

namespace screen {
namespace {

bool is_final(localsend::Phase phase) {
    return phase == localsend::Phase::Done || phase == localsend::Phase::Declined ||
           phase == localsend::Phase::Cancelled || phase == localsend::Phase::Failed ||
           phase == localsend::Phase::Idle;
}

} // namespace

TransferScreen::TransferScreen(viewmodel::BaseViewModel& view_model, app::AssetManager& assets)
    : BaseScreen(view_model, assets) {
    init();
}

void TransferScreen::build_content(lv_obj_t* content) {
    heading_label_ = make_label(content, 15, true);
    lv_label_set_long_mode(heading_label_, LV_LABEL_LONG_DOT);
    lv_obj_set_width(heading_label_, LV_PCT(100));
    lv_obj_align(heading_label_, LV_ALIGN_TOP_LEFT, 0, 2);

    file_label_ = make_label(content, 12, false, true);
    lv_label_set_long_mode(file_label_, LV_LABEL_LONG_DOT);
    lv_obj_set_width(file_label_, LV_PCT(100));
    lv_obj_align(file_label_, LV_ALIGN_TOP_LEFT, 0, 26);

    bar_ = lv_bar_create(content);
    lv_obj_set_size(bar_, 308, 12);
    lv_obj_align(bar_, LV_ALIGN_TOP_LEFT, 0, 48);
    lv_bar_set_range(bar_, 0, 1000);
    lv_obj_set_style_bg_color(bar_, colors().button, LV_PART_MAIN);
    lv_obj_set_style_bg_opa(bar_, LV_OPA_COVER, LV_PART_MAIN);
    lv_obj_set_style_border_color(bar_, colors().border, LV_PART_MAIN);
    lv_obj_set_style_border_width(bar_, 1, LV_PART_MAIN);
    lv_obj_set_style_bg_color(bar_, colors().primary, LV_PART_INDICATOR);
    lv_obj_set_style_radius(bar_, 4, LV_PART_MAIN);
    lv_obj_set_style_radius(bar_, 4, LV_PART_INDICATOR);

    stats_label_ = make_label(content, 12);
    lv_label_set_long_mode(stats_label_, LV_LABEL_LONG_DOT);
    lv_obj_set_width(stats_label_, LV_PCT(100));
    lv_obj_align(stats_label_, LV_ALIGN_TOP_LEFT, 0, 66);

    message_label_ = make_label(content, 13, true);
    lv_label_set_long_mode(message_label_, LV_LABEL_LONG_WRAP);
    lv_obj_set_width(message_label_, LV_PCT(100));
    lv_obj_align(message_label_, LV_ALIGN_TOP_LEFT, 0, 88);
}

void TransferScreen::refresh(const localsend::Snapshot& snap) {
    const auto& t = snap.transfer;
    last_ = t;
    final_ = is_final(t.phase);

    const bool sending = t.direction == localsend::Direction::Send;
    std::string heading;
    if (t.direction == localsend::Direction::None) {
        heading = "No transfer";
    } else {
        heading = std::string(sending ? "To " : "From ") + t.peer_alias;
    }
    lv_label_set_text(heading_label_, heading.c_str());

    std::string file;
    if (t.text) {
        file = "Text message";
    } else if (!t.current_file.empty()) {
        file = t.current_file;
    } else if (t.file_count) {
        file = std::to_string(t.file_count) + (t.file_count == 1 ? " file" : " files");
    }
    lv_label_set_text(file_label_, file.c_str());

    const auto now = std::chrono::steady_clock::now();
    if (t.phase == localsend::Phase::Transferring) {
        const auto elapsed = std::chrono::duration<double>(now - speed_time_).count();
        if (speed_time_.time_since_epoch().count() == 0 || t.bytes_done < speed_bytes_) {
            speed_time_ = now;
            speed_bytes_ = t.bytes_done;
        } else if (elapsed >= 0.8) {
            const double instant = static_cast<double>(t.bytes_done - speed_bytes_) / elapsed;
            speed_ = speed_ <= 0.0 ? instant : speed_ * 0.6 + instant * 0.4;
            speed_time_ = now;
            speed_bytes_ = t.bytes_done;
        }
    }

    int32_t permille = 0;
    if (t.text) {
        permille = t.phase == localsend::Phase::Done ? 1000 : 0;
    } else if (t.bytes_total) {
        permille = static_cast<int32_t>(std::min<uint64_t>(1000, t.bytes_done * 1000 / t.bytes_total));
    } else if (t.phase == localsend::Phase::Done) {
        permille = 1000;
    }
    lv_bar_set_value(bar_, permille, LV_ANIM_OFF);

    std::string stats;
    if (t.bytes_total && !t.text) {
        stats = localsend::human_size(t.bytes_done) + " / " + localsend::human_size(t.bytes_total);
        if (t.phase == localsend::Phase::Transferring && speed_ > 0) {
            stats += "   " + localsend::human_size(static_cast<uint64_t>(speed_)) + "/s";
        }
    }
    if (t.file_count > 1) {
        stats += (stats.empty() ? "" : "   ") + std::to_string(t.files_done) + "/" + std::to_string(t.file_count) + " files";
    }
    lv_label_set_text(stats_label_, stats.c_str());

    lv_label_set_text(message_label_, t.message.c_str());
    lv_color_t color = colors().text;
    switch (t.phase) {
        case localsend::Phase::Done: color = colors().success; break;
        case localsend::Phase::Failed: color = colors().error; break;
        case localsend::Phase::Declined:
        case localsend::Phase::Cancelled: color = colors().warning; break;
        default: break;
    }
    lv_obj_set_style_text_color(message_label_, color, 0);
    set_hint(final_ ? "ENTER / ESC close" : "ESC cancel");
}

void TransferScreen::close() {
    service().dismiss_transfer();
    auto& vm = view_model();
    if (last_.direction == localsend::Direction::Send && last_.phase == localsend::Phase::Done) {
        vm.pending_files.clear();
        vm.pending_text.clear();
    }
    vm.navigate(last_.direction == localsend::Direction::Receive && last_.phase == localsend::Phase::Done
                    ? model::AppPage::Received
                    : model::AppPage::Home);
}

bool TransferScreen::handle_key(uint32_t key) {
    if (key != LV_KEY_ESC && key != LV_KEY_ENTER) {
        return false;
    }
    if (final_) {
        close();
    } else if (key == LV_KEY_ESC) {
        service().cancel_transfer();
    }
    return true;
}

HelpRows TransferScreen::help_rows() const {
    return {
        {"ESC", "Cancel a running transfer"},
        {"ENTER / ESC", "Close when finished"},
    };
}

// ---------------------------------------------------------------------------

IncomingScreen::IncomingScreen(viewmodel::BaseViewModel& view_model, app::AssetManager& assets)
    : BaseScreen(view_model, assets) {
    init();
}

void IncomingScreen::build_content(lv_obj_t* content) {
    from_label_ = make_label(content, 15, true);
    lv_label_set_long_mode(from_label_, LV_LABEL_LONG_DOT);
    lv_obj_set_width(from_label_, LV_PCT(100));
    lv_obj_set_style_text_color(from_label_, colors().primary, 0);
    lv_obj_align(from_label_, LV_ALIGN_TOP_LEFT, 0, 0);

    summary_label_ = make_label(content, 12, false, true);
    lv_label_set_long_mode(summary_label_, LV_LABEL_LONG_DOT);
    lv_obj_set_width(summary_label_, LV_PCT(100));
    lv_obj_align(summary_label_, LV_ALIGN_TOP_LEFT, 0, 21);

    auto* box = lv_obj_create(content);
    lv_obj_remove_style_all(box);
    lv_obj_set_size(box, 308, 84);
    lv_obj_align(box, LV_ALIGN_TOP_LEFT, 0, 40);
    lv_obj_set_style_bg_color(box, colors().button, 0);
    lv_obj_set_style_bg_opa(box, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(box, 4, 0);
    lv_obj_set_style_pad_all(box, 5, 0);
    lv_obj_clear_flag(box, LV_OBJ_FLAG_SCROLLABLE);

    body_label_ = make_label(box, 12);
    lv_label_set_long_mode(body_label_, LV_LABEL_LONG_DOT);
    lv_obj_set_size(body_label_, LV_PCT(100), LV_PCT(100));
}

void IncomingScreen::refresh(const localsend::Snapshot& snap) {
    if (!snap.incoming || snap.incoming->id == request_id_) {
        return;
    }
    const auto& request = *snap.incoming;
    request_id_ = request.id;

    std::string from = request.sender_alias;
    if (!request.sender_model.empty()) {
        from += "  (" + request.sender_model + ")";
    }
    lv_label_set_text(from_label_, from.c_str());

    std::string body;
    if (request.text) {
        lv_label_set_text(summary_label_, ("sent you a message  -  " + request.sender_ip).c_str());
        body = request.files.front().preview;
        set_hint("ENTER save to history      ESC dismiss");
    } else {
        const std::string summary = "wants to send " + std::to_string(request.files.size()) +
                                    (request.files.size() == 1 ? " file" : " files") + ", " +
                                    localsend::human_size(request.total_bytes);
        lv_label_set_text(summary_label_, summary.c_str());
        for (std::size_t i = 0; i < request.files.size() && i < 4; ++i) {
            const auto& file = request.files[i];
            body += file.file_name + "  (" + localsend::human_size(file.size) + ")\n";
        }
        if (request.files.size() > 4) {
            body += "+ " + std::to_string(request.files.size() - 4) + " more";
        }
    }
    lv_label_set_text(body_label_, body.c_str());
}

bool IncomingScreen::handle_key(uint32_t key) {
    switch (key) {
        case LV_KEY_ENTER:
        case 'y':
        case 'Y':
            service().respond_incoming(request_id_, true);
            return true;
        case LV_KEY_ESC:
        case 'n':
        case 'N':
            service().respond_incoming(request_id_, false);
            return true;
        default:
            return false;
    }
}

HelpRows IncomingScreen::help_rows() const {
    return {
        {"ENTER / Y", "Accept"},
        {"ESC / N", "Decline"},
    };
}

} // namespace screen
