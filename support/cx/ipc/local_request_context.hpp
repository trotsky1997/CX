// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "request_pipeline_context.hpp"

#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <optional>
#include <stop_token>
#include <vector>

namespace cx::ipc {

// A context represents one request on an already opened local connection.
// The pipeline and its multiplexer must outlive the context's execute call.
// Execution belongs to the connection's owning thread. cancel() may be called
// from another thread while the context remains alive.
class LocalRequestContext {
public:
    using Clock = std::chrono::steady_clock;
    using Milliseconds = std::chrono::milliseconds;

    enum class State { ready, running, finished };
    enum class Status {
        completed,
        cancelled,
        deadline,
        request_timeout,
        invalid_timeout,
        submit_failed,
        pump_failed,
        unexpected_reply,
        missing_reply,
        notification_limit,
        cancel_failed,
        already_used
    };

    struct Completion {
        Status status = Status::missing_reply;
        std::optional<std::uint64_t> id;
        std::optional<Frame> reply;
        std::vector<Frame> notifications;
        bool cancellation_failed = false;

        // A protocol error frame is still a received reply. Its interpretation
        // belongs to the caller, as with RequestPipelineContext::exchange.
        [[nodiscard]] bool complete() const noexcept {
            return status == Status::completed && !cancellation_failed;
        }
    };

    // An adapter must have the same ownership and cleanup contract as
    // RequestPipelineContext::exchange. This also permits explicit local mocks.
    using Exchange = std::function<PipelineResult(std::vector<BatchRequest>,
        Milliseconds, std::stop_token, Milliseconds, std::size_t)>;

    explicit LocalRequestContext(RequestPipelineContext& pipeline);
    explicit LocalRequestContext(Exchange exchange);
    LocalRequestContext(const LocalRequestContext&) = delete;
    LocalRequestContext& operator=(const LocalRequestContext&) = delete;
    LocalRequestContext(LocalRequestContext&&) = delete;
    LocalRequestContext& operator=(LocalRequestContext&&) = delete;

    // Cancellation is sticky, including before execute. It never pumps or
    // accesses the connection from the calling thread.
    void cancel() noexcept;
    [[nodiscard]] bool stop_requested() const noexcept;
    [[nodiscard]] State state() const noexcept;

    // The absolute deadline covers submission and reply collection. The
    // request's own timeout is preserved. Cleanup uses its separate timeout.
    // A context can execute once, including when validation fails.
    [[nodiscard]] Completion execute(
        BatchRequest request, Clock::time_point deadline,
        std::stop_token stop = {},
        Milliseconds cancel_timeout = Milliseconds{100},
        std::size_t max_notifications = 1024);

private:
    Exchange exchange_;
    std::stop_source stop_;
    std::atomic<State> state_{State::ready};
};

} // namespace cx::ipc
