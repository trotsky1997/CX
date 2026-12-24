// SPDX-License-Identifier: Apache-2.0
#include "request_multiplexer.hpp"

namespace cx::ipc {
namespace {
bool transient(const Error& error) noexcept {
    return error.code == ErrorCode::timeout || error.code == ErrorCode::interrupted;
}
}

void RequestMultiplexer::close() noexcept {
    state_.close();
    stream_.close();
}

Result<std::uint64_t> RequestMultiplexer::submit(PayloadFormat format, ::cx::Buffer payload,
                                                  std::chrono::milliseconds timeout,
                                                  std::stop_token stop) {
    if (!open())
        return std::unexpected(Error{ErrorCode::closed, "submit", "multiplexer is closed"});
    auto request = state_.request(format, std::move(payload));
    if (!request)
        return std::unexpected(Error{ErrorCode::limit, "submit", "request limit reached or request rejected"});
    const auto id = request->id;
    auto sent = stream_.send_for(*request, timeout, stop);
    if (!sent) {
        close();
        return std::unexpected(sent.error());
    }
    return id;
}

Result<void> RequestMultiplexer::cancel(std::uint64_t id, std::chrono::milliseconds timeout,
                                        std::stop_token stop) {
    if (!open())
        return std::unexpected(Error{ErrorCode::closed, "cancel", "multiplexer is closed"});
    auto frame = state_.cancel(id);
    if (!frame)
        return std::unexpected(Error{ErrorCode::invalid_frame, "cancel", "request is not pending"});
    auto sent = stream_.send_for(*frame, timeout, stop);
    if (!sent) {
        close();
        return std::unexpected(sent.error());
    }
    return {};
}

Result<std::optional<RequestMultiplexer::Event>> RequestMultiplexer::pump(
    std::chrono::milliseconds timeout, std::stop_token stop) {
    if (!open())
        return std::unexpected(Error{ErrorCode::closed, "pump", "multiplexer is closed"});
    auto received = stream_.receive_for(timeout, stop);
    if (!received) {
        if (!transient(received.error())) close();
        return std::unexpected(received.error());
    }
    if (!*received) {
        close();
        return std::unexpected(Error{ErrorCode::closed, "pump", "peer closed the stream"});
    }
    Frame frame = std::move(**received);
    if (frame.kind == FrameKind::notification)
        return std::optional<Event>{Event{Event::Kind::notification, frame.id, std::move(frame)}};
    if (frame.kind != FrameKind::response && frame.kind != FrameKind::error) {
        close();
        return std::unexpected(Error{ErrorCode::invalid_frame, "pump", "unexpected frame kind"});
    }
    const auto id = frame.id;
    const auto status = state_.accept(std::move(frame));
    if (status == ReplyStatus::late) return std::optional<Event>{};
    if (status != ReplyStatus::accepted) {
        close();
        return std::unexpected(Error{ErrorCode::invalid_frame, "pump", "unmatched, duplicate, or oversized response"});
    }
    return std::optional<Event>{Event{Event::Kind::reply, id, std::nullopt}};
}

} // namespace cx::ipc
