// SPDX-FileCopyrightText: 2026 Ice Cube Labs
//
// SPDX-License-Identifier: Apache-2.0
//
// LocalSend peer: owns the identity, HTTP(S) server, discovery and the
// single active transfer. All public methods are thread-safe; the UI polls
// revision()/snapshot() from the LVGL thread.

#pragma once

#include "discovery.h"
#include "identity.h"
#include "peer_store.h"
#include "protocol.h"
#include "server.h"

#include <atomic>
#include <condition_variable>
#include <ctime>
#include <deque>
#include <filesystem>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <set>
#include <string>
#include <thread>
#include <vector>

namespace httplib {
class Client;
}

namespace localsend {

struct Settings {
    std::string alias;
    std::filesystem::path download_dir;
    bool https{true};
    bool auto_accept{false};
    int port{kDefaultPort};
};

enum class Direction { None, Receive, Send };

enum class Phase {
    Idle,
    Incoming,     // a peer wants to send; waiting for the local user
    Waiting,      // we asked a peer; waiting for its user
    Transferring,
    Done,
    Declined,
    Cancelled,
    Failed,
};

struct TransferStatus {
    uint64_t id{0}; // increments for every transfer
    bool text{false};
    Direction direction{Direction::None};
    Phase phase{Phase::Idle};
    std::string peer_alias;
    std::string current_file;
    int files_done{0};
    int file_count{0};
    uint64_t bytes_done{0};
    uint64_t bytes_total{0};
    std::string message;
    std::chrono::steady_clock::time_point started;
};

struct IncomingRequest {
    uint64_t id{0};
    std::string sender_alias;
    std::string sender_model;
    std::string sender_ip;
    std::vector<FileMeta> files;
    uint64_t total_bytes{0};
    bool text{false};
};

struct HistoryEntry {
    bool incoming{true};
    bool text{false};
    std::string peer_alias;
    std::string name;
    std::string path;    // saved file (incoming files only)
    std::string content; // text messages
    uint64_t size{0};
    std::time_t when{0};
};

struct Snapshot {
    DeviceInfo self;
    std::vector<std::string> addresses;
    bool server_running{false};
    std::string server_error;
    bool scanning{false};
    std::vector<Peer> peers;
    TransferStatus transfer;
    std::optional<IncomingRequest> incoming;
    std::deque<HistoryEntry> history; // newest first
};

class Service : public ServerHandler {
public:
    Service(Settings settings, std::filesystem::path state_dir);
    ~Service() override;
    Service(const Service&) = delete;
    Service& operator=(const Service&) = delete;

    bool start();
    void stop();

    Settings settings() const;
    void update_settings(const Settings& settings);

    uint64_t revision() const;
    Snapshot snapshot() const;

    void refresh_peers(); // forget known peers and announce
    void scan_subnet();

    void respond_incoming(uint64_t request_id, bool accept);
    bool send_files(const std::string& peer_fingerprint,
                    const std::vector<std::filesystem::path>& files,
                    std::string& error);
    bool send_text(const std::string& peer_fingerprint, const std::string& text, std::string& error);
    void cancel_transfer();
    // After Done/Failed/...: back to Idle so a new transfer can start.
    void dismiss_transfer();

    // ServerHandler
    DeviceInfo self_info() override;
    void on_register(const DeviceInfo& peer, const std::string& ip) override;
    int on_prepare_upload(const DeviceInfo& sender,
                          const std::string& ip,
                          const std::vector<FileMeta>& files,
                          nlohmann::json& response) override;
    int on_upload(const std::string& session_id,
                  const std::string& file_id,
                  const std::string& token,
                  const std::string& ip,
                  const BodyReader& body) override;
    void on_cancel(const std::string& session_id, const std::string& ip) override;

private:
    struct ReceiveSession {
        std::string id;
        std::string sender_ip;
        std::string sender_alias;
        std::map<std::string, FileMeta> files;
        std::map<std::string, std::string> tokens;
        std::set<std::string> completed;
        std::map<std::string, uint64_t> progress;
        bool cancelled{false};
    };

    struct SendJob {
        Peer peer;
        std::vector<std::filesystem::path> paths;
        std::vector<FileMeta> files;
        std::string text;
    };

    bool start_server_locked(std::string& error);
    bool transfer_busy_locked() const;
    void bump();
    void add_history_locked(HistoryEntry entry);
    void finish_receive_locked(Phase phase, const std::string& message);
    bool begin_send(SendJob job, std::string& error);
    void run_send(SendJob job);
    void set_send_result(Phase phase, const std::string& message);

    mutable std::mutex mutex_;
    std::condition_variable incoming_cv_;
    Settings settings_;
    std::filesystem::path state_dir_;
    Identity identity_;
    std::string identity_error_;
    PeerStore peers_;
    std::unique_ptr<Server> server_;
    std::unique_ptr<Discovery> discovery_;
    std::string server_error_;
    std::atomic<uint64_t> revision_{1};

    TransferStatus transfer_;
    std::optional<IncomingRequest> incoming_;
    std::optional<bool> incoming_decision_;
    uint64_t next_request_id_{1};
    uint64_t next_transfer_id_{1};
    std::optional<ReceiveSession> receive_;
    std::string last_sender_ip_; // to recognise a late /cancel
    std::deque<HistoryEntry> history_;

    std::thread send_thread_;
    std::atomic<bool> send_cancelled_{false};
    httplib::Client* send_client_{nullptr}; // guarded by mutex_
    bool stopping_{false};
};

const char* phase_name(Phase phase);

} // namespace localsend
