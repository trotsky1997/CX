// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "cx.hpp"
#include "editor_protocol.hpp"
#include <cstdint>
#include <istream>
#include <ostream>
#include <optional>
#include <stdexcept>

namespace cx::editor {

// A stateful, single-connection client for the editor Type Service Protocol.
// The caller owns and must keep both streams alive for the client's lifetime.
// This client performs no file, process, or network operations.
class TypeClient {
public:
    struct Options {
        WireOptions wire{};
        std::size_t max_skipped_messages = 256;
    };

    struct Notification {
        string method;
        Json params = Json::object();
    };

    // Raised when the server changes its editor snapshot or reports a stale
    // snapshot. The caller should obtain a fresh snapshot and decide whether
    // to retry its operation.
    struct StaleSnapshot : std::runtime_error {
        bool snapshot_changed;
        std::optional<std::uint64_t> current_snapshot;
        StaleSnapshot(const string& message, bool changed,
                      std::optional<std::uint64_t> current = std::nullopt)
            : std::runtime_error(message), snapshot_changed(changed),
              current_snapshot(current) {}
    };

    TypeClient(std::istream& input, std::ostream& output);
    TypeClient(std::istream& input, std::ostream& output, Options options);
    TypeClient(const TypeClient&) = delete;
    TypeClient& operator=(const TypeClient&) = delete;
    TypeClient(TypeClient&&) = delete;
    TypeClient& operator=(TypeClient&&) = delete;

    // Optional LSP lifecycle handshake. The client does not initialize itself
    // implicitly. The initialize result is returned to the caller.
    Json initialize(const Json& params = Json::object());
    void initialized(const Json& params = Json::object());

    // A notification is surfaced before another response is awaited. Callers
    // may poll this queue between requests to observe server activity.
    std::optional<Notification> take_notification();

    Json negotiate(const Json& params = Json::object());
    Json get_snapshot(const Json& params = Json::object());
    Json computed(const Json& params);
    Json declared(const Json& params);
    Json expected(const Json& params);
    Json search_paths(const Json& params = Json::object());
    Json import_query(const Json& params);

    std::uint64_t next_request_id() const noexcept { return next_id_; }
    std::optional<std::uint64_t> snapshot() const noexcept { return snapshot_; }

private:
    Json request(const string& method, const Json& params);
    void notification(const string& method, const Json& params);
    std::istream* input_;
    std::ostream* output_;
    Options options_;
    std::uint64_t next_id_ = 1;
    std::optional<std::uint64_t> snapshot_;
    std::vector<Notification> notifications_;
    std::size_t notification_head_ = 0;
};

} // namespace cx::editor
