// SPDX-License-Identifier: Apache-2.0
#include <cx/ipc/frame_service.hpp>

#include <array>
#include <cassert>
#include <chrono>
#include <cstddef>
#include <stdexcept>
#include <stop_token>
#include <utility>

namespace {
using namespace cx::ipc;

::cx::Buffer body() {
    const std::array<std::byte, 3> bytes{std::byte{1}, std::byte{2}, std::byte{3}};
    return ::cx::Buffer::copy(::cx::Bytes(bytes));
}

Frame request() {
    return {FrameKind::request, PayloadFormat::json, 42, body()};
}

void correlated_response() {
    int calls = 0;
    FrameServiceHandlers handlers;
    handlers.request = [&](const Frame& frame) -> FrameRequestResult {
        ++calls;
        assert(frame.format == PayloadFormat::json);
        assert(frame.id == 42);
        return ::cx::Buffer::copy(frame.payload.bytes());
    };
    auto input = request();
    auto result = dispatch_frame(input, handlers);
    assert(calls == 1);
    assert(result.status == FrameDispatchStatus::response);
    assert(result.reply);
    assert(result.reply->kind == FrameKind::response);
    assert(result.reply->format == PayloadFormat::json);
    assert(result.reply->id == input.id);
    assert(result.reply->payload.size() == 3);
    assert(result.reply->payload.bytes()[2] == std::byte{3});
}

void correlated_error() {
    FrameServiceHandlers handlers;
    handlers.request = [](const Frame&) -> FrameRequestResult {
        return std::unexpected(body());
    };
    auto input = request();
    auto result = dispatch_frame(input, handlers);
    assert(result.status == FrameDispatchStatus::application_error);
    assert(result.reply);
    assert(result.reply->kind == FrameKind::error);
    assert(result.reply->id == 42);
    assert(result.reply->format == PayloadFormat::json);
    assert(result.reply->payload.size() == 3);
}

void notifications_and_cancellation() {
    int requests = 0;
    int notifications = 0;
    FrameServiceHandlers handlers;
    handlers.request = [&](const Frame&) -> FrameRequestResult {
        ++requests;
        return body();
    };
    handlers.notification = [&](const Frame&) { ++notifications; };
    Frame notification{FrameKind::notification, PayloadFormat::bytes, 0, body()};
    auto result = dispatch_frame(notification, handlers);
    assert(result.status == FrameDispatchStatus::notification && !result.reply);
    assert(notifications == 1 && requests == 0);
    auto ignored = dispatch_frame(notification, {});
    assert(ignored.status == FrameDispatchStatus::notification_ignored && !ignored.reply);
    Frame cancel{FrameKind::cancel, PayloadFormat::bytes, 42, {}};
    auto cancelled = dispatch_frame(cancel, handlers);
    assert(cancelled.status == FrameDispatchStatus::cancel_observed && !cancelled.reply);
    assert(requests == 0 && notifications == 1);
    auto input = request();
    auto subsequent = dispatch_frame(input, handlers);
    assert(subsequent.status == FrameDispatchStatus::response && requests == 1);
    cancel.id = 0;
    assert(dispatch_frame(cancel, handlers).status == FrameDispatchStatus::invalid_id);
    cancel.id = 42;
    cancel.payload = body();
    assert(dispatch_frame(cancel, handlers).status == FrameDispatchStatus::invalid_kind);
}

void rejected_frames_and_limits() {
    int calls = 0;
    FrameServiceHandlers handlers;
    handlers.request = [&](const Frame&) -> FrameRequestResult { ++calls; return body(); };
    auto input = request();
    input.kind = FrameKind::response;
    assert(dispatch_frame(input, handlers).status == FrameDispatchStatus::invalid_kind);
    input.kind = static_cast<FrameKind>(65535);
    assert(dispatch_frame(input, handlers).status == FrameDispatchStatus::invalid_kind);
    input.kind = FrameKind::request;
    input.id = 0;
    assert(dispatch_frame(input, handlers).status == FrameDispatchStatus::invalid_id);
    input.id = 42;
    input.format = static_cast<PayloadFormat>(99);
    assert(dispatch_frame(input, handlers).status == FrameDispatchStatus::invalid_format);
    input.format = PayloadFormat::bytes;
    auto limited = dispatch_frame(input, handlers, {2, 3});
    assert(limited.status == FrameDispatchStatus::request_limit && !limited.reply && calls == 0);
    auto reply_limited = dispatch_frame(input, handlers, {3, 2});
    assert(reply_limited.status == FrameDispatchStatus::reply_limit && !reply_limited.reply && calls == 1);
    auto boundary = dispatch_frame(input, handlers, {3, 3});
    assert(boundary.status == FrameDispatchStatus::response && calls == 2);
    assert(dispatch_frame(input, {}).status == FrameDispatchStatus::missing_handler);
}

void callback_exceptions() {
    FrameServiceHandlers handlers;
    handlers.request = [](const Frame&) -> FrameRequestResult { throw std::runtime_error("request"); };
    handlers.notification = [](const Frame&) { throw std::runtime_error("notification"); };
    auto input = request();
    auto result = dispatch_frame(input, handlers);
    assert(result.status == FrameDispatchStatus::callback_exception && !result.reply);
    input.kind = FrameKind::notification;
    auto notification = dispatch_frame(input, handlers);
    assert(notification.status == FrameDispatchStatus::callback_exception && !notification.reply);
}

} // namespace

int main() {
    correlated_response();
    correlated_error();
    notifications_and_cancellation();
    rejected_frames_and_limits();
    callback_exceptions();
}
