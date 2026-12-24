// SPDX-License-Identifier: Apache-2.0
#include <cx/ipc/async_listener.hpp>

#include <algorithm>
#include <chrono>
#include <mutex>
#include <stop_token>
#include <utility>

namespace cx::ipc {
namespace {
using Clock = std::chrono::steady_clock;
using Milliseconds = std::chrono::milliseconds;

Error failure(ErrorCode code, const char* message) {
    return {code, "async_listener", message, 0};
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
} // namespace

struct AsyncListener::State {
    explicit State(Listener value) : listener(std::move(value)) {}
    std::mutex mutex;
    Listener listener;
    bool accepting = false;
    bool closed = false;
    std::stop_source close_stop;
};

AsyncListener::AsyncListener(std::shared_ptr<State> state) noexcept : state_(std::move(state)) {}
AsyncListener::~AsyncListener() { close(); }
AsyncListener::AsyncListener(AsyncListener&& other) noexcept : state_(std::move(other.state_)) {}
AsyncListener& AsyncListener::operator=(AsyncListener&& other) noexcept {
    if (this != &other) {
        close();
        state_ = std::move(other.state_);
    }
    return *this;
}

Result<AsyncListener> AsyncListener::listen(const Endpoint& endpoint, ListenOptions options) {
    auto listener = Listener::listen(endpoint, options);
    if (!listener) return std::unexpected(listener.error());
    return AsyncListener(std::make_shared<State>(std::move(*listener)));
}

::cx::Result<std::future<Result<Connection>>, ::cx::async::ExecutorError>
AsyncListener::try_accept(::cx::async::Executor& executor, Milliseconds timeout,
                          std::stop_token stop) {
    auto state = state_;
    if (!state) {
        // Closed listeners are reported as a ready asynchronous result.
        auto task = executor.try_submit([](std::stop_token) -> Result<Connection> {
            return std::unexpected(failure(ErrorCode::closed, "Listener is closed"));
        });
        if (!task) return std::unexpected(task.error());
        return std::move(*task);
    }

    const auto deadline = deadline_after(Clock::now(), timeout);
    {
        std::lock_guard lock(state->mutex);
        if (state->closed) {
            auto task = executor.try_submit([](std::stop_token) -> Result<Connection> {
                return std::unexpected(failure(ErrorCode::closed, "Listener is closed"));
            });
            if (!task) return std::unexpected(task.error());
            return std::move(*task);
        }
        if (state->accepting)
            return std::unexpected(::cx::async::ExecutorError::submission_failure);
        state->accepting = true;
    }

    auto submitted = executor.try_submit(
        [state, deadline, stop](std::stop_token executor_stop) mutable -> Result<Connection> {
            struct Completion {
                std::shared_ptr<State> state;
                ~Completion() {
                    std::lock_guard lock(state->mutex);
                    state->accepting = false;
                }
            } completion{state};

            std::stop_source combined;
            auto cancel = [&combined]() noexcept { combined.request_stop(); };
            std::stop_callback executor_callback(executor_stop, cancel);
            std::stop_callback user_callback(stop, cancel);
            std::stop_callback close_callback(state->close_stop.get_token(), cancel);

            for (;;) {
                if (combined.stop_requested())
                    return std::unexpected(failure(ErrorCode::interrupted, "Accept cancelled"));
                const auto left = remaining(deadline);
                if (left == Milliseconds::zero())
                    return std::unexpected(failure(ErrorCode::timeout, "Accept deadline expired"));
                const auto attempt = std::min(left, Milliseconds{50});
                auto accepted = state->listener.accept_for(attempt, combined.get_token());
                if (accepted) return accepted;
                if (accepted.error().code != ErrorCode::timeout &&
                    accepted.error().code != ErrorCode::would_block)
                    return std::unexpected(accepted.error());
            }
        });

    if (!submitted) {
        std::lock_guard lock(state->mutex);
        state->accepting = false;
        return std::unexpected(submitted.error());
    }
    return std::move(*submitted);
}

bool AsyncListener::open() const noexcept {
    auto state = state_;
    if (!state) return false;
    std::lock_guard lock(state->mutex);
    return !state->closed && state->listener.open();
}

void AsyncListener::close() noexcept {
    auto state = std::move(state_);
    if (!state) return;
    bool request = false;
    {
        std::lock_guard lock(state->mutex);
        if (!state->closed) {
            state->closed = true;
            request = true;
        }
    }
    if (request) state->close_stop.request_stop();
    // State remains owned by a queued or active job. Its listener is destroyed
    // only after that job releases its shared reference.
}

} // namespace cx::ipc
