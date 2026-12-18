/*
 * SPDX-FileCopyrightText: 2026 M5Stack Technology CO LTD
 * SPDX-FileCopyrightText: 2026 Ice Cube Labs
 *
 * SPDX-License-Identifier: MIT
 */

#include "app.h"

#include "application_config.h"
#include "asset_manager.h"
#include "base_viewmodel.h"
#include "help_popup.h"
#include "linux_input.h"
#include "logger.h"
#include "screen_manager.h"
#include "screenshot_service.h"
#include "service.h"
#include "theme.h"
#include "toast.h"

#include <atomic>
#include <csignal>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <memory>
#include <string>

#include <cerrno>
#include <cstring>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

#if USE_DESKTOP
#include "desktop_simulator_frame.h"
#endif

#if !USE_DESKTOP
#if APP_USE_DRM
#include "src/drivers/display/drm/lv_linux_drm.h"
#else
#include "src/drivers/display/fb/lv_linux_fbdev.h"
#endif
#endif

#ifndef APP_FRAMEBUFFER_DEVICE
#define APP_FRAMEBUFFER_DEVICE "/dev/fb0"
#endif

#ifndef APP_DRM_DEVICE
#define APP_DRM_DEVICE "/dev/dri/card0"
#endif

#ifndef APP_DRM_CONNECTOR_ID
#define APP_DRM_CONNECTOR_ID -1
#endif

#ifndef APP_CONFIG_FILE
#define APP_CONFIG_FILE "sendcard.conf"
#endif

namespace app {
namespace {

// The CardputerZero launcher sends SIGTERM when ESC is held for ~3 s.
std::atomic<bool> g_terminate{false};

void on_terminate_signal(int) {
    g_terminate = true;
}

void quit_requested_observer(lv_observer_t* observer, lv_subject_t* subject) {
    auto* running = static_cast<bool*>(lv_observer_get_user_data(observer));
    if (running && lv_subject_get_int(subject)) {
        *running = false;
    }
}

std::filesystem::path home_dir() {
    const char* home = std::getenv("HOME");
    return home && *home ? std::filesystem::path(home) : std::filesystem::path("/tmp");
}

std::filesystem::path config_root() {
    if (const char* xdg = std::getenv("XDG_CONFIG_HOME")) {
        const std::filesystem::path root(xdg);
        if (!root.empty() && root.is_absolute()) {
            return root / "sendcard";
        }
    }
    return home_dir() / ".config" / "sendcard";
}

std::string writable_config_path() {
    return (config_root() / "sendcard.conf").string();
}

std::filesystem::path expand_home(const std::string& path) {
    if (path == "~") {
        return home_dir();
    }
    if (path.rfind("~/", 0) == 0) {
        return home_dir() / path.substr(2);
    }
    return path;
}

std::string default_alias() {
    // Stable per device without needing to persist anything.
    std::string id;
    std::ifstream machine_id("/etc/machine-id");
    std::getline(machine_id, id);
#if USE_DESKTOP
    char host[64] = {};
    gethostname(host, sizeof(host) - 1);
    return std::string("sendCard-") + (host[0] ? host : "desktop");
#else
    return "CardputerZero-" + (id.size() >= 4 ? id.substr(0, 4) : std::string("0000"));
#endif
}

localsend::Settings settings_from_config(const ApplicationConfig& config) {
    localsend::Settings settings;
    settings.alias = config.alias.empty() ? default_alias() : config.alias;
    settings.download_dir = config.download_dir.empty() ? home_dir() / "Downloads" / "LocalSend"
                                                        : expand_home(config.download_dir);
    settings.https = config.https;
    settings.auto_accept = config.auto_accept;
    if (const char* port = std::getenv("SENDCARD_PORT")) {
        // For testing next to an official LocalSend install on the same host.
        settings.port = std::atoi(port) > 0 ? std::atoi(port) : localsend::kDefaultPort;
    }
    return settings;
}

void persist(const std::string& path, const localsend::Settings& settings, bool dark_mode) {
    ApplicationConfig config;
    config.dark_mode = dark_mode;
    config.alias = settings.alias;
    config.download_dir = settings.download_dir.string();
    config.https = settings.https;
    config.auto_accept = settings.auto_accept;
    std::string error;
    if (save_application_config(path, config, error)) {
        LOG_INFO("saved config: {}", path);
    } else {
        LOG_WARN("failed to save config {}: {}", path, error);
    }
}

class ShortcutController {
public:
    ShortcutController(viewmodel::BaseViewModel& view_model, AssetManager& assets, ScreenManager& screens)
        : view_model_(view_model),
          screens_(screens),
          toast_(std::make_unique<view::widgets::Toast>(lv_layer_top(), view_model, assets)),
          help_popup_(std::make_unique<view::widgets::HelpPopup>(lv_layer_top(), view_model, assets)) {
        toast_->build();
        help_popup_->build();
        platform::set_global_key_listener(global_key_listener, this);
        platform::set_key_release_listener(key_release_listener, this);
    }

