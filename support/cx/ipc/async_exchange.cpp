// SPDX-License-Identifier: Apache-2.0
#include <cx/ipc/async_exchange.hpp>

#include <algorithm>
#include <chrono>
#include <stop_token>
#include <utility>

namespace cx::ipc {
namespace {

using Clock = std::chrono::steady_clock;
using Milliseconds = std::chrono::milliseconds;

Error failure(ErrorCode code, const char* message) {
    return {code, "exchange", message, 0};
}

Clock::time_point deadline_after(Clock::time_point now, Milliseconds timeout) {
    if (timeout <= Milliseconds::zero()) return now;
    const auto available = std::chrono::duration_cast<Milliseconds>(Clock::time_point::max() - now);
    if (timeout >= available) return Clock::time_point::max();
    return now + timeout;
}

Milliseconds remaining(Clock::time_point deadline) {
    const auto now = Clock::now();
    if (now >= deadline) return Milliseconds::zero();
    return std::chrono::ceil<Milliseconds>(deadline - now);
}

Result<void> check(Clock::time_point deadline, std::stop_token stop) {
    if (stop.stop_requested())
        return std::unexpected(failure(ErrorCode::interrupted, "Exchange cancelled"));
    if (remaining(deadline) == Milliseconds::zero())
        return std::unexpected(failure(ErrorCode::timeout, "Exchange deadline expired"));
    return {};
}

Result<Frame> exchange(Endpoint endpoint, Frame request, ExchangeOptions options,
                       Clock::time_point deadline, std::stop_token stop) {
    if (auto state = check(deadline, stop); !state) return std::unexpected(state.error());
    if (request.kind != FrameKind::request)
        return std::unexpected(failure(ErrorCode::invalid_frame, "Expected a request frame"));
    if (options.connect.timeout <= Milliseconds::zero())
        return std::unexpected(failure(ErrorCode::timeout, "Connect timeout expired"));

    const auto connect_deadline = std::min(deadline, deadline_after(Clock::now(), options.connect.timeout));
    Result<Connection> connection = std::unexpected(failure(ErrorCode::timeout, "Connect timeout expired"));
    for (;;) {
        if (auto state = check(connect_deadline, stop); !state) return std::unexpected(state.error());
        auto connect_options = options.connect;
        // connect has no stop token. Short attempts bound cancellation latency.
        connect_options.timeout = std::min(remaining(connect_deadline), Milliseconds{50});
        if (connect_options.timeout == Milliseconds::zero()) continue;
        connection = Connection::connect(endpoint, connect_options);
        if (connection) break;
        if (connection.error().code != ErrorCode::timeout &&
            connection.error().code != ErrorCode::would_block)
            return std::unexpected(connection.error());
    }

    MessageStream stream(std::move(*connection), options.limits);
    if (auto state = check(deadline, stop); !state) return std::unexpected(state.error());
    auto sent = stream.send_for(request, remaining(deadline), stop);
    if (!sent) return std::unexpected(sent.error());
    if (auto state = check(deadline, stop); !state) return std::unexpected(state.error());
    auto received = stream.receive_for(remaining(deadline), stop);
    if (!received) return std::unexpected(received.error());
    if (auto state = check(deadline, stop); !state) return std::unexpected(state.error());
    if (!*received)
        return std::unexpected(failure(ErrorCode::closed, "Peer closed before replying"));
    Frame reply = std::move(**received);
    if (reply.id != request.id ||
        (reply.kind != FrameKind::response && reply.kind != FrameKind::error))
        return std::unexpected(failure(ErrorCode::invalid_frame, "Reply kind or correlation ID does not match"));
    return reply;
}

} // namespace

ExchangeSubmitResult try_submit_exchange(::cx::async::Executor& executor,
                                          Endpoint endpoint, Frame request,
                                          ExchangeOptions options, std::stop_token stop) {
    const auto deadline = deadline_after(Clock::now(), options.timeout);
    return executor.try_submit(
        [endpoint = std::move(endpoint), request = std::move(request), options,
         deadline, stop](std::stop_token executor_stop) mutable -> Result<Frame> {
            std::stop_source combined;
            auto cancel = [&combined]() noexcept { combined.request_stop(); };
            std::stop_callback executor_callback(executor_stop, cancel);
            std::stop_callback user_callback(stop, cancel);
            return exchange(std::move(endpoint), std::move(request), options,
                            deadline, combined.get_token());
        });
}

} // namespace cx::ipc
