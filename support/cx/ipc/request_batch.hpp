// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "request_multiplexer.hpp"

#include <chrono>
#include <cstdint>
#include <functional>
#include <optional>
#include <stop_token>
#include <vector>

namespace cx::ipc {

// A request payload is moved into the multiplexer when submitted.
struct BatchRequest {
    PayloadFormat format = PayloadFormat::bytes;
    ::cx::Buffer payload;
    std::chrono::milliseconds timeout{30000};
};

struct BatchReply {
    std::uint64_t id = 0;
    std::optional<Frame> frame;
};

struct BatchResult {
    std::vector<BatchReply> replies;
    std::vector<Frame> notifications;
    bool stopped = false;
    bool timed_out = false;
    std::optional<Error> error;

    // Unrelated completions in arrival order. Their frames remain in the
    // multiplexer until the caller takes them by ID.
    std::vector<std::uint64_t> unrelated_reply_ids;

    // Looks up a result by request ID without transferring its payload.
    const Frame* find(std::uint64_t id) const noexcept;
};

// Synchronously submits and pumps a set of requests on the caller-owned
// multiplexer. The deadline bounds the whole exchange, including submission.
// Reply frames (including error frames) remain independently owned in the
// result. Notifications are retained in arrival order and may also be observed
// through the optional callback. Unrelated completed replies remain in the
// multiplexer and their IDs are reported in the result.
class RequestBatch {
public:
    using NotificationHandler = std::function<void(const Frame&)>;

    [[nodiscard]] static BatchResult exchange(
        RequestMultiplexer& multiplexer,
        std::vector<BatchRequest> requests,
        std::chrono::milliseconds deadline,
        std::stop_token stop = {},
        NotificationHandler on_notification = {},
        std::chrono::milliseconds cancel_timeout = std::chrono::milliseconds{100},
        std::size_t max_notifications = 1024);
};

} // namespace cx::ipc
