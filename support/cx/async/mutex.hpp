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

#include "semaphore.hpp"
#endif

namespace cx::async {

class AsyncMutex;

class AsyncMutexGuard {
public:
    AsyncMutexGuard() noexcept = default;

    AsyncMutexGuard(const AsyncMutexGuard&) = delete;
    AsyncMutexGuard& operator=(const AsyncMutexGuard&) = delete;
    AsyncMutexGuard(AsyncMutexGuard&&) noexcept = default;
    AsyncMutexGuard& operator=(AsyncMutexGuard&&) noexcept = default;
    ~AsyncMutexGuard() = default;

    [[nodiscard]] bool owns_lock() const noexcept {
        return guard_.owns_permits();
    }

    [[nodiscard]] explicit operator bool() const noexcept {
        return owns_lock();
    }

    [[nodiscard]] Result<void> unlock() {
        if (!guard_.owns_permits()) {
            return std::unexpected(AsyncError{
                AsyncErrorCode::NotLocked, "mutex guard does not own the lock"});
        }
        auto res = guard_.release();
        if (!res && res.error().code == AsyncErrorCode::CountOverflow) {
            return std::unexpected(AsyncError{
                AsyncErrorCode::NotLocked, "mutex is not locked"});
        }
        return res;
    }

    void disarm() noexcept {
        (void)guard_.disarm();
    }

private:
    friend class AsyncMutex;

    explicit AsyncMutexGuard(AsyncSemaphoreGuard guard) noexcept
        : guard_(std::move(guard)) {}

    AsyncSemaphoreGuard guard_{};
};

/**
 * @brief Bounded single-consumer-thread coroutine mutual exclusion lock.
 *
 * Implemented over a binary AsyncSemaphore(1, 1, max_waiters). Not cross-thread
 * safe; unlock() and close() resume waiters inline on the caller's thread.
 */
class AsyncMutex {
public:
    class ScopedLockAwaiter {
    public:
        ScopedLockAwaiter(const ScopedLockAwaiter&) = delete;
        ScopedLockAwaiter& operator=(const ScopedLockAwaiter&) = delete;
        ScopedLockAwaiter(ScopedLockAwaiter&&) noexcept = default;
        ScopedLockAwaiter& operator=(ScopedLockAwaiter&&) = delete;
        ~ScopedLockAwaiter() = default;

        [[nodiscard]] bool await_ready() noexcept {
            return inner_.await_ready();
        }

        [[nodiscard]] bool await_suspend(std::coroutine_handle<> handle) {
            return inner_.await_suspend(handle);
        }

        [[nodiscard]] Result<AsyncMutexGuard> await_resume() noexcept {
            auto res = inner_.await_resume();
            if (!res) {
                return std::unexpected(std::move(res).error());
            }
            return AsyncMutexGuard(std::move(*res));
        }

    private:
        friend class AsyncMutex;

        explicit ScopedLockAwaiter(AsyncSemaphore::AcquireGuardAwaiter inner) noexcept
            : inner_(std::move(inner)) {}

        AsyncSemaphore::AcquireGuardAwaiter inner_;
    };

    explicit AsyncMutex(std::size_t max_waiters = kDefaultMaxWaiters)
        : sem_(must_create_binary(max_waiters)) {}

    AsyncMutex(const AsyncMutex&) = delete;
    AsyncMutex& operator=(const AsyncMutex&) = delete;
    AsyncMutex(AsyncMutex&&) noexcept = default;
    AsyncMutex& operator=(AsyncMutex&&) noexcept = default;
    ~AsyncMutex() = default;

    [[nodiscard]] static Result<AsyncMutex> create(
        std::size_t max_waiters = kDefaultMaxWaiters) {
        auto sem = AsyncSemaphore::create(1, 1, max_waiters);
        if (!sem) {
            return std::unexpected(std::move(sem).error());
        }
        return AsyncMutex(std::move(*sem));
    }

    [[nodiscard]] AsyncSemaphore::AcquireAwaiter lock() const noexcept {
        return sem_.acquire(1);
    }

    [[nodiscard]] ScopedLockAwaiter scoped_lock() const noexcept {
        return ScopedLockAwaiter(sem_.acquire_guard(1));
    }

    [[nodiscard]] ScopedLockAwaiter lock_guard() const noexcept {
        return scoped_lock();
    }

    [[nodiscard]] Result<bool> try_lock() {
        return sem_.try_acquire(1);
    }

    [[nodiscard]] Result<std::optional<AsyncMutexGuard>> try_scoped_lock() {
        auto res = sem_.try_acquire_guard(1);
        if (!res) {
            return std::unexpected(std::move(res).error());
        }
        if (!*res) {
            return std::optional<AsyncMutexGuard>{std::nullopt};
        }
        return std::optional<AsyncMutexGuard>{AsyncMutexGuard(std::move(**res))};
    }

    [[nodiscard]] Result<std::optional<AsyncMutexGuard>> try_lock_guard() {
        return try_scoped_lock();
    }

    Result<void> unlock() {
        auto res = sem_.release(1);
        if (!res && res.error().code == AsyncErrorCode::CountOverflow) {
            return std::unexpected(AsyncError{
                AsyncErrorCode::NotLocked, "mutex is not locked"});
        }
        return res;
    }

    void close() {
        sem_.close();
    }

    [[nodiscard]] bool is_locked() const noexcept {
        return !is_closed() && sem_.available() == 0;
    }

    [[nodiscard]] bool is_closed() const noexcept {
        return sem_.is_closed();
    }

    [[nodiscard]] std::size_t pending_waiters() const noexcept {
        return sem_.pending_waiters();
    }

    [[nodiscard]] std::size_t max_waiters() const noexcept {
        return sem_.max_waiters();
    }

    [[nodiscard]] explicit operator bool() const noexcept {
        return !is_closed();
    }

private:
    explicit AsyncMutex(AsyncSemaphore sem) noexcept : sem_(std::move(sem)) {}

    [[nodiscard]] static AsyncSemaphore must_create_binary(std::size_t max_waiters) {
        auto sem = AsyncSemaphore::create(1, 1, max_waiters);
        return std::move(*sem);
    }

    AsyncSemaphore sem_{};
};

}  // namespace cx::async
