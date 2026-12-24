#pragma once

#ifndef CX_ASYNC_BUILDING_MODULE
#include <coroutine>
#include <cstddef>
#include <deque>
#include <expected>
#include <list>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#endif

namespace cx::async {

inline constexpr std::size_t kDefaultMaxWaiters = 1024;

enum class AsyncErrorCode {
    InvalidCapacity,
    InvalidPermits,
    CountOverflow,
    WaitQueueFull,
    Closed,
    NotLocked,
    InvalidHandle,
};

[[nodiscard]] constexpr std::string_view to_string(AsyncErrorCode code) noexcept {
    switch (code) {
        case AsyncErrorCode::InvalidCapacity:
            return "invalid_capacity";
        case AsyncErrorCode::InvalidPermits:
            return "invalid_permits";
        case AsyncErrorCode::CountOverflow:
            return "count_overflow";
        case AsyncErrorCode::WaitQueueFull:
            return "wait_queue_full";
        case AsyncErrorCode::Closed:
            return "closed";
        case AsyncErrorCode::NotLocked:
            return "not_locked";
        case AsyncErrorCode::InvalidHandle:
            return "invalid_handle";
    }
    return "unknown";
}

struct AsyncError {
    AsyncErrorCode code{AsyncErrorCode::Closed};
    std::string message{};

    [[nodiscard]] constexpr std::string_view code_string() const noexcept {
        return to_string(code);
    }

    [[nodiscard]] bool operator==(const AsyncError&) const = default;
};

template <typename T>
using Result = std::expected<T, AsyncError>;

struct SemaphoreConfig {
    std::size_t initial_count = 1;
    std::size_t max_count = 1;
    std::size_t max_waiters = kDefaultMaxWaiters;
};

namespace detail {

enum class WaitState {
    Queued,
    Granted,
    Closed,
    Cancelled,
};

struct WaitNode {
    std::size_t permits = 0;
    std::coroutine_handle<> handle{};
    WaitState state = WaitState::Queued;
    Result<void> result{};
    std::list<std::shared_ptr<WaitNode>>::iterator it{};
};

struct SemaphoreState {
    std::size_t available = 0;
    std::size_t max_count = 0;
    std::size_t max_waiters = 0;
    bool closed = false;
    std::list<std::shared_ptr<WaitNode>> waiters{};

    SemaphoreState(std::size_t init, std::size_t max_c, std::size_t max_w) noexcept
        : available(init), max_count(max_c), max_waiters(max_w) {}

    void drain_waiters() {
        while (!waiters.empty()) {
            auto node = waiters.front();
            if (closed) {
                waiters.pop_front();
                node->state = WaitState::Closed;
                node->result = std::unexpected(AsyncError{
                    AsyncErrorCode::Closed, "semaphore closed"});
                auto h = std::exchange(node->handle, {});
                if (h) {
                    h.resume();
                }
                continue;
            }
            if (available < node->permits) {
                break;
            }
            available -= node->permits;
            waiters.pop_front();
            node->state = WaitState::Granted;
            node->result = {};
            auto h = std::exchange(node->handle, {});
            if (h) {
                h.resume();
            }
        }
    }

    [[nodiscard]] Result<void> release_internal(std::size_t permits) {
        if (closed) {
            return std::unexpected(AsyncError{
                AsyncErrorCode::Closed, "semaphore is closed"});
        }
        if (permits == 0) {
            return std::unexpected(AsyncError{
                AsyncErrorCode::InvalidPermits, "release permits must be greater than zero"});
        }
        if (permits > max_count - available) {
            return std::unexpected(AsyncError{
                AsyncErrorCode::CountOverflow, "release exceeds semaphore max_count"});
        }
        available += permits;
        drain_waiters();
        return {};
    }

    void close_internal() {
        if (closed) {
            return;
        }
        closed = true;
        drain_waiters();
    }
};

}  // namespace detail

class AsyncSemaphore;

class AsyncSemaphoreGuard {
public:
    AsyncSemaphoreGuard() noexcept = default;

    AsyncSemaphoreGuard(const AsyncSemaphoreGuard&) = delete;
    AsyncSemaphoreGuard& operator=(const AsyncSemaphoreGuard&) = delete;