    ~ShortcutController() {
        platform::clear_key_release_listener(key_release_listener, this);
        platform::clear_global_key_listener(global_key_listener, this);
    }

public:
    // Used by the control FIFO to inject key presses.
    void inject(uint32_t key, bool hold = false) {
        handle_key(key, false);
        if (hold) {
            handle_key(key, true); // what the long-press timer reports
        }
        handle_release(key);
    }

private:
    bool handle_key(uint32_t key, bool long_pressed) {
        if (key == platform::kKeyPrintScreen) {
            if (!long_pressed) {
                const auto result = platform::screenshot::capture_active_screen();
                if (result.success) {
                    toast_->show_highlighted("Saved to ", result.path, "", view::widgets::ToastTone::Success, 5200, true);
                } else {
                    toast_->show("Screenshot failed: " + result.error, view::widgets::ToastTone::Error, 3200);
                }
            }
            return true;
        }

        if (key == platform::kKeyHelp) {
            if (!long_pressed) {
                toast_->hide();
                if (help_popup_->visible()) {
                    help_popup_->hide();
                } else if (auto* screen = screens_.current()) {
                    help_popup_->show(screen->help_badge(), screen->help_rows());
                }
            }
            return true;
        }

        if (help_popup_->visible()) {
            if (key == LV_KEY_ESC && !long_pressed) {
                help_popup_->hide();
            }
            return true;
        }

        const bool on_home = view_model_.current_page() == model::AppPage::Home;
        if (key == LV_KEY_ESC && on_home) {
            if (long_pressed) {
                if (exit_armed_) {
                    toast_->hide();
                    view_model_.request_quit();
                }
            } else {
                exit_armed_ = true;
                toast_->show_persistent_highlighted("Hold ", "ESC", " to exit", view::widgets::ToastTone::Warning);
            }
            return true;
        }

        if (long_pressed) {
            return false;
        }
        return screens_.handle_key(key);
    }

    void handle_release(uint32_t key) {
        if (key == LV_KEY_ESC && exit_armed_) {
            exit_armed_ = false;
            toast_->hide();
        }
    }

    static bool global_key_listener(uint32_t key, const char*, bool long_pressed, void* user_data) {
        auto* controller = static_cast<ShortcutController*>(user_data);
        return controller && controller->handle_key(key, long_pressed);
    }

    static void key_release_listener(uint32_t key, const char*, void* user_data) {
        auto* controller = static_cast<ShortcutController*>(user_data);
        if (controller) {
            controller->handle_release(key);
        }
    }

    viewmodel::BaseViewModel& view_model_;
    ScreenManager& screens_;
    std::unique_ptr<view::widgets::Toast> toast_;
    std::unique_ptr<view::widgets::HelpPopup> help_popup_;
    bool exit_armed_{false};
};

// Optional automation hook: SENDCARD_CONTROL=/path/to/fifo. One command per line:
//   key ENTER|ESC|UP|DOWN|LEFT|RIGHT|TAB|BS|SPACE|HELP|<char>   type <text>
//   hold ESC   shot [path]
class ControlFifo {
public:
    explicit ControlFifo(ShortcutController& shortcuts) : shortcuts_(shortcuts) {
        const char* path = std::getenv("SENDCARD_CONTROL");
        if (!path || !*path) {
            return;
        }
        path_ = path;
        ::unlink(path);
        if (::mkfifo(path, 0600) != 0) {
            LOG_WARN("control fifo {}: {}", path, std::strerror(errno));
            return;
        }
        // O_RDWR keeps the fifo open when writers come and go.
        fd_ = ::open(path, O_RDWR | O_NONBLOCK | O_CLOEXEC);
        LOG_INFO("control fifo: {}", path);
    }

    ~ControlFifo() {
        if (fd_ >= 0) {
            ::close(fd_);
            ::unlink(path_.c_str());
        }
    }

    void poll() {
        if (fd_ < 0) {
            return;
        }
        char chunk[512];
        ssize_t got = 0;
        while ((got = ::read(fd_, chunk, sizeof(chunk))) > 0) {
            buffer_.append(chunk, static_cast<std::size_t>(got));
        }
        std::size_t newline = 0;
        while ((newline = buffer_.find('\n')) != std::string::npos) {
            const auto line = buffer_.substr(0, newline);
            buffer_.erase(0, newline + 1);
            run(line);
        }
    }

private:
    static uint32_t key_from_name(const std::string& name) {
        if (name == "ENTER") return LV_KEY_ENTER;
        if (name == "ESC") return LV_KEY_ESC;
        if (name == "UP") return LV_KEY_UP;
        if (name == "DOWN") return LV_KEY_DOWN;
        if (name == "LEFT") return LV_KEY_LEFT;
        if (name == "RIGHT") return LV_KEY_RIGHT;
        if (name == "TAB") return LV_KEY_NEXT;
        if (name == "BS") return LV_KEY_BACKSPACE;
        if (name == "DEL") return LV_KEY_DEL;
        if (name == "SPACE") return ' ';
        if (name == "HELP") return platform::kKeyHelp;
        return name.size() == 1 ? static_cast<uint8_t>(name[0]) : 0;
    }

