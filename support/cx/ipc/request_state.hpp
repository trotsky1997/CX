// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "frame.hpp"

#include <cstddef>
#include <cstdint>
#include <limits>
#include <optional>
#include <unordered_map>
#include <vector>

namespace cx::ipc {

// Limits include completed replies until they are taken.
struct RequestLimits {
    std::size_t max_pending = 1024;
    std::size_t max_response_bytes = 16u * 1024u * 1024u;
    std::size_t max_request_bytes = 16u * 1024u * 1024u;
};

enum class ReplyStatus {
    accepted, invalid_kind, unknown_id, duplicate, late, closed, byte_limit, invalid_format
};

// Owning, single-threaded correlation state for local IPC frames.
// The caller handles transport I/O and calls close() on transport closure.
class RequestState {
    struct Entry {
        std::optional<Frame> reply;
    };
    RequestLimits limits_;
    std::unordered_map<std::uint64_t, Entry> entries_;
    std::uint64_t next_id_ = 1; // Zero means the ID space is exhausted.
    std::size_t response_bytes_ = 0;
    std::size_t pending_ = 0;
    bool closed_ = false;

public:
    explicit RequestState(RequestLimits limits = {}) : limits_(limits) {}
    RequestState(const RequestState&) = delete;
    RequestState& operator=(const RequestState&) = delete;

    // Returns no frame when closed, at capacity, the format is invalid,
    // or the payload is too large. No request ID is consumed on rejection.
    [[nodiscard]] std::optional<Frame> request(PayloadFormat, ::cx::Buffer payload);
    // Removes a pending request and returns a cancellation frame for the caller to send.
    [[nodiscard]] std::optional<Frame> cancel(std::uint64_t id);
    // Removes every pending request and returns cancellation frames in issuance
    // order. Completed replies remain available; no transport I/O is performed.
    [[nodiscard]] std::vector<Frame> cancel_pending();
    // Only response and error frames with a known payload format can
    // complete a pending request.
    [[nodiscard]] ReplyStatus accept(Frame reply);
    // Transfers ownership of a completed reply and releases its byte budget.
    [[nodiscard]] std::optional<Frame> take(std::uint64_t id);
    void close() noexcept;

    [[nodiscard]] bool closed() const noexcept { return closed_; }
    [[nodiscard]] std::size_t pending() const noexcept { return pending_; }
    [[nodiscard]] std::size_t retained() const noexcept { return entries_.size(); }
    [[nodiscard]] std::size_t response_bytes() const noexcept { return response_bytes_; }
};

} // namespace cx::ipc
