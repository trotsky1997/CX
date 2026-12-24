// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <cx/ipc/frame.hpp>

#include <chrono>
#include <cstddef>
#include <expected>
#include <functional>
#include <optional>
#include <stop_token>

namespace cx::ipc {

using FrameServiceClock = std::chrono::steady_clock;

struct FrameServiceOptions {
    std::size_t max_request_bytes = 16u * 1024u * 1024u;
    std::size_t max_reply_bytes = 16u * 1024u * 1024u;
};

// The callback selects application behavior using the request's format and
// payload. An unexpected buffer becomes an error frame with the same ID.
// The frame and its payload are borrowed only for the duration of the call.
using FrameRequestResult = std::expected<::cx::Buffer, ::cx::Buffer>;
using FrameRequestHandler = std::function<FrameRequestResult(const Frame&)>;
using FrameNotificationHandler = std::function<void(const Frame&)>;

struct FrameServiceHandlers {
    FrameRequestHandler request;
    FrameNotificationHandler notification;
};

enum class FrameDispatchStatus {
    response, application_error, notification, notification_ignored,
    cancel_observed, invalid_kind, invalid_id, invalid_format,
    request_limit, reply_limit, missing_handler, callback_exception
};

struct FrameDispatchResult {
    FrameDispatchStatus status;
    std::optional<Frame> reply;
};

// Pure transport-independent dispatch. Requests require a nonzero ID.
// Notifications and cancellations never produce replies. A cancellation
// identifies a request but cannot interrupt a callback already running.
// This sequential dispatcher retains no pending requests or cancellation IDs.
[[nodiscard]] FrameDispatchResult dispatch_frame(
    const Frame&, const FrameServiceHandlers&, FrameServiceOptions = {});

enum class FrameServeStatus {
    dispatched, eof, stopped, deadline, receive_error, send_error
};

struct FrameServeResult {
    FrameServeStatus status;
    std::optional<FrameDispatchStatus> dispatch;
    std::optional<Error> error;
};

// Borrows the caller's stream and handlers for this call. The caller must
// serialize all stream access and keep both alive. Each call receives at most
// one frame and sends its reply, if any. The deadline covers I/O and is
// checked before and after callbacks. Running callbacks must return on their
// own; stop and deadline cannot interrupt them. A reply is not sent after
// stop or deadline is observed. Transport errors are returned to the caller,
// who decides whether to close or discard the stream.
[[nodiscard]] FrameServeResult serve_next_frame(
    MessageStream&, const FrameServiceHandlers&,
    FrameServiceClock::time_point deadline,
    FrameServiceOptions = {}, std::stop_token = {});

} // namespace cx::ipc
