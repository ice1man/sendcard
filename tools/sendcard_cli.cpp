// SPDX-FileCopyrightText: 2026 Ice Cube Labs
//
// SPDX-License-Identifier: Apache-2.0
//
// Headless LocalSend peer built on the same core as the CardputerZero app.
// Useful to test the protocol on a desktop or over SSH on the device.
//
//   sendcard_cli [--alias NAME] [--dir DIR] [--state DIR] [--port N] [--http] [--yes]
//
// Commands on stdin:
//   peers                 list discovered devices
//   refresh | scan        announce again / sweep the local /24 over HTTP
//   send N PATH...        send files or folders to peer N
//   text N MESSAGE        send a text message to peer N
//   y | n                 accept / decline a pending incoming request
//   cancel | status | quit

#include "service.h"
#include "util.h"

#include <atomic>
#include <csignal>
#include <cstdlib>
#include <iostream>
#include <sstream>
#include <thread>

namespace {

std::atomic<bool> g_quit{false};

void on_signal(int) {
    g_quit = true;
}

void print_status(const localsend::Snapshot& snap) {
    const auto& t = snap.transfer;
    std::cout << "[" << localsend::phase_name(t.phase) << "] ";
    if (t.direction != localsend::Direction::None) {
        std::cout << (t.direction == localsend::Direction::Send ? "to " : "from ") << t.peer_alias << " ";
    }
    if (t.bytes_total) {
        std::cout << localsend::human_size(t.bytes_done) << "/" << localsend::human_size(t.bytes_total) << " ";
    }
    std::cout << t.message << std::endl;
}

} // namespace

int main(int argc, char** argv) {
    localsend::Settings settings;
    settings.alias = "sendCard-cli";
    const char* home = std::getenv("HOME");
    settings.download_dir = std::filesystem::path(home ? home : "/tmp") / "Downloads" / "LocalSend";
    std::filesystem::path state_dir = std::filesystem::path(home ? home : "/tmp") / ".config" / "sendcard";

    for (int i = 1; i < argc; ++i) {
        const std::string arg = argv[i];
        const auto next = [&]() -> std::string { return i + 1 < argc ? argv[++i] : ""; };
        if (arg == "--alias") settings.alias = next();
        else if (arg == "--dir") settings.download_dir = next();
        else if (arg == "--state") state_dir = next();
        else if (arg == "--port") settings.port = std::atoi(next().c_str());
        else if (arg == "--http") settings.https = false;
        else if (arg == "--yes") settings.auto_accept = true;
        else {
            std::cerr << "usage: sendcard_cli [--alias NAME] [--dir DIR] [--state DIR] [--port N] [--http] [--yes]\n";
            return 2;
        }
    }

    std::signal(SIGINT, on_signal);
    std::signal(SIGTERM, on_signal);

    localsend::Service service(settings, state_dir);
    const bool started = service.start();
    auto snap = service.snapshot();
    std::cout << "alias=" << snap.self.alias << " protocol=" << snap.self.protocol << " port=" << snap.self.port
              << "\nfingerprint=" << snap.self.fingerprint << "\nsaving to " << settings.download_dir.string() << "\n";
    for (const auto& ip : snap.addresses) {
        std::cout << "address " << ip << "\n";
    }
    if (!started) {
        std::cout << "warning: " << snap.server_error << "\n";
    }
    std::cout << "commands: peers, refresh, scan, send N PATH..., text N MSG, y, n, cancel, status, quit" << std::endl;

    // Print state changes from a watcher thread.
    std::thread watcher([&] {
        uint64_t last_revision = 0;
        localsend::Phase last_phase = localsend::Phase::Idle;
        std::size_t last_peers = 0;
        uint64_t last_incoming = 0;
        auto last_progress = std::chrono::steady_clock::now();
        while (!g_quit) {
            std::this_thread::sleep_for(std::chrono::milliseconds(200));
            const auto revision = service.revision();
            if (revision == last_revision) {
                continue;
            }
            last_revision = revision;
            const auto s = service.snapshot();
            if (s.peers.size() != last_peers) {
                last_peers = s.peers.size();
                std::cout << "peers: " << last_peers << " (type 'peers')" << std::endl;
            }
            if (s.incoming && s.incoming->id != last_incoming) {
                last_incoming = s.incoming->id;
                std::cout << "\n>>> " << s.incoming->sender_alias << " (" << s.incoming->sender_ip << ") wants to send ";
                if (s.incoming->text) {
                    std::cout << "a message:\n" << s.incoming->files.front().preview << "\n";
                } else {
                    std::cout << s.incoming->files.size() << " file(s), "
                              << localsend::human_size(s.incoming->total_bytes) << ":\n";
                    for (const auto& f : s.incoming->files) {
                        std::cout << "    " << f.file_name << " (" << localsend::human_size(f.size) << ")\n";
                    }
                }
                std::cout << "accept? [y/n]" << std::endl;
            }
            const auto now = std::chrono::steady_clock::now();
            if (s.transfer.phase != last_phase ||
                (s.transfer.phase == localsend::Phase::Transferring && now - last_progress > std::chrono::seconds(1))) {
                last_phase = s.transfer.phase;
                last_progress = now;
                print_status(s);
            }
        }
    });

    std::string line;
    while (!g_quit && std::getline(std::cin, line)) {
        std::istringstream in(line);
        std::string command;
        in >> command;
        const auto peers = service.snapshot().peers;
        const auto peer_at = [&](std::size_t index) -> const localsend::Peer* {
            return index >= 1 && index <= peers.size() ? &peers[index - 1] : nullptr;
        };
        std::string error;

        if (command == "quit" || command == "exit") {
            break;
        } else if (command == "peers") {
            for (std::size_t i = 0; i < peers.size(); ++i) {
                const auto& p = peers[i];
                std::cout << i + 1 << ") " << p.info.alias << "  " << p.info.device_model << "  " << p.ip << ":"
                          << p.info.port << " " << p.info.protocol << "\n";
            }
            std::cout << peers.size() << " peer(s)" << std::endl;
        } else if (command == "refresh") {
            service.refresh_peers();
        } else if (command == "scan") {
            service.scan_subnet();
        } else if (command == "y" || command == "n") {
            const auto s = service.snapshot();
            if (s.incoming) {
                service.respond_incoming(s.incoming->id, command == "y");
            }
        } else if (command == "cancel") {
            service.cancel_transfer();
        } else if (command == "status") {
            print_status(service.snapshot());
        } else if (command == "send" || command == "text") {
            std::size_t index = 0;
            in >> index;
            const auto* peer = peer_at(index);
            if (!peer) {
                std::cout << "unknown peer number" << std::endl;
                continue;
            }
            service.dismiss_transfer();
            bool ok = false;
            if (command == "send") {
                std::vector<std::filesystem::path> paths;
                std::string path;
                while (in >> path) {
                    paths.emplace_back(path);
                }
                ok = service.send_files(peer->info.fingerprint, paths, error);
            } else {
                std::string text;
                std::getline(in >> std::ws, text);
                ok = service.send_text(peer->info.fingerprint, text, error);
            }
            if (!ok) {
                std::cout << "error: " << error << std::endl;
            }
        } else if (!command.empty()) {
            std::cout << "unknown command" << std::endl;
        }
    }

    g_quit = true;
    watcher.join();
    service.stop();
    return 0;
}
