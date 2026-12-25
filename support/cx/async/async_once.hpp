#pragma once
// SPDX-License-Identifier: Apache-2.0
#ifndef CX_ASYNC_BUILDING_MODULE
#include <coroutine>
#include <concepts>
#include <expected>
#include <memory>
#include <mutex>
#include <optional>
#include <stdexcept>
#include <type_traits>
#include <utility>

#include "event.hpp"
#endif

namespace cx::async {

enum class AsyncOnceErrorCode { cancelled, producer_abandoned, failure };

template <typename E>
class AsyncOnceError {
public:
    static AsyncOnceError cancelled() {
        return AsyncOnceError(AsyncOnceErrorCode::cancelled, std::nullopt);
    }

    static AsyncOnceError producer_abandoned() {
        return AsyncOnceError(AsyncOnceErrorCode::producer_abandoned, std::nullopt);
    }

    static AsyncOnceError failure(E error) {
        return AsyncOnceError(std::move(error));
    }

    [[nodiscard]] AsyncOnceErrorCode code() const noexcept { return code_; }
    [[nodiscard]] bool has_error() const noexcept { return error_.has_value(); }
    [[nodiscard]] const E& error() const& {
        if (!error_) throw std::logic_error("AsyncOnce error has no producer error");
        return *error_;
    }
    [[nodiscard]] E take_error() && {
        if (!error_) throw std::logic_error("AsyncOnce error has no producer error");
        E out = std::move(*error_);
        error_.reset();
        return out;
    }

private:
    explicit AsyncOnceError(AsyncOnceErrorCode code, std::optional<E> error = std::nullopt)
        : code_(code), error_(std::move(error)) {}
    explicit AsyncOnceError(E error)
        : code_(AsyncOnceErrorCode::failure), error_(std::move(error)) {}

    AsyncOnceErrorCode code_;
    std::optional<E> error_;
};

template <typename T, typename E>
class AsyncOnce final {
    static_assert(std::is_object_v<T> && !std::is_array_v<T>);
    static_assert(std::copy_constructible<E>, "AsyncOnce producer errors are copied to individual waiters");

    using Result = std::expected<std::shared_ptr<const T>, AsyncOnceError<E>>;

    struct State {
        Event ready{EventMode::manual_reset};
        std::mutex mutex;
        std::optional<Result> result;
        bool producer_finished = false, producer_taken = false;

        void store(Result&& value) {
            std::lock_guard lock(mutex);
            if (producer_finished) return;
            // A producer error can throw during its move into shared storage.
            // Keep the producer live until a result is actually stored.
            result.emplace(std::move(value));
            producer_finished = true;
        }
    };

public:
    class Producer final {
    public:
        Producer(const Producer&) = delete;
        Producer& operator=(const Producer&) = delete;
        Producer(Producer&& other) noexcept : state_(std::exchange(other.state_, {})) {}
        Producer& operator=(Producer&& other) noexcept {
            if (this != &other) {
                abandon();
                state_ = std::exchange(other.state_, {});
            }
            return *this;
        }
        ~Producer() { abandon(); }

        template <typename U>
            requires std::constructible_from<T, U&&>
        [[nodiscard]] bool set_value(U&& value) {
            if (!state_) return false;
            Result result{std::make_shared<const T>(std::forward<U>(value))};
            return publish(std::move(result));
        }

        [[nodiscard]] bool set_error(E error) {
            if (!state_) return false;
            Result result=std::unexpected(AsyncOnceError<E>::failure(std::move(error)));
            return publish(std::move(result));
        }

        [[nodiscard]] bool cancel() {
            if (!state_) return false;
            return publish(std::unexpected(AsyncOnceError<E>::cancelled()));
        }

        [[nodiscard]] bool finished() const noexcept { return !state_; }

    private:
        friend class AsyncOnce;
        explicit Producer(std::shared_ptr<State> state) noexcept : state_(std::move(state)) {}
        bool publish(Result&& result) {
            state_->store(std::move(result));
            // Consume the producer before resuming waiters inline; reentrant
            // settlement must see a finished producer.
            auto state = std::exchange(state_, {});
            state->ready.signal();
            return true;
        }
        void abandon() noexcept {
            if (!state_) return;
            auto state = std::exchange(state_, {});
            try {
                state->store(std::unexpected(AsyncOnceError<E>::producer_abandoned()));
                state->ready.signal();
            } catch (...) {
                // Destruction cannot propagate. Publishing only fails on allocation
                // while constructing the error/result, in which case waiters remain
                // pending and the State remains valid.
            }
        }
        std::shared_ptr<State> state_;
    };

    class WaitAwaiter final {
    public:
        WaitAwaiter(const WaitAwaiter&) = delete;
        WaitAwaiter& operator=(const WaitAwaiter&) = delete;
        WaitAwaiter(WaitAwaiter&&) noexcept = default;
        WaitAwaiter& operator=(WaitAwaiter&&) = delete;

        [[nodiscard]] bool await_ready() const noexcept { return false; }
        [[nodiscard]] bool await_suspend(std::coroutine_handle<> handle) {
            {
                std::lock_guard lock(state_->mutex);
                if (state_->result) return false;
            }
            return event_waiter_.await_suspend(handle);
        }
        [[nodiscard]] Result await_resume() {
            auto event_result = event_waiter_.await_resume();
            if (!event_result) {
                return std::unexpected(AsyncOnceError<E>::cancelled());
            }
            std::lock_guard lock(state_->mutex);
            if (!state_->result) {
                throw std::logic_error("AsyncOnce event signaled without a result");
            }
            return *state_->result;
        }

    private:
        friend class AsyncOnce;
        explicit WaitAwaiter(std::shared_ptr<State> state)
            : state_(std::move(state)), event_waiter_(state_->ready.wait()) {}
        std::shared_ptr<State> state_;
        Event::WaitAwaiter event_waiter_;
    };

    AsyncOnce() : state_(std::make_shared<State>()) {}
    AsyncOnce(const AsyncOnce&) = delete;
    AsyncOnce& operator=(const AsyncOnce&) = delete;
    AsyncOnce(AsyncOnce&&) noexcept = default;
    AsyncOnce& operator=(AsyncOnce&&) noexcept = default;

    // All operations, including Producer destruction, are confined to the
    // owning EventLoop thread. One producer is issued for each shared result.
    [[nodiscard]] Producer producer() const noexcept {
        if (!state_ || state_->producer_taken) return Producer({});
        state_->producer_taken = true;
        return Producer(state_);
    }
    [[nodiscard]] WaitAwaiter wait() const { return WaitAwaiter(state_); }

private:
    std::shared_ptr<State> state_;
};

} // namespace cx::async
