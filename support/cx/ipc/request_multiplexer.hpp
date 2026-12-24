// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "frame.hpp"
#include "request_state.hpp"

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <stop_token>
#include <utility>

namespace cx::ipc {

// Single-thread-owned multiplexed client. The caller pumps the stream; each
// completed response remains independently owned until take(id).
class RequestMultiplexer {
public:
    struct Event {
        enum class Kind { reply, notification };
        Kind kind;
        std::uint64_t id;
        std::optional<Frame> notification;
    };

private:
    MessageStream stream_;
    RequestState state_;

public:
    explicit RequestMultiplexer(Connection connection, RequestLimits request_limits = {},
                                FrameLimits frame_limits = {})
        : stream_(std::move(connection), frame_limits), state_(request_limits) {}
    explicit RequestMultiplexer(MessageStream stream, RequestLimits request_limits = {})
        : stream_(std::move(stream)), state_(request_limits) {}

    RequestMultiplexer(const RequestMultiplexer&) = delete;
    RequestMultiplexer& operator=(const RequestMultiplexer&) = delete;
    RequestMultiplexer(RequestMultiplexer&&) = delete;
    RequestMultiplexer& operator=(RequestMultiplexer&&) = delete;

    void close() noexcept;

    // Requests are allocated before sending so IDs remain stable. Failed sends
    // close the multiplexer because a partial frame may have reached the peer.
    [[nodiscard]] Result<std::uint64_t> submit(PayloadFormat, ::cx::Buffer,
                                                std::chrono::milliseconds,
                                                std::stop_token = {});
    [[nodiscard]] Result<void> cancel(std::uint64_t,
                                      std::chrono::milliseconds,
                                      std::stop_token = {});
    // Reads one frame and returns a notification or completed reply ID. The
    // reply payload remains available through take(id). A late cancelled
    // reply is discarded. Timeout and interruption are nonfatal; EOF and other
    // transport/protocol failures close the stream and correlation state.
    [[nodiscard]] Result<std::optional<Event>> pump(std::chrono::milliseconds,
                                                     std::stop_token = {});
    [[nodiscard]] std::optional<Frame> take(std::uint64_t id) { return state_.take(id); }
    [[nodiscard]] bool open() const noexcept { return stream_.open() && !state_.closed(); }
    [[nodiscard]] std::size_t pending() const noexcept { return state_.pending(); }
    [[nodiscard]] std::size_t retained() const noexcept { return state_.retained(); }
};

} // namespace cx::ipc
