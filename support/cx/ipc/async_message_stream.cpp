// SPDX-License-Identifier: Apache-2.0
#include <cx/ipc/async_message_stream.hpp>

#include <algorithm>
#include <chrono>
#include <mutex>
#include <stop_token>
#include <utility>

namespace cx::ipc {
namespace {
using Clock = std::chrono::steady_clock;
using Milliseconds = std::chrono::milliseconds;
constexpr Milliseconds poll_interval{20};

Clock::time_point deadline_after(Clock::time_point now, Milliseconds timeout) {
    if (timeout <= Milliseconds::zero()) return now;
    const auto available = std::chrono::duration_cast<Milliseconds>(Clock::time_point::max() - now);
    return timeout >= available ? Clock::time_point::max() : now + timeout;
}

Milliseconds remaining(Clock::time_point deadline) {
    const auto now = Clock::now();
    if (now >= deadline) return Milliseconds::zero();
    return std::chrono::ceil<Milliseconds>(deadline - now);
}

Error failure(ErrorCode code, const char* message) {
    return {code, "AsyncMessageStream", message, 0};
}

std::stop_token combined_token(std::stop_token executor_stop, std::stop_token user_stop,
                               std::stop_source& combined,
                               std::stop_callback<std::function<void()>>& executor_callback,
                               std::stop_callback<std::function<void()>>& user_callback) {
    auto cancel = [&combined]() noexcept { combined.request_stop(); };
    executor_callback = std::stop_callback<std::function<void()>>(executor_stop, cancel);
    user_callback = std::stop_callback<std::function<void()>>(user_stop, cancel);
    return combined.get_token();
}
} // namespace

struct AsyncMessageStream::State {
    explicit State(Connection connection, FrameLimits limits) : stream(std::move(connection), limits) {}
    mutable std::mutex mutex;
    MessageStream stream;
    bool closed = false;
};

AsyncMessageStream::AsyncMessageStream(std::shared_ptr<State> state) noexcept : state_(std::move(state)) {}
AsyncMessageStream::AsyncMessageStream(Connection connection, FrameLimits limits)
    : state_(std::make_shared<State>(std::move(connection), limits)) {}
AsyncMessageStream::~AsyncMessageStream() { close(); }
AsyncMessageStream::AsyncMessageStream(AsyncMessageStream&&) noexcept = default;
AsyncMessageStream& AsyncMessageStream::operator=(AsyncMessageStream&& other) noexcept {
    if (this != &other) { close(); state_ = std::move(other.state_); }
    return *this;
}

MessageSubmitResult AsyncMessageStream::try_send(::cx::async::Executor& executor, Frame frame,
                                                  Milliseconds timeout, std::stop_token stop) {
    auto state = state_;
    if (!state) return std::unexpected(::cx::async::ExecutorError::stopped);
    const auto deadline = deadline_after(Clock::now(), timeout);
    return executor.try_submit([state, frame = std::move(frame), deadline, stop](std::stop_token executor_stop) mutable -> Result<void> {
        std::stop_source combined;
        std::stop_callback<std::function<void()>> executor_callback;
        std::stop_callback<std::function<void()>> user_callback;
        const auto token = combined_token(executor_stop, stop, combined, executor_callback, user_callback);
        std::unique_lock lock(state->mutex);
        if (state->closed) return std::unexpected(failure(ErrorCode::closed, "Stream is closed"));
        for (;;) {
            if (token.stop_requested()) return std::unexpected(failure(ErrorCode::interrupted, "Send cancelled"));
            const auto left = remaining(deadline);
            if (left == Milliseconds::zero()) return std::unexpected(failure(ErrorCode::timeout, "Send deadline expired"));
            auto result = state->stream.send_for(frame, std::min(left, poll_interval), token);
            if (result || (result.error().code != ErrorCode::timeout && result.error().code != ErrorCode::would_block)) return result;
            if (state->closed) return std::unexpected(failure(ErrorCode::closed, "Stream is closed"));
        }
    });
}

ReceiveSubmitResult AsyncMessageStream::try_receive(::cx::async::Executor& executor,
                                                     Milliseconds timeout, std::stop_token stop) {
    auto state = state_;
    if (!state) return std::unexpected(::cx::async::ExecutorError::stopped);
    const auto deadline = deadline_after(Clock::now(), timeout);
    return executor.try_submit([state, deadline, stop](std::stop_token executor_stop) -> Result<std::optional<Frame>> {
        std::stop_source combined;
        std::stop_callback<std::function<void()>> executor_callback;
        std::stop_callback<std::function<void()>> user_callback;
        const auto token = combined_token(executor_stop, stop, combined, executor_callback, user_callback);
        std::unique_lock lock(state->mutex);
        if (state->closed) return std::unexpected(failure(ErrorCode::closed, "Stream is closed"));
        for (;;) {
            if (token.stop_requested()) return std::unexpected(failure(ErrorCode::interrupted, "Receive cancelled"));
            const auto left = remaining(deadline);
            if (left == Milliseconds::zero()) return std::unexpected(failure(ErrorCode::timeout, "Receive deadline expired"));
            auto result = state->stream.receive_for(std::min(left, poll_interval), token);
            if (result || (result.error().code != ErrorCode::timeout && result.error().code != ErrorCode::would_block)) return result;
            if (state->closed) return std::unexpected(failure(ErrorCode::closed, "Stream is closed"));
        }
    });
}

bool AsyncMessageStream::open() const noexcept {
    auto state = state_;
    if (!state) return false;
    std::lock_guard lock(state->mutex);
    return !state->closed && state->stream.open();
}

void AsyncMessageStream::close() noexcept {
    auto state = state_;
    if (!state) return;
    std::lock_guard lock(state->mutex);
    state->closed = true;
}

} // namespace cx::ipc