    AsyncSemaphoreGuard(AsyncSemaphoreGuard&& other) noexcept
        : state_(std::move(other.state_)),
          permits_(std::exchange(other.permits_, 0)) {}

    AsyncSemaphoreGuard& operator=(AsyncSemaphoreGuard&& other) noexcept {
        if (this != &other) {
            auto old_state = std::exchange(state_, std::move(other.state_));
            const auto old_permits = std::exchange(permits_, std::exchange(other.permits_, 0));
            if (old_state && old_permits > 0) {
                (void)old_state->release_internal(old_permits);
            }
        }
        return *this;
    }

    ~AsyncSemaphoreGuard() {
        auto state = std::exchange(state_, {});
        const auto permits = std::exchange(permits_, 0);
        if (state && permits > 0) {
            (void)state->release_internal(permits);
        }
    }

    [[nodiscard]] bool owns_permits() const noexcept {
        return state_ != nullptr && permits_ > 0;
    }

    [[nodiscard]] explicit operator bool() const noexcept {
        return owns_permits();
    }

    [[nodiscard]] std::size_t permits() const noexcept {
        return permits_;
    }

    [[nodiscard]] Result<void> release() {
        auto state = std::exchange(state_, {});
        const auto permits = std::exchange(permits_, 0);
        if (!state || permits == 0) {
            return std::unexpected(AsyncError{
                AsyncErrorCode::InvalidPermits, "guard does not own any permits"});
        }
        return state->release_internal(permits);
    }

    [[nodiscard]] std::size_t disarm() noexcept {
        state_.reset();
        return std::exchange(permits_, 0);
    }

private:
    friend class AsyncSemaphore;

    AsyncSemaphoreGuard(std::shared_ptr<detail::SemaphoreState> state, std::size_t permits) noexcept
        : state_(std::move(state)), permits_(permits) {}

    std::shared_ptr<detail::SemaphoreState> state_{};
    std::size_t permits_ = 0;
};

/**
 * @brief Bounded single-consumer-thread coroutine counting semaphore.
 *
 * Not cross-thread safe: acquire, try_acquire, release, and close must be
 * called on the same consumer thread. release() and close() resume eligible
 * suspended coroutines inline on the caller's stack without a post queue.
 */
class AsyncSemaphore {
public:
    class AcquireAwaiter {
    public:
        AcquireAwaiter(const AcquireAwaiter&) = delete;
        AcquireAwaiter& operator=(const AcquireAwaiter&) = delete;

        AcquireAwaiter(AcquireAwaiter&& other) noexcept
            : state_(std::move(other.state_)),
              permits_(std::exchange(other.permits_, 0)),
              acquired_unconsumed_(std::exchange(other.acquired_unconsumed_, false)),
              result_(std::move(other.result_)),
              node_(std::move(other.node_)) {}

        AcquireAwaiter& operator=(AcquireAwaiter&&) = delete;

        ~AcquireAwaiter() {
            auto state = std::move(state_);
            if (!state) {
                return;
            }
            if (acquired_unconsumed_ && permits_ > 0) {
                acquired_unconsumed_ = false;
                (void)state->release_internal(permits_);
                return;
            }
            if (node_ && node_->state == detail::WaitState::Queued) {
                node_->state = detail::WaitState::Cancelled;
                node_->handle = {};
                state->waiters.erase(node_->it);
                node_.reset();
                state->drain_waiters();
            }
        }

        [[nodiscard]] bool await_ready() noexcept {
            if (!state_) {
                result_ = std::unexpected(AsyncError{
                    AsyncErrorCode::Closed, "semaphore is not initialized or closed"});
                return true;
            }
            if (permits_ == 0 || permits_ > state_->max_count) {
                result_ = std::unexpected(AsyncError{
                    AsyncErrorCode::InvalidPermits, "requested permits out of valid range"});
                return true;
            }
            if (state_->closed) {
                result_ = std::unexpected(AsyncError{
                    AsyncErrorCode::Closed, "semaphore is closed"});
                return true;
            }
            if (state_->waiters.empty() && state_->available >= permits_) {
                state_->available -= permits_;
                acquired_unconsumed_ = true;
                result_ = {};
                return true;
            }
            if (state_->waiters.size() >= state_->max_waiters) {
                result_ = std::unexpected(AsyncError{
                    AsyncErrorCode::WaitQueueFull, "semaphore wait queue is full"});
                return true;
            }
            return false;
        }

