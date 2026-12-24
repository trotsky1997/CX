// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "editor_tsp_snapshot_query.hpp"
#include <chrono>
#include <cstdint>
#include <map>
#include <memory>
#include <optional>

namespace cx::editor {

// One store per Session. Session mutations and store calls must be serialized
// by the session handler. Handles are local to this store's lifetime.
class SnapshotHandleStore {
public:
    using Handle = std::uint64_t;
    using Clock = std::chrono::steady_clock;

    struct Options {
        std::size_t capacity = 256;
        std::chrono::milliseconds lifetime{30000};
    };

    explicit SnapshotHandleStore(Session& session);
    SnapshotHandleStore(Session& session, Options options);
    SnapshotHandleStore(const SnapshotHandleStore&) = delete;
    SnapshotHandleStore& operator=(const SnapshotHandleStore&) = delete;
    SnapshotHandleStore(SnapshotHandleStore&&) = delete;
    SnapshotHandleStore& operator=(SnapshotHandleStore&&) = delete;

    // Executes the native query and owns its result until expiry, eviction,
    // release, or invalidation. Invalid query parameters propagate RpcFault.
    Handle acquire(const Json& params);
    // Returns an independent JSON value. Unusable handles raise RpcFault.
    Json get(Handle handle);
    // Returns false for an already unusable handle.
    bool release(Handle handle);
    // Call after committing session updates, before serving subsequent requests.
    // Calls to acquire/get/release also synchronize defensively.
    void synchronize();
    void clear() noexcept;
    bool belongs_to(const Session& session) const noexcept { return &session_==&session; }
    std::size_t size();

private:
    struct Entry {
        string uri;
        std::uint64_t snapshot;
        // Handles for the same document share its immutable source binding.
        std::shared_ptr<const Json> document;
        std::optional<Json> fact_document;
        Json params;
        Json result;
        Clock::time_point expires;
    };
    Session& session_;
    Options options_;
    Handle next_ = 1;
    std::map<Handle, Entry> entries_;
    std::optional<Json> context_;

    Json context() const;
    std::optional<Json> document(const string& uri) const;
    std::optional<Json> fact_document(const string& uri) const;
    [[noreturn]] void stale(Handle handle) const;
};

Json snapshot_handle_request(Session&, const string& method,const Json& params);
} // namespace cx::editor
