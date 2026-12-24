// SPDX-License-Identifier: Apache-2.0
#include <cx/ipc/frame_service.hpp>

#include <algorithm>
#include <cstdint>
#include <limits>
#include <utility>

namespace cx::ipc {
namespace {

bool valid_format(PayloadFormat format) noexcept {
    switch (format) {
    case PayloadFormat::bytes:
    case PayloadFormat::json:
    case PayloadFormat::capnp:
        return true;
    }
    return false;
}

FrameDispatchResult no_reply(FrameDispatchStatus status) {
    return {status, std::nullopt};
}

bool fits_wire(std::size_t size, std::size_t limit) noexcept {
    return size <= limit && size <= std::numeric_limits<std::uint32_t>::max();
}

std::optional<FrameServeStatus> interrupted(
    FrameServiceClock::time_point deadline, std::stop_token stop) {
    if (stop.stop_requested()) return FrameServeStatus::stopped;
    if (FrameServiceClock::now() >= deadline) return FrameServeStatus::deadline;
    return std::nullopt;
}

std::chrono::milliseconds remaining(FrameServiceClock::time_point deadline) {
    const auto now = FrameServiceClock::now();
    if (now >= deadline) return std::chrono::milliseconds::zero();
    // Convert through a floating duration to avoid overflow when the caller
    // supplies a time point near the clock's maximum.
    using WideMs = std::chrono::duration<long double, std::milli>;
    const auto ms = WideMs(deadline.time_since_epoch()).count() -
                    WideMs(now.time_since_epoch()).count();
    const auto max_ms = static_cast<long double>(std::chrono::milliseconds::max().count());
    if (ms >= max_ms) return std::chrono::milliseconds::max();
    return std::chrono::ceil<std::chrono::milliseconds>(WideMs(std::max(0.0L, ms)));
}

} // namespace

FrameDispatchResult dispatch_frame(const Frame& frame,
                                   const FrameServiceHandlers& handlers,
                                   FrameServiceOptions options) {
    switch (frame.kind) {
    case FrameKind::request:
    case FrameKind::notification:
    case FrameKind::cancel:
        break;
    default:
        return no_reply(FrameDispatchStatus::invalid_kind);
    }
    if (!valid_format(frame.format)) return no_reply(FrameDispatchStatus::invalid_format);
    if (frame.kind != FrameKind::notification && frame.id == 0)
        return no_reply(FrameDispatchStatus::invalid_id);
    if (frame.kind == FrameKind::cancel) {
        if (frame.payload.size() != 0) return no_reply(FrameDispatchStatus::invalid_kind);
        return no_reply(FrameDispatchStatus::cancel_observed);
    }
    if (!fits_wire(frame.payload.size(), options.max_request_bytes))
        return no_reply(FrameDispatchStatus::request_limit);

    if (frame.kind == FrameKind::notification) {
        if (!handlers.notification) return no_reply(FrameDispatchStatus::notification_ignored);
        try {
            handlers.notification(frame);
            return no_reply(FrameDispatchStatus::notification);
        } catch (...) {
            return no_reply(FrameDispatchStatus::callback_exception);
        }
    }
    if (!handlers.request) return no_reply(FrameDispatchStatus::missing_handler);
    try {
        auto result = handlers.request(frame);
        auto& payload = result ? *result : result.error();
        if (!fits_wire(payload.size(), options.max_reply_bytes))
            return no_reply(FrameDispatchStatus::reply_limit);
        const auto status = result ? FrameDispatchStatus::response : FrameDispatchStatus::application_error;
        const auto kind = result ? FrameKind::response : FrameKind::error;
        return {status, Frame{kind, frame.format, frame.id, std::move(payload)}};
    } catch (...) {
        return no_reply(FrameDispatchStatus::callback_exception);
    }
}

FrameServeResult serve_next_frame(MessageStream& stream,
                                  const FrameServiceHandlers& handlers,
                                  FrameServiceClock::time_point deadline,
                                  FrameServiceOptions options, std::stop_token stop) {
    if (auto why = interrupted(deadline, stop)) return {*why, {}, {}};
    auto incoming = stream.receive_for(remaining(deadline), stop);
    if (!incoming) {
        if (auto why = interrupted(deadline, stop)) return {*why, {}, std::move(incoming.error())};
        return {FrameServeStatus::receive_error, {}, std::move(incoming.error())};
    }
    if (!*incoming) return {FrameServeStatus::eof, {}, {}};
    if (auto why = interrupted(deadline, stop)) return {*why, {}, {}};
    auto dispatched = dispatch_frame(**incoming, handlers, options);
    if (auto why = interrupted(deadline, stop)) return {*why, dispatched.status, {}};
    if (dispatched.reply) {
        auto sent = stream.send_for(*dispatched.reply, remaining(deadline), stop);
        if (!sent) {
            if (auto why = interrupted(deadline, stop))
                return {*why, dispatched.status, std::move(sent.error())};
            return {FrameServeStatus::send_error, dispatched.status, std::move(sent.error())};
        }
    }
    return {FrameServeStatus::dispatched, dispatched.status, {}};
}

} // namespace cx::ipc
