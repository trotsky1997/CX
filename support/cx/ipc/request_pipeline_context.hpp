// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "request_batch.hpp"

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <stop_token>
#include <vector>

namespace cx::ipc {

enum class PipelineFailure {
    none,
    invalid_timeout,
    stopped,
    deadline,
    request_timeout,
    submit_failed,
    pump_failed,
    unexpected_reply,
    missing_reply,
    notification_limit,
    cancel_failed
};

struct PipelineResult {
    std::vector<BatchReply> replies;
    std::vector<Frame> notifications;
    PipelineFailure failure = PipelineFailure::none;
    // Cleanup can fail independently of the original failure.
    bool cancellation_failed = false;

    [[nodiscard]] const Frame* find(std::uint64_t id) const noexcept;
    [[nodiscard]] bool complete() const noexcept {
        return failure == PipelineFailure::none && !cancellation_failed;
    }
};

// Single-thread-owned correlation context. The caller grants exclusive use of
// the multiplexer for the duration of exchange, including its cleanup. There
// must be no outstanding or retained replies when exchange starts.
class RequestPipelineContext {
    RequestMultiplexer& multiplexer_;

public:
    explicit RequestPipelineContext(RequestMultiplexer& multiplexer) noexcept
        : multiplexer_(multiplexer) {}

    RequestPipelineContext(const RequestPipelineContext&) = delete;
    RequestPipelineContext& operator=(const RequestPipelineContext&) = delete;

    // The deadline covers submission and reply collection. Each request's
    // timeout starts immediately before its submission. Error frames are
    // returned as replies. On failure, completed replies remain in the result
    // and outstanding requests are cancelled with a separate cleanup timeout.
    [[nodiscard]] PipelineResult exchange(
        std::vector<BatchRequest> requests,
        std::chrono::milliseconds deadline,
        std::stop_token stop = {},
        std::chrono::milliseconds cancel_timeout = std::chrono::milliseconds{100},
        std::size_t max_notifications = 1024);
};

} // namespace cx::ipc
