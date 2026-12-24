#pragma once
// SPDX-License-Identifier: Apache-2.0
#ifndef CX_ASYNC_BUILDING_MODULE
#include "../core/result.hpp"
#endif

#include <chrono>
#include <condition_variable>
#include <cstddef>
#include <deque>
#include <memory>
#include <mutex>
#include <optional>
#include <stop_token>
#include <type_traits>
#include <utility>

namespace cx::async {

enum class ChannelError { full, closed, cancelled, empty, zero_capacity, timed_out };
enum class ReceiveStatus { value, empty, closed };

namespace detail {
template <class T> struct ChannelState {
    explicit ChannelState(std::size_t cap) : capacity(cap) {}
    std::mutex mutex;
    std::condition_variable_any changed;
    std::deque<T> queue;
    const std::size_t capacity;
    std::size_t senders{1};
    std::size_t receivers{1};
};
} // namespace detail

template <class T> class Receiver;
template <class T> struct ChannelEndpoints;
template <class T>
    requires(std::is_object_v<T> && std::is_same_v<T, std::remove_cv_t<T>> &&
             std::is_nothrow_move_constructible_v<T> && std::is_nothrow_destructible_v<T>)
[[nodiscard]] cx::Result<ChannelEndpoints<T>, ChannelError> make_channel(std::size_t);

template <class T> class Sender {
    using State = detail::ChannelState<T>;
    using Clock = std::chrono::steady_clock;
    std::shared_ptr<State> state_;
    bool active_{false};
    explicit Sender(std::shared_ptr<State> s, bool active = true) noexcept
        : state_(std::move(s)), active_(active) {}
    template <class U> friend struct ChannelEndpoints;
    template <class U>
        requires(std::is_object_v<U> && std::is_same_v<U, std::remove_cv_t<U>> &&
                 std::is_nothrow_move_constructible_v<U> && std::is_nothrow_destructible_v<U>)
    friend cx::Result<ChannelEndpoints<U>, ChannelError> make_channel(std::size_t);
    void release() noexcept {
        if (!state_) return;
        {
            std::lock_guard lock(state_->mutex);
            if (!active_) return;
            active_ = false;
            --state_->senders;
        }
        state_->changed.notify_all();
    }
  public:
    Sender() = delete;
    Sender(const Sender&) = delete;
    Sender& operator=(const Sender&) = delete;
    Sender(Sender&& o) noexcept : state_(std::move(o.state_)), active_(std::exchange(o.active_, false)) {}
    Sender& operator=(Sender&& o) noexcept {
        if (this != &o) {
            release();
            state_ = std::move(o.state_);
            active_ = std::exchange(o.active_, false);
        }
        return *this;
    }
    ~Sender() { release(); }
    [[nodiscard]] Sender clone() const {
        if (!state_) return Sender({}, false);
        std::lock_guard lock(state_->mutex);
        if (active_) ++state_->senders;
        return Sender(state_, active_);
    }
    void close() noexcept { release(); }
    [[nodiscard]] cx::Result<void, ChannelError> try_send(T& value) {
        if (!state_) return std::unexpected(ChannelError::closed);
        std::unique_lock lock(state_->mutex);
        if (!active_ || state_->receivers == 0) return std::unexpected(ChannelError::closed);
        if (state_->queue.size() == state_->capacity) return std::unexpected(ChannelError::full);
        state_->queue.emplace_back(std::move(value));
        lock.unlock();
        state_->changed.notify_all();
        return {};
    }
    [[nodiscard]] cx::Result<void, ChannelError> send(T& value, std::stop_token token = {}) {
        if (!state_) return std::unexpected(ChannelError::closed);
        std::unique_lock lock(state_->mutex);
        const bool ready = state_->changed.wait(lock, token, [&] {
            return !active_ || state_->receivers == 0 || state_->queue.size() < state_->capacity;
        });
        if (!ready || token.stop_requested()) return std::unexpected(ChannelError::cancelled);
        if (!active_ || state_->receivers == 0) return std::unexpected(ChannelError::closed);
        state_->queue.emplace_back(std::move(value));
        lock.unlock();
        state_->changed.notify_all();
        return {};
    }
    [[nodiscard]] cx::Result<void, ChannelError> send_until(Clock::time_point deadline, T& value,
                                                       std::stop_token token = {}) {
        return send_until(value, deadline, token);
    }
    [[nodiscard]] cx::Result<void, ChannelError> send_until(T& value, Clock::time_point deadline,
                                                       std::stop_token token = {}) {
        if (!state_) return std::unexpected(ChannelError::closed);
        std::unique_lock lock(state_->mutex);
        const bool ready = state_->changed.wait_until(lock, token, deadline, [&] {
            return !active_ || state_->receivers == 0 || state_->queue.size() < state_->capacity;
        });
        if (token.stop_requested()) return std::unexpected(ChannelError::cancelled);
        if (!active_ || state_->receivers == 0) return std::unexpected(ChannelError::closed);
        if (!ready) return std::unexpected(ChannelError::timed_out);
        state_->queue.emplace_back(std::move(value));
        lock.unlock();
        state_->changed.notify_all();
        return {};
    }
    template <class Rep, class Period>
    [[nodiscard]] cx::Result<void, ChannelError> send_for(T& value, std::chrono::duration<Rep, Period> timeout,
                                                     std::stop_token token = {}) {
        return send_until(value, Clock::now() + std::chrono::duration_cast<Clock::duration>(timeout), token);
    }
};

template <class T> class Receiver {
    using State = detail::ChannelState<T>;
    using Clock = std::chrono::steady_clock;
    std::shared_ptr<State> state_;
    bool active_{false};
    explicit Receiver(std::shared_ptr<State> s, bool active = true) noexcept
        : state_(std::move(s)), active_(active) {}
    template <class U> friend struct ChannelEndpoints;
    template <class U>
        requires(std::is_object_v<U> && std::is_same_v<U, std::remove_cv_t<U>> &&
                 std::is_nothrow_move_constructible_v<U> && std::is_nothrow_destructible_v<U>)
    friend cx::Result<ChannelEndpoints<U>, ChannelError> make_channel(std::size_t);
    void release() noexcept {
        if (!state_) return;
        std::deque<T> discarded;
        {
            std::lock_guard lock(state_->mutex);
            if (!active_) return;
            active_ = false;
            --state_->receivers;
            if (state_->receivers == 0) discarded.swap(state_->queue);
        }
        state_->changed.notify_all();
    }
  public:
    Receiver() = delete;
    Receiver(const Receiver&) = delete;
    Receiver& operator=(const Receiver&) = delete;
    Receiver(Receiver&& o) noexcept : state_(std::move(o.state_)), active_(std::exchange(o.active_, false)) {}
    Receiver& operator=(Receiver&& o) noexcept {
        if (this != &o) {
            release();
            state_ = std::move(o.state_);
            active_ = std::exchange(o.active_, false);
        }
        return *this;
    }
    ~Receiver() { release(); }
    [[nodiscard]] Receiver clone() const {
        if (!state_) return Receiver({}, false);
        std::lock_guard lock(state_->mutex);
        if (active_) ++state_->receivers;
        return Receiver(state_, active_);
    }
    void close() noexcept { release(); }
    [[nodiscard]] cx::Result<std::optional<T>, ChannelError> try_receive() {
        if (!state_) return std::unexpected(ChannelError::closed);
        std::unique_lock lock(state_->mutex);
        if (!active_) return std::unexpected(ChannelError::closed);
        if (state_->queue.empty()) {
            if (state_->senders == 0) return std::optional<T>{};
            return std::unexpected(ChannelError::empty);
        }
        std::optional<T> item(std::in_place, std::move(state_->queue.front()));
        state_->queue.pop_front();
        lock.unlock();
        state_->changed.notify_all();
        return item;
    }
    [[nodiscard]] std::optional<T> receive(std::stop_token token = {}) {
        if (!state_) return std::nullopt;
        std::unique_lock lock(state_->mutex);
        const bool ready = state_->changed.wait(lock, token, [&] {
            return !active_ || !state_->queue.empty() || state_->senders == 0;
        });
        if (!ready || token.stop_requested()) return std::nullopt;
        if (!active_ || state_->queue.empty()) return std::nullopt;
        std::optional<T> item(std::in_place, std::move(state_->queue.front()));
        state_->queue.pop_front();
        lock.unlock();
        state_->changed.notify_all();
        return item;
    }
    [[nodiscard]] cx::Result<std::optional<T>, ChannelError> receive_until(Clock::time_point deadline,
                                                                       std::stop_token token = {}) {
        if (!state_) return std::unexpected(ChannelError::closed);
        std::unique_lock lock(state_->mutex);
        const bool ready = state_->changed.wait_until(lock, token, deadline, [&] {
            return !active_ || !state_->queue.empty() || state_->senders == 0;
        });
        if (token.stop_requested()) return std::unexpected(ChannelError::cancelled);
        if (!active_) return std::unexpected(ChannelError::closed);
        if (!ready) return std::unexpected(ChannelError::timed_out);
        if (state_->queue.empty()) return std::optional<T>{};
        std::optional<T> item(std::in_place, std::move(state_->queue.front()));
        state_->queue.pop_front();
        lock.unlock();
        state_->changed.notify_all();
        return item;
    }
    template <class Rep, class Period>
    [[nodiscard]] cx::Result<std::optional<T>, ChannelError> receive_for(std::chrono::duration<Rep, Period> timeout,
                                                                    std::stop_token token = {}) {
        return receive_until(Clock::now() + std::chrono::duration_cast<Clock::duration>(timeout), token);
    }
};

template <class T> struct ChannelEndpoints { Sender<T> sender; Receiver<T> receiver; };

template <class T>
    requires(std::is_object_v<T> && std::is_same_v<T, std::remove_cv_t<T>> &&
             std::is_nothrow_move_constructible_v<T> && std::is_nothrow_destructible_v<T>)
[[nodiscard]] cx::Result<ChannelEndpoints<T>, ChannelError> make_channel(std::size_t capacity) {
    if (capacity == 0) return std::unexpected(ChannelError::zero_capacity);
    auto state = std::make_shared<detail::ChannelState<T>>(capacity);
    return ChannelEndpoints<T>{Sender<T>(state), Receiver<T>(std::move(state))};
}

} // namespace cx::async
