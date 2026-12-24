// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "request_state.hpp"

#include <chrono>
#include <cstdint>
#include <optional>
#include <stop_token>
#include <utility>

namespace cx::ipc {

// One thread owns a RequestClient and performs all calls on it. The client
// owns both its transport and its correlation state.
class RequestClient {
public:
    struct Event {
        enum class Kind { reply, notification };
        Kind kind;
        Frame frame;
    };

private:
    MessageStream stream_;
    RequestState state_;

public:
    void close() noexcept;
    explicit RequestClient(Connection connection, RequestLimits request_limits = {},
                           FrameLimits frame_limits = {})
        : stream_(std::move(connection), frame_limits), state_(request_limits) {}
    explicit RequestClient(MessageStream stream, RequestLimits request_limits = {})
        : stream_(std::move(stream)), state_(request_limits) {}

    RequestClient(const RequestClient&) = delete;
    RequestClient& operator=(const RequestClient&) = delete;
    RequestClient(RequestClient&&) = delete;
    RequestClient& operator=(RequestClient&&) = delete;

    // Uses the supplied timeout for this send. On failure, removes the new
    // correlation entry so a later request cannot retain it.
    [[nodiscard]] Result<std::uint64_t> submit(PayloadFormat, ::cx::Buffer payload,
                                                std::chrono::milliseconds timeout,
                                                std::stop_token stop = {});

    // Removes a pending request and sends its cancellation frame. A transport
    // failure closes the client because the peer may have received the cancel
    // only partially.
    [[nodiscard]] Result<void> cancel(std::uint64_t id,
                                      std::chrono::milliseconds timeout,
                                      std::stop_token stop = {});

    // Reads exactly one frame using the supplied timeout. Timeout and
    // interruption are returned as errors without closing the client. EOF or
    // any other transport/protocol failure closes both state and stream.
    // Notifications are returned as events and do not affect request state.
    [[nodiscard]] Result<std::optional<Event>> pump(std::chrono::milliseconds timeout,
                                                     std::stop_token stop = {});

    // Transfers an owning response or error frame out of the correlation state.
    [[nodiscard]] std::optional<Frame> take(std::uint64_t id) { return state_.take(id); }

    [[nodiscard]] bool open() const noexcept { return stream_.open() && !state_.closed(); }
    [[nodiscard]] std::size_t pending() const noexcept { return state_.pending(); }
    [[nodiscard]] std::size_t retained() const noexcept { return state_.retained(); }
};

} // namespace cx::ipc