        [[nodiscard]] bool await_suspend(std::coroutine_handle<> handle) {
            if (!handle) {
                result_ = std::unexpected(AsyncError{
                    AsyncErrorCode::InvalidHandle, "cannot suspend null coroutine handle"});
                return false;
            }
            if (!state_) {
                result_ = std::unexpected(AsyncError{
                    AsyncErrorCode::Closed, "semaphore is not initialized or closed"});
                return false;
            }
            if (permits_ == 0 || permits_ > state_->max_count) {
                result_ = std::unexpected(AsyncError{
                    AsyncErrorCode::InvalidPermits, "requested permits out of valid range"});
                return false;
            }
            if (state_->closed) {
                result_ = std::unexpected(AsyncError{
                    AsyncErrorCode::Closed, "semaphore is closed"});
                return false;
            }
            if (state_->waiters.empty() && state_->available >= permits_) {
                state_->available -= permits_;
                acquired_unconsumed_ = true;
                result_ = {};
                return false;
            }
            if (state_->waiters.size() >= state_->max_waiters) {
                result_ = std::unexpected(AsyncError{
                    AsyncErrorCode::WaitQueueFull, "semaphore wait queue is full"});
                return false;
            }

            auto node = std::make_shared<detail::WaitNode>();
            node->permits = permits_;
            node->handle = handle;
            node->state = detail::WaitState::Queued;
            node->it = state_->waiters.insert(state_->waiters.end(), node);
            node_ = std::move(node);
            return true;
        }

        [[nodiscard]] Result<void> await_resume() noexcept {
            acquired_unconsumed_ = false;
            if (node_) {
                auto node = std::move(node_);
                return std::move(node->result);
            }
            return std::move(result_);
        }

    private:
        friend class AsyncSemaphore;
        friend class AcquireGuardAwaiter;

        AcquireAwaiter(std::shared_ptr<detail::SemaphoreState> state, std::size_t permits) noexcept
            : state_(std::move(state)), permits_(permits) {}

        [[nodiscard]] std::shared_ptr<detail::SemaphoreState> shared_state() const noexcept {
            return state_;
        }

        [[nodiscard]] std::size_t permits() const noexcept {
            return permits_;
        }

        std::shared_ptr<detail::SemaphoreState> state_{};
        std::size_t permits_ = 0;
        bool acquired_unconsumed_ = false;
        Result<void> result_{};
        std::shared_ptr<detail::WaitNode> node_{};
    };

    class AcquireGuardAwaiter {
    public:
        AcquireGuardAwaiter(const AcquireGuardAwaiter&) = delete;
        AcquireGuardAwaiter& operator=(const AcquireGuardAwaiter&) = delete;
        AcquireGuardAwaiter(AcquireGuardAwaiter&&) noexcept = default;
        AcquireGuardAwaiter& operator=(AcquireGuardAwaiter&&) = delete;
        ~AcquireGuardAwaiter() = default;

        [[nodiscard]] bool await_ready() noexcept {
            return inner_.await_ready();
        }

        [[nodiscard]] bool await_suspend(std::coroutine_handle<> handle) {
            return inner_.await_suspend(handle);
        }

        [[nodiscard]] Result<AsyncSemaphoreGuard> await_resume() noexcept {
            auto state = inner_.shared_state();
            const auto permits = inner_.permits();
            auto res = inner_.await_resume();
            if (!res) {
                return std::unexpected(std::move(res).error());
            }
            return AsyncSemaphoreGuard(std::move(state), permits);
        }

    private:
        friend class AsyncSemaphore;

        explicit AcquireGuardAwaiter(AcquireAwaiter inner) noexcept
            : inner_(std::move(inner)) {}

        AcquireAwaiter inner_;
    };

