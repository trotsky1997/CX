// SPDX-License-Identifier: Apache-2.0
#include <cx/ipc/async_message_stream.hpp>

#include <algorithm>
#include <chrono>
#include <condition_variable>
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
} // namespace

struct AsyncMessageStream::State {
    explicit State(Connection connection, FrameLimits limits)
        : stream(std::move(connection), limits), connected(stream.open()) {}
    std::mutex mutex;
    std::condition_variable changed;
    MessageStream stream;
    bool connected;
    bool busy = false;
    bool closed = false;

    // A single operation owns the decoder and handle across poll attempts.
    // The mutex only protects admission and published state, never I/O.
    struct Operation {
        State& state;
        bool owns = false;
        explicit Operation(State& state) : state(state) {}
        Operation(const Operation&) = delete;
        Operation& operator=(const Operation&) = delete;
        ~Operation() {
            if (!owns) return;
            std::lock_guard lock(state.mutex);
            if (state.closed) state.stream.close();
            state.connected = state.stream.open();
            state.busy = false;
            state.changed.notify_all();
        }

        Result<Milliseconds> next(Clock::time_point deadline, std::stop_token stop,
                                  const char* cancelled, const char* expired) {
            std::unique_lock lock(state.mutex);
            for (;;) {
                if (state.closed) return std::unexpected(failure(ErrorCode::closed, "Stream is closed"));
                if (stop.stop_requested()) return std::unexpected(failure(ErrorCode::interrupted, cancelled));
                const auto left = remaining(deadline);
                if (left == Milliseconds::zero()) return std::unexpected(failure(ErrorCode::timeout, expired));
                const auto slice = std::min(left, poll_interval);
                if (owns || !state.busy) {
                    state.busy = owns = true;
                    return slice;
                }
                state.changed.wait_for(lock, slice);
            }
        }
    };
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
    if (!state) return std::unexpected(::cx::async::ExecutorError::closed);
    const auto deadline = deadline_after(Clock::now(), timeout);
    return executor.try_submit([state, frame = std::move(frame), deadline, stop](std::stop_token executor_stop) mutable -> Result<void> {
        std::stop_source combined;
        auto cancel = [&combined]() noexcept { combined.request_stop(); };
        std::stop_callback executor_callback(executor_stop, cancel);
        std::stop_callback user_callback(stop, cancel);
        const auto token = combined.get_token();
        State::Operation operation(*state);
        for (;;) {
            auto slice = operation.next(deadline, token, "Send cancelled", "Send deadline expired");
            if (!slice) return std::unexpected(std::move(slice.error()));
            auto result = state->stream.send_for(frame, *slice, token);
            if (result || (result.error().code != ErrorCode::timeout &&
                           result.error().code != ErrorCode::would_block) || !state->stream.open())
                return result;
        }
    });
}

ReceiveSubmitResult AsyncMessageStream::try_receive(::cx::async::Executor& executor,
                                                     Milliseconds timeout, std::stop_token stop) {
    auto state = state_;
    if (!state) return std::unexpected(::cx::async::ExecutorError::closed);
    const auto deadline = deadline_after(Clock::now(), timeout);
    return executor.try_submit([state, deadline, stop](std::stop_token executor_stop) -> Result<std::optional<Frame>> {
        std::stop_source combined;
        auto cancel = [&combined]() noexcept { combined.request_stop(); };
        std::stop_callback executor_callback(executor_stop, cancel);
        std::stop_callback user_callback(stop, cancel);
        const auto token = combined.get_token();
        State::Operation operation(*state);
        for (;;) {
            auto slice = operation.next(deadline, token, "Receive cancelled", "Receive deadline expired");
            if (!slice) return std::unexpected(std::move(slice.error()));
            auto result = state->stream.receive_for(*slice, token);
            if (result || (result.error().code != ErrorCode::timeout &&
                           result.error().code != ErrorCode::would_block) || !state->stream.open())
                return result;
        }
    });
}

bool AsyncMessageStream::open() const noexcept {
    auto state = state_;
    if (!state) return false;
    std::lock_guard lock(state->mutex);
    return !state->closed && state->connected;
}

void AsyncMessageStream::close() noexcept {
    auto state = state_;
    if (!state) return;
    std::lock_guard lock(state->mutex);
    if (state->closed) return;
    state->closed = true;
    // An active owner closes on release, including cancellation and unwind.
    if (!state->busy) state->stream.close();
    state->changed.notify_all();
}

} // namespace cx::ipc
