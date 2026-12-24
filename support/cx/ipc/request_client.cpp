// SPDX-License-Identifier: Apache-2.0
#include "request_client.hpp"
#include <new>

#include <utility>

namespace cx::ipc {
namespace {
Error client_error(ErrorCode code, const char* operation, const char* message) {
    return {code, operation, message, 0};
}
} // namespace

void RequestClient::close() noexcept {
    state_.close();
    stream_.close();
}

Result<std::uint64_t> RequestClient::submit(PayloadFormat format, ::cx::Buffer payload,
                                            std::chrono::milliseconds timeout,
                                            std::stop_token stop) {
    auto request = state_.request(format, std::move(payload));
    if (!request)
        return std::unexpected(client_error(ErrorCode::closed, "RequestClient::submit",
                                            "client is closed, at capacity, or request exceeds its byte limit"));

    const auto id = request->id;
    auto sent = stream_.send_for(*request, timeout, stop);
    if (!sent) {
        // Roll back the entry created by request(); no cancellation is sent
        // because the request itself did not complete successfully.
        (void)state_.cancel(id);
        if (!stream_.open()) close();
        return std::unexpected(std::move(sent.error()));
    }
    return id;
}

Result<void> RequestClient::cancel(std::uint64_t id, std::chrono::milliseconds timeout,
                                   std::stop_token stop) {
    auto frame = state_.cancel(id);
    if (!frame)
        return std::unexpected(client_error(state_.closed() ? ErrorCode::closed : ErrorCode::unsupported,
                                            "RequestClient::cancel",
                                            "request is not pending or client is closed"));
    auto sent = stream_.send_for(*frame, timeout, stop);
    if (!sent) {
        close();
        return std::unexpected(std::move(sent.error()));
    }
    return {};
}

Result<std::optional<RequestClient::Event>>
RequestClient::pump(std::chrono::milliseconds timeout, std::stop_token stop) {
    if (state_.closed())
        return std::unexpected(client_error(ErrorCode::closed, "RequestClient::pump", "client is closed"));

    auto received = stream_.receive_for(timeout, stop);
    if (!received) {
        const auto code = received.error().code;
        if (code != ErrorCode::timeout && code != ErrorCode::would_block &&
            code != ErrorCode::interrupted)
            close();
        return std::unexpected(std::move(received.error()));
    }
    if (!*received) {
        close();
        return std::optional<Event>{};
    }

    Frame frame = std::move(**received);
    if (frame.kind == FrameKind::notification)
        return std::optional<Event>(Event{Event::Kind::notification, std::move(frame)});

    ReplyStatus status;
    try { status=state_.accept(frame.clone()); }
    catch(const std::bad_alloc&) {
        close();
        return std::unexpected(client_error(ErrorCode::system,"RequestClient::pump","reply could not be retained"));
    }
    if (status != ReplyStatus::accepted) {
        close();
        return std::unexpected(client_error(ErrorCode::closed, "RequestClient::pump",
                                            "peer sent an invalid, duplicate, late, or over-limit reply"));
    }
    return std::optional<Event>(Event{Event::Kind::reply, std::move(frame)});
}

} // namespace cx::ipc
