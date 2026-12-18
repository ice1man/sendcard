// SPDX-FileCopyrightText: 2026 Ice Cube Labs
//
// SPDX-License-Identifier: Apache-2.0

#include "service.h"

#include "client.h"
#include "util.h"

#include <httplib.h>

#include <cerrno>
#include <cstdio>
#include <cstring>

namespace localsend {
namespace {

constexpr auto kIncomingTimeout = std::chrono::seconds(120);
constexpr std::size_t kMaxHistory = 100;
constexpr uint64_t kProgressStep = 128 * 1024;
constexpr std::size_t kSendChunk = 64 * 1024;

std::string url_encode(const std::string& value) {
    static constexpr char kHex[] = "0123456789ABCDEF";
    std::string out;
    for (unsigned char c : value) {
        if (std::isalnum(c) || c == '-' || c == '_' || c == '.' || c == '~') {
            out.push_back(static_cast<char>(c));
        } else {
            out.push_back('%');
            out.push_back(kHex[c >> 4]);
            out.push_back(kHex[c & 0xF]);
        }
    }
    return out;
}

std::string plural(std::size_t count, const char* noun) {
    return std::to_string(count) + " " + noun + (count == 1 ? "" : "s");
}

bool is_final(Phase phase) {
    return phase == Phase::Done || phase == Phase::Declined || phase == Phase::Cancelled ||
           phase == Phase::Failed;
}

} // namespace

const char* phase_name(Phase phase) {
    switch (phase) {
        case Phase::Idle: return "Idle";
        case Phase::Incoming: return "Incoming";
        case Phase::Waiting: return "Waiting";
        case Phase::Transferring: return "Transferring";
        case Phase::Done: return "Done";
        case Phase::Declined: return "Declined";
        case Phase::Cancelled: return "Cancelled";
        case Phase::Failed: return "Failed";
    }
    return "?";
}

Service::Service(Settings settings, std::filesystem::path state_dir)
    : settings_(std::move(settings)), state_dir_(std::move(state_dir)) {}

Service::~Service() {
    stop();
}

// ---------------------------------------------------------------------------
// Lifecycle and settings

bool Service::start() {
    std::string error;
    std::string alias;
    {
        std::lock_guard lock(mutex_);
        stopping_ = false;
        alias = settings_.alias;
    }
    if (!identity_.load_or_create(state_dir_, alias, error)) {
        std::lock_guard lock(mutex_);
        server_error_ = "Identity: " + error;
        bump();
        return false;
    }
    identity_error_ = error; // non-fatal warning (could not persist)
    set_client_identity(&identity_);

    server_ = std::make_unique<Server>(*this);
    discovery_ = std::make_unique<Discovery>([this] { return self_info(); }, peers_);

    bool ok = true;
    {
        std::lock_guard lock(mutex_);
        ok = start_server_locked(error);
    }
    std::string discovery_error;
    if (!discovery_->start(discovery_error)) {
        std::lock_guard lock(mutex_);
        server_error_ = server_error_.empty() ? discovery_error : server_error_ + "; " + discovery_error;
        ok = false;
    }
    discovery_->announce();
    bump();
    return ok;
}

bool Service::start_server_locked(std::string& error) {
    if (!server_->start(settings_.https, &identity_, settings_.port, error)) {
        server_error_ = error;
        return false;
    }
    server_error_.clear();
    return true;
}

void Service::stop() {
    {
        std::lock_guard lock(mutex_);
        if (stopping_) {
            return;
        }
        stopping_ = true;
        send_cancelled_ = true;
        if (send_client_) {
            send_client_->stop();
        }
        if (receive_) {
            receive_->cancelled = true;
        }
        incoming_.reset();
    }
    incoming_cv_.notify_all();
    if (discovery_) {
        discovery_->stop();
    }
    if (server_) {
        server_->stop();
    }
    if (send_thread_.joinable()) {
        send_thread_.join();
    }
}

Settings Service::settings() const {
    std::lock_guard lock(mutex_);
    return settings_;
}

void Service::update_settings(const Settings& settings) {
    bool restart = false;
    {
        std::lock_guard lock(mutex_);
        restart = settings.https != settings_.https || settings.port != settings_.port;
        settings_ = settings;
        bump();
    }
    if (restart && server_) {
        server_->stop(); // must not hold mutex_: handlers lock it
        std::string error;
        std::lock_guard lock(mutex_);
        start_server_locked(error);
        bump();
    }
    if (discovery_) {
        discovery_->announce();
    }
}

void Service::bump() {
    ++revision_;
}

uint64_t Service::revision() const {
    const uint64_t scanning = discovery_ && discovery_->scanning() ? 1 : 0;
    return revision_.load() * 1000003ULL + peers_.revision() * 2ULL + scanning;
}

Snapshot Service::snapshot() const {
    Snapshot snap;
    {
        std::lock_guard lock(mutex_);
        snap.server_running = server_ && server_->running();
        snap.server_error = server_error_;
        snap.transfer = transfer_;
        snap.incoming = incoming_;
        snap.history = history_;
    }
    snap.self = const_cast<Service*>(this)->self_info();
    for (const auto& iface : local_ipv4_interfaces()) {
        snap.addresses.push_back(iface.ip);
    }
    snap.scanning = discovery_ && discovery_->scanning();
    snap.peers = peers_.list();
    return snap;
}

DeviceInfo Service::self_info() {
    std::lock_guard lock(mutex_);
    DeviceInfo info;
    info.alias = settings_.alias;
    info.device_model = "CardputerZero";
    info.device_type = "mobile";
    info.fingerprint = identity_.fingerprint();
    info.port = settings_.port;
    info.protocol = settings_.https ? "https" : "http";
    info.download = false;
    return info;
}

void Service::refresh_peers() {
    peers_.clear();
    if (discovery_) {
        discovery_->announce();
    }
}

void Service::scan_subnet() {
    if (discovery_) {
        discovery_->scan();
        bump();
    }
}

void Service::add_history_locked(HistoryEntry entry) {
    entry.when = std::time(nullptr);
    history_.push_front(std::move(entry));
    while (history_.size() > kMaxHistory) {
        history_.pop_back();
    }
}

bool Service::transfer_busy_locked() const {
    return transfer_.phase == Phase::Incoming || transfer_.phase == Phase::Waiting ||
           transfer_.phase == Phase::Transferring;
}

void Service::dismiss_transfer() {
    std::lock_guard lock(mutex_);
    if (is_final(transfer_.phase)) {
        transfer_ = TransferStatus{};
        bump();
    }
}

void Service::cancel_transfer() {
    {
        std::lock_guard lock(mutex_);
        if (transfer_.direction == Direction::Send && !is_final(transfer_.phase)) {
            send_cancelled_ = true;
            if (send_client_) {
                send_client_->stop();
            }
            transfer_.message = "Cancelling...";
            bump();
            return;
        }
        if (transfer_.direction == Direction::Receive) {
            if (incoming_) {
                incoming_decision_ = false;
            } else if (receive_) {
                receive_->cancelled = true;
                finish_receive_locked(Phase::Cancelled, "Cancelled");
            }
        }
    }
    incoming_cv_.notify_all();
}

// ---------------------------------------------------------------------------
// Receiving (server callbacks; run on HTTP worker threads)

void Service::on_register(const DeviceInfo& peer, const std::string& ip) {
    peers_.upsert(peer, ip);
}

void Service::respond_incoming(uint64_t request_id, bool accept) {
    {
        std::lock_guard lock(mutex_);
        if (!incoming_ || incoming_->id != request_id) {
            return;
        }
        incoming_decision_ = accept;
    }
    incoming_cv_.notify_all();
}

int Service::on_prepare_upload(const DeviceInfo& sender,
                               const std::string& ip,
                               const std::vector<FileMeta>& files,
                               nlohmann::json& response) {
    if (!sender.fingerprint.empty() && sender.fingerprint != identity_.fingerprint()) {
        peers_.upsert(sender, ip);
    }

    std::unique_lock lock(mutex_);
    if (stopping_ || transfer_busy_locked()) {
        return 409;
    }

    IncomingRequest request;
    request.id = next_request_id_++;
    request.sender_alias = sender.alias;
    request.sender_model = sender.device_model;
    request.sender_ip = ip;
    request.files = files;
    request.text = is_text_message(files);
    for (const auto& file : files) {
        request.total_bytes += file.size;
    }

    transfer_ = TransferStatus{};
    transfer_.id = next_transfer_id_++;
    transfer_.text = request.text;
    transfer_.direction = Direction::Receive;
    transfer_.phase = Phase::Incoming;
    transfer_.peer_alias = sender.alias;
    transfer_.file_count = static_cast<int>(files.size());
    transfer_.bytes_total = request.text ? 0 : request.total_bytes;
    transfer_.started = std::chrono::steady_clock::now();
    incoming_ = request;
    incoming_decision_.reset();
    bump();

    bool accepted = settings_.auto_accept;
    if (!accepted) {
        const auto id = request.id;
        const bool decided = incoming_cv_.wait_for(lock, kIncomingTimeout, [&] {
            return stopping_ || incoming_decision_.has_value() || !incoming_ || incoming_->id != id;
        });
        if (stopping_ || !incoming_ || incoming_->id != id) {
            return 403; // sender cancelled or we are shutting down
        }
        if (!decided) {
            incoming_.reset();
            transfer_.phase = Phase::Declined;
            transfer_.message = "Request timed out";
            bump();
            return 403;
        }
        accepted = *incoming_decision_;
    }
    incoming_.reset();
    incoming_decision_.reset();

    if (!accepted) {
        transfer_.phase = Phase::Declined;
        transfer_.message = "Declined";
        bump();
        return 403;
    }

    if (request.text) {
        const auto& file = files.front();
        add_history_locked(HistoryEntry{true, true, sender.alias, "Message", {}, file.preview, file.preview.size(), 0});
        transfer_.phase = Phase::Done;
        transfer_.files_done = 1;
        transfer_.message = "Message from " + sender.alias;
        bump();
        return 204;
    }

    ReceiveSession session;
    session.id = random_id();
    session.sender_ip = ip;
    session.sender_alias = sender.alias;
    nlohmann::json tokens = nlohmann::json::object();
    for (const auto& file : files) {
        const auto token = random_hex(16);
        session.files[file.id] = file;
        session.tokens[file.id] = token;
        session.progress[file.id] = 0;
        tokens[file.id] = token;
    }
    response = nlohmann::json{{"sessionId", session.id}, {"files", tokens}};
    last_sender_ip_ = ip;
    receive_ = std::move(session);
    transfer_.phase = Phase::Transferring;
    transfer_.message = "Receiving from " + sender.alias;
    bump();
    return 200;
}

void Service::finish_receive_locked(Phase phase, const std::string& message) {
    transfer_.phase = phase;
    transfer_.message = message;
    receive_.reset();
    bump();
}

int Service::on_upload(const std::string& session_id,
                       const std::string& file_id,
                       const std::string& token,
                       const std::string& ip,
                       const BodyReader& body) {
    FileMeta meta;
    std::filesystem::path wanted;
    {
        std::lock_guard lock(mutex_);
        if (!receive_ || receive_->id != session_id) {
            return 403;
        }
        if (receive_->sender_ip != ip) {
            return 403;
        }
        const auto token_it = receive_->tokens.find(file_id);
        if (token_it == receive_->tokens.end() || token_it->second != token ||
            receive_->completed.count(file_id) != 0) {
            return 403;
        }
        meta = receive_->files[file_id];
        wanted = settings_.download_dir / sanitize_relative_path(meta.file_name);
        transfer_.current_file = meta.file_name;
        bump();
    }

    std::error_code ec;
    std::filesystem::create_directories(wanted.parent_path(), ec);
    const auto final_path = unique_path(wanted);
    auto part_path = final_path;
    part_path += ".part";

    FILE* file = std::fopen(part_path.c_str(), "wb");
    if (!file) {
        const std::string reason = std::strerror(errno);
        std::lock_guard lock(mutex_);
        if (receive_ && receive_->id == session_id) {
            finish_receive_locked(Phase::Failed, "Cannot write " + wanted.parent_path().string() + ": " + reason);
        }
        return 500;
    }
    std::setvbuf(file, nullptr, _IOFBF, 256 * 1024);

    uint64_t received = 0;
    uint64_t reported = 0;
    bool write_error = false;
    bool cancelled = false;
    const bool complete = body([&](const char* data, std::size_t length) {
        if (std::fwrite(data, 1, length, file) != length) {
            write_error = true;
            return false;
        }
        received += length;
        if (received - reported >= kProgressStep) {
            reported = received;
            std::lock_guard lock(mutex_);
            if (!receive_ || receive_->id != session_id || receive_->cancelled) {
                cancelled = true;
                return false;
            }
            receive_->progress[file_id] = received;
            uint64_t total = 0;
            for (const auto& [_, bytes] : receive_->progress) {
                total += bytes;
            }
            transfer_.bytes_done = total;
            bump();
        }
        return true;
    });
    if (std::fclose(file) != 0) {
        write_error = true;
    }

    std::lock_guard lock(mutex_);
    const bool ours = receive_ && receive_->id == session_id && !receive_->cancelled;
    if (!complete || write_error || cancelled || !ours) {
        std::filesystem::remove(part_path, ec);
        if (ours) {
            finish_receive_locked(Phase::Failed, write_error ? "Write failed (storage full?)" : "Connection lost");
        }
        return 500;
    }
    std::filesystem::rename(part_path, final_path, ec);
    if (ec) {
        std::filesystem::remove(part_path, ec);
        finish_receive_locked(Phase::Failed, "Could not save " + final_path.filename().string());
        return 500;
    }

    receive_->completed.insert(file_id);
    receive_->progress[file_id] = received;
    uint64_t total = 0;
    for (const auto& [_, bytes] : receive_->progress) {
        total += bytes;
    }
    transfer_.bytes_done = total;
    transfer_.files_done = static_cast<int>(receive_->completed.size());
    add_history_locked(HistoryEntry{true, false, receive_->sender_alias, final_path.filename().string(),
                                    final_path.string(), {}, received, 0});
    if (receive_->completed.size() == receive_->files.size()) {
        finish_receive_locked(Phase::Done, "Received " + plural(receive_->files.size(), "file"));
    } else {
        bump();
    }
    return 200;
}

void Service::on_cancel(const std::string& session_id, const std::string& ip) {
    {
        std::lock_guard lock(mutex_);
        if (incoming_ && incoming_->sender_ip == ip) {
            incoming_.reset();
            transfer_.phase = Phase::Cancelled;
            transfer_.message = "Sender cancelled";
            bump();
        } else if (receive_ && receive_->sender_ip == ip &&
                   (session_id.empty() || session_id == receive_->id)) {
            receive_->cancelled = true;
            finish_receive_locked(Phase::Cancelled, "Sender cancelled");
        } else if (!receive_ && transfer_.direction == Direction::Receive && transfer_.phase == Phase::Failed &&
                   last_sender_ip_ == ip) {
            // The sender aborted the upload first, then told us: report it as a cancel.
            transfer_.phase = Phase::Cancelled;
            transfer_.message = "Sender cancelled";
            bump();
        }
    }
    incoming_cv_.notify_all();
}

// ---------------------------------------------------------------------------
// Sending

bool Service::send_files(const std::string& peer_fingerprint,
                         const std::vector<std::filesystem::path>& paths,
                         std::string& error) {
    const auto peer = peers_.find(peer_fingerprint);
    if (!peer) {
        error = "Device is no longer available";
        return false;
    }
    SendJob job;
    job.peer = *peer;
    std::error_code ec;
    const auto add_file = [&](const std::filesystem::path& path, const std::string& name) {
        FileMeta meta;
        meta.id = random_id();
        meta.file_name = name;
        meta.size = std::filesystem::file_size(path, ec);
        meta.file_type = mime_from_file_name(name);
        if (!ec) {
            job.paths.push_back(path);
            job.files.push_back(std::move(meta));
        }
    };
    for (const auto& path : paths) {
        if (std::filesystem::is_directory(path, ec)) {
            // Folders are sent as "folder/sub/file" names, like the official apps.
            const auto root_name = path.filename().string();
            for (auto it = std::filesystem::recursive_directory_iterator(
                     path, std::filesystem::directory_options::skip_permission_denied, ec);
                 !ec && it != std::filesystem::recursive_directory_iterator(); it.increment(ec)) {
                if (it->is_regular_file(ec)) {
                    const auto relative = std::filesystem::relative(it->path(), path, ec).generic_string();
                    add_file(it->path(), root_name + "/" + relative);
                }
            }
        } else if (std::filesystem::is_regular_file(path, ec)) {
            add_file(path, path.filename().string());
        }
    }
    if (job.files.empty()) {
        error = "Nothing to send";
        return false;
    }
    return begin_send(std::move(job), error);
}

bool Service::send_text(const std::string& peer_fingerprint, const std::string& text, std::string& error) {
    const auto peer = peers_.find(peer_fingerprint);
    if (!peer) {
        error = "Device is no longer available";
        return false;
    }
    if (text.empty()) {
        error = "Message is empty";
        return false;
    }
    SendJob job;
    job.peer = *peer;
    job.text = text;
    FileMeta meta;
    meta.id = random_id();
    meta.file_name = meta.id + ".txt";
    meta.size = text.size();
    meta.file_type = "text/plain";
    meta.preview = text;
    job.files.push_back(std::move(meta));
    return begin_send(std::move(job), error);
}

bool Service::begin_send(SendJob job, std::string& error) {
    std::lock_guard lock(mutex_);
    if (stopping_) {
        error = "Shutting down";
        return false;
    }
    if (transfer_busy_locked()) {
        error = "Another transfer is in progress";
        return false;
    }
    if (send_thread_.joinable()) {
        send_thread_.join(); // previous job already finished
    }
    transfer_ = TransferStatus{};
    transfer_.id = next_transfer_id_++;
    transfer_.text = !job.text.empty();
    transfer_.direction = Direction::Send;
    transfer_.phase = Phase::Waiting;
    transfer_.peer_alias = job.peer.info.alias;
    transfer_.file_count = static_cast<int>(job.files.size());
    for (const auto& file : job.files) {
        transfer_.bytes_total += file.size;
    }
    transfer_.message = "Waiting for " + job.peer.info.alias + " to accept";
    transfer_.started = std::chrono::steady_clock::now();
    send_cancelled_ = false;
    bump();
    send_thread_ = std::thread([this, job = std::move(job)]() mutable { run_send(std::move(job)); });
    return true;
}

void Service::set_send_result(Phase phase, const std::string& message) {
    std::lock_guard lock(mutex_);
    send_client_ = nullptr;
    transfer_.phase = phase;
    transfer_.message = message;
    bump();
}

void Service::run_send(SendJob job) {
    // The receiver's user has to accept first, so allow a long read timeout.
    auto client = make_client(target_for(job.peer), 3000, 150);
    {
        std::lock_guard lock(mutex_);
        if (send_cancelled_) {
            transfer_.phase = Phase::Cancelled;
            transfer_.message = "Cancelled";
            bump();
            return;
        }
        send_client_ = client.get();
    }

    nlohmann::json files = nlohmann::json::object();
    for (const auto& file : job.files) {
        files[file.id] = to_json(file);
    }
    const nlohmann::json request{{"info", to_json(self_info())}, {"files", files}};
    const std::string base = kApiBase;
    auto result = client->Post(base + "/prepare-upload", request.dump(), "application/json");

    if (send_cancelled_) {
        set_send_result(Phase::Cancelled, "Cancelled");
        auto cancel_client = make_client(target_for(job.peer), 1500, 3);
        cancel_client->Post(base + "/cancel", "", "application/json");
        return;
    }
    if (!result) {
        set_send_result(Phase::Failed, "Cannot reach " + job.peer.info.alias + " (" + httplib::to_string(result.error()) + ")");
        return;
    }
    switch (result->status) {
        case 200:
            break;
        case 204:
            {
                std::lock_guard lock(mutex_);
                transfer_.files_done = transfer_.file_count;
                if (!job.text.empty()) {
                    add_history_locked(HistoryEntry{false, true, job.peer.info.alias, "Message", {}, job.text, job.text.size(), 0});
                }
            }
            set_send_result(Phase::Done, job.text.empty() ? "Nothing needed to be sent" : "Message delivered");
            return;
        case 401:
            set_send_result(Phase::Failed, "Receiver requires a PIN (not supported)");
            return;
        case 403:
            set_send_result(Phase::Declined, "Declined by " + job.peer.info.alias);
            return;
        case 409:
            set_send_result(Phase::Failed, job.peer.info.alias + " is busy");
            return;
        case 429:
            set_send_result(Phase::Failed, "Too many requests, try again later");
            return;
        default:
            set_send_result(Phase::Failed, "Receiver error " + std::to_string(result->status));
            return;
    }

    const auto response = nlohmann::json::parse(result->body, nullptr, false);
    if (response.is_discarded() || !response.contains("sessionId") || !response.contains("files")) {
        set_send_result(Phase::Failed, "Invalid reply from receiver");
        return;
    }
    const auto session_id = response.value("sessionId", std::string{});
    const auto& tokens = response["files"];
    {
        std::lock_guard lock(mutex_);
        transfer_.phase = Phase::Transferring;
        transfer_.message = "Sending to " + job.peer.info.alias;
        bump();
    }
    client->set_read_timeout(60, 0);

    const auto cancel_session = [&] {
        auto cancel_client = make_client(target_for(job.peer), 1500, 3);
        cancel_client->Post(base + "/cancel?sessionId=" + url_encode(session_id), "", "application/json");
    };

    uint64_t sent_before = 0;
    for (std::size_t i = 0; i < job.files.size(); ++i) {
        const auto& meta = job.files[i];
        {
            std::lock_guard lock(mutex_);
            transfer_.current_file = meta.file_name;
            transfer_.files_done = static_cast<int>(i);
            transfer_.bytes_done = sent_before;
            bump();
        }
        if (!tokens.contains(meta.id) || !tokens[meta.id].is_string()) {
            sent_before += meta.size; // receiver skipped it (already has it)
            continue;
        }
        const auto path = base + "/upload?sessionId=" + url_encode(session_id) + "&fileId=" + url_encode(meta.id) +
                          "&token=" + url_encode(tokens[meta.id].get<std::string>());

        httplib::Result upload;
        if (!job.text.empty()) {
            upload = client->Post(path, job.text, "text/plain");
        } else {
            FILE* file = std::fopen(job.paths[i].c_str(), "rb");
            if (!file) {
                cancel_session();
                set_send_result(Phase::Failed, "Cannot read " + meta.file_name);
                return;
            }
            std::vector<char> buffer(kSendChunk);
            uint64_t position = 0;
            uint64_t reported = 0;
            upload = client->Post(
                path, static_cast<std::size_t>(meta.size),
                [&](std::size_t offset, std::size_t length, httplib::DataSink& sink) {
                    if (send_cancelled_) {
                        return false;
                    }
                    if (offset != position) {
                        if (fseeko(file, static_cast<off_t>(offset), SEEK_SET) != 0) {
                            return false;
                        }
                        position = offset;
                    }
                    const auto wanted = std::min<std::size_t>(length, buffer.size());
                    const auto got = std::fread(buffer.data(), 1, wanted, file);
                    if (got == 0) {
                        return false;
                    }
                    position += got;
                    if (!sink.write(buffer.data(), got)) {
                        return false;
                    }
                    if (position - reported >= kProgressStep || position == meta.size) {
                        reported = position;
                        std::lock_guard lock(mutex_);
                        transfer_.bytes_done = sent_before + position;
                        bump();
                    }
                    return true;
                },
                meta.file_type.empty() ? "application/octet-stream" : meta.file_type);
            std::fclose(file);
        }

        if (send_cancelled_) {
            cancel_session();
            set_send_result(Phase::Cancelled, "Cancelled");
            return;
        }
        if (!upload || upload->status != 200) {
            cancel_session();
            const auto reason = upload ? "status " + std::to_string(upload->status) : httplib::to_string(upload.error());
            set_send_result(Phase::Failed, "Upload of " + meta.file_name + " failed (" + reason + ")");
            return;
        }
        sent_before += meta.size;
        std::lock_guard lock(mutex_);
        add_history_locked(HistoryEntry{false, !job.text.empty(), job.peer.info.alias,
                                        job.text.empty() ? meta.file_name : "Message",
                                        job.text.empty() ? job.paths[i].string() : std::string{}, job.text, meta.size, 0});
    }

    {
        std::lock_guard lock(mutex_);
        transfer_.files_done = transfer_.file_count;
        transfer_.bytes_done = transfer_.bytes_total;
    }
    set_send_result(Phase::Done, "Sent " + plural(job.files.size(), "file") + " to " + job.peer.info.alias);
}

} // namespace localsend