    void run(const std::string& line) {
        const auto space = line.find(' ');
        const auto command = line.substr(0, space);
        const auto argument = space == std::string::npos ? std::string{} : line.substr(space + 1);
        if (command == "key") {
            if (const auto key = key_from_name(argument)) {
                shortcuts_.inject(key);
            }
        } else if (command == "hold") {
            if (const auto key = key_from_name(argument)) {
                shortcuts_.inject(key, true);
            }
        } else if (command == "type") {
            for (unsigned char character : argument) {
                shortcuts_.inject(character);
            }
        } else if (command == "shot") {
            lv_refr_now(nullptr);
            const auto result = platform::screenshot::capture_active_screen();
            LOG_INFO("control shot: {}", result.success ? result.path : result.error);
            if (result.success && !argument.empty()) {
                std::error_code ec;
                std::filesystem::rename(result.path, argument, ec);
                if (ec) {
                    std::filesystem::copy_file(result.path, argument,
                                               std::filesystem::copy_options::overwrite_existing, ec);
                }
            }
        }
    }

    ShortcutController& shortcuts_;
    std::string path_;
    std::string buffer_;
    int fd_{-1};
};

#if !USE_DESKTOP
lv_display_t* init_device_display() {
#if APP_USE_DRM
    auto* display = lv_linux_drm_create();
    if (!display) {
        return nullptr;
    }
    if (lv_linux_drm_set_file(display, APP_DRM_DEVICE, APP_DRM_CONNECTOR_ID) != LV_RESULT_OK) {
        lv_display_delete(display);
        return nullptr;
    }
#else
    auto* display = lv_linux_fbdev_create();
    if (!display) {
        return nullptr;
    }
    if (lv_linux_fbdev_set_file(display, APP_FRAMEBUFFER_DEVICE) != LV_RESULT_OK) {
        lv_display_delete(display);
        return nullptr;
    }
#endif
    platform::init_key_input(display);
    return display;
}
#endif

} // namespace

int Application::run() {
    logger::Logger::init();
    logger::Logger::set_tag("sendcard");

    std::signal(SIGTERM, on_terminate_signal);
    std::signal(SIGINT, on_terminate_signal);
    std::signal(SIGPIPE, SIG_IGN); // peers hanging up must not kill us

    // System defaults, then the per-user file written by the app.
    const std::string user_config_path = writable_config_path();
    ApplicationConfig config;
    std::string config_error;
    if (!load_application_config(APP_CONFIG_FILE, config, config_error)) {
        LOG_WARN("no system config {}: {}", APP_CONFIG_FILE, config_error);
    }
    if (std::filesystem::exists(user_config_path) &&
        !load_application_config(user_config_path, config, config_error)) {
        LOG_WARN("bad user config {}: {}", user_config_path, config_error);
    }

    const auto settings = settings_from_config(config);
    std::error_code ec;
    std::filesystem::create_directories(settings.download_dir, ec);

    localsend::Service service(settings, config_root());
    if (!service.start()) {
        LOG_WARN("LocalSend service started with errors: {}", service.snapshot().server_error);
    }
    LOG_INFO("LocalSend '{}' on port {} ({}), saving to {}", settings.alias, settings.port,
             settings.https ? "https" : "http", settings.download_dir.string());

    lv_init();

    AssetManager assets;
    for (const auto& root : assets.roots()) {
        LOG_INFO("asset root: {}", root.string());
    }

    viewmodel::BaseViewModel view_model(service);
    view_model.set_dark_mode(config.dark_mode);
    view_model.on_save_settings = [&user_config_path](const localsend::Settings& saved, bool dark_mode) {
        persist(user_config_path, saved, dark_mode);
    };

#if USE_DESKTOP
    DesktopSimulatorFrame simulator_frame(assets);
    auto* display = simulator_frame.display();
#else
    auto* display = init_device_display();
#endif
    if (!display) {
        LOG_ERROR("failed to initialize display");
        service.stop();
        return 1;
    }

    auto* standard_font = assets.load_standard_font(14);
    view::apply_lvgl_theme(display, view_model.is_dark_mode(), standard_font ? standard_font : LV_FONT_DEFAULT);

#if USE_DESKTOP
    simulator_frame.bind_dark_mode(view_model.dark_mode_subject());
#endif

    ScreenManager screen_manager(view_model, assets);
    screen_manager.start();
    ShortcutController shortcuts(view_model, assets, screen_manager);
    ControlFifo control(shortcuts);

    bool running = true;
    auto* quit_observer = lv_subject_add_observer(view_model.quit_requested_subject(), quit_requested_observer, &running);

    LOG_INFO("LVGL app started at {}x{}", lv_display_get_horizontal_resolution(display),
             lv_display_get_vertical_resolution(display));
    while (running && !g_terminate
#if USE_DESKTOP
           && simulator_frame.process_events()
#endif
    ) {
        control.poll();
        lv_timer_handler();
        lv_delay_ms(5);
    }

    if (quit_observer) {
        lv_observer_remove(quit_observer);
    }
    LOG_INFO("shutting down");
    service.stop();
    return 0;
}

} // namespace app