    AsyncSemaphore() noexcept = default;

    AsyncSemaphore(const AsyncSemaphore&) = delete;
    AsyncSemaphore& operator=(const AsyncSemaphore&) = delete;
    AsyncSemaphore(AsyncSemaphore&&) noexcept = default;
    AsyncSemaphore& operator=(AsyncSemaphore&&) noexcept = default;
    ~AsyncSemaphore() = default;

    [[nodiscard]] static Result<AsyncSemaphore> create(
        std::size_t initial_count,
        std::size_t max_count,
        std::size_t max_waiters = kDefaultMaxWaiters) {
        return create(SemaphoreConfig{
            .initial_count = initial_count,
            .max_count = max_count,
            .max_waiters = max_waiters,
        });
    }

    [[nodiscard]] static Result<AsyncSemaphore> create(SemaphoreConfig config) {
        if (config.max_count == 0) {
            return std::unexpected(AsyncError{
                AsyncErrorCode::InvalidCapacity, "semaphore max_count must be greater than zero"});
        }
        if (config.initial_count > config.max_count) {
            return std::unexpected(AsyncError{
                AsyncErrorCode::CountOverflow, "initial_count cannot exceed max_count"});
        }
        auto state = std::make_shared<detail::SemaphoreState>(
            config.initial_count, config.max_count, config.max_waiters);
        return AsyncSemaphore(std::move(state));
    }

    [[nodiscard]] AcquireAwaiter acquire(std::size_t permits = 1) const noexcept {
        return AcquireAwaiter(state_, permits);
    }

    [[nodiscard]] AcquireGuardAwaiter acquire_guard(std::size_t permits = 1) const noexcept {
        return AcquireGuardAwaiter(AcquireAwaiter(state_, permits));
    }

    [[nodiscard]] Result<bool> try_acquire(std::size_t permits = 1) {
        auto state = state_;
        if (!state || state->closed) {
            return std::unexpected(AsyncError{
                AsyncErrorCode::Closed, "semaphore is closed"});
        }
        if (permits == 0 || permits > state->max_count) {
            return std::unexpected(AsyncError{
                AsyncErrorCode::InvalidPermits, "requested permits out of valid range"});
        }
        if (!state->waiters.empty() || state->available < permits) {
            return false;
        }
        state->available -= permits;
        return true;
    }

    [[nodiscard]] Result<std::optional<AsyncSemaphoreGuard>> try_acquire_guard(
        std::size_t permits = 1) {
        auto state = state_;
        auto res = try_acquire(permits);
        if (!res) {
            return std::unexpected(std::move(res).error());
        }
        if (!*res) {
            return std::optional<AsyncSemaphoreGuard>{std::nullopt};
        }
        return std::optional<AsyncSemaphoreGuard>{AsyncSemaphoreGuard(std::move(state), permits)};
    }

    Result<void> release(std::size_t permits = 1) {
        auto state = state_;
        if (!state) {
            return std::unexpected(AsyncError{
                AsyncErrorCode::Closed, "semaphore is not initialized"});
        }
        return state->release_internal(permits);
    }

    void close() {
        auto state = state_;
        if (state) {
            state->close_internal();
        }
    }

    [[nodiscard]] std::size_t available() const noexcept {
        return state_ ? state_->available : 0;
    }

    [[nodiscard]] std::size_t max_count() const noexcept {
        return state_ ? state_->max_count : 0;
    }

    [[nodiscard]] std::size_t max_waiters() const noexcept {
        return state_ ? state_->max_waiters : 0;
    }

    [[nodiscard]] std::size_t pending_waiters() const noexcept {
        return state_ ? state_->waiters.size() : 0;
    }

    [[nodiscard]] bool is_closed() const noexcept {
        return !state_ || state_->closed;
    }

    [[nodiscard]] explicit operator bool() const noexcept {
        return !is_closed();
    }

private:
    explicit AsyncSemaphore(std::shared_ptr<detail::SemaphoreState> state) noexcept
        : state_(std::move(state)) {}

    std::shared_ptr<detail::SemaphoreState> state_{};
};

}  // namespace cx::async
