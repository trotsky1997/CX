#include "cx/async/mutex.hpp"
#include "cx/async/semaphore.hpp"
#include "cx/async/task.hpp"

#include <cassert>
#include <cstddef>
#include <optional>
#include <utility>
#include <vector>

namespace {

using cx::async::AsyncErrorCode;
using cx::async::AsyncMutex;
using cx::async::AsyncSemaphore;
using cx::async::Task;

Task<void> record_lock_order(AsyncMutex& mutex, int id, std::vector<int>& order) {
    auto locked = co_await mutex.lock();
    assert(locked.has_value());
    order.push_back(id);
    assert(mutex.unlock().has_value());
}

Task<void> wait_for_lock(AsyncMutex& mutex, std::vector<int>& order, int id) {
    auto guard_result = co_await mutex.scoped_lock();
    assert(guard_result.has_value());
    auto guard = std::move(*guard_result);
    assert(guard.owns_lock());
    order.push_back(id);
    // The guard releases the mutex when this coroutine frame is destroyed.
}

Task<void> wait_for_permits(AsyncSemaphore& semaphore, std::size_t permits,
                            int id, std::vector<int>& order) {
    auto acquired = co_await semaphore.acquire(permits);
    assert(acquired.has_value());
    order.push_back(id);
    assert(semaphore.release(permits).has_value());
}

Task<void> wait_for_guard(AsyncSemaphore& semaphore, bool& acquired) {
    auto result = co_await semaphore.acquire_guard(1);
    assert(result.has_value());
    auto guard = std::move(*result);
    acquired = guard.owns_permits();
    // Guard destruction returns the permit.
}

Task<void> wait_then_mark(AsyncSemaphore& semaphore, bool& resumed) {
    auto result = co_await semaphore.acquire();
    assert(result.has_value());
    resumed = true;
    assert(semaphore.release().has_value());
}

void test_mutex_fifo_and_guard_moves() {
    AsyncMutex mutex{4};
    std::vector<int> order;

    // Take the initial lock so each task queues before the lock is released.
    auto initial = mutex.try_scoped_lock();
    assert(initial && initial->has_value());
    auto owner = std::move(**initial);

    auto first = record_lock_order(mutex, 1, order);
    auto second = record_lock_order(mutex, 2, order);
    first.start();
    second.start();
    assert(mutex.pending_waiters() == 2);
    assert(order.empty());

    assert(owner.unlock().has_value());
    assert((order == std::vector<int>{1, 2}));
    assert(first.done() && second.done());
    assert(!mutex.is_locked());

    // Move assignment releases the destination's old lock, allowing its queued
    // waiter to run; ownership then transfers from source to destination.
    auto left_result = mutex.try_scoped_lock();
    auto right_result = mutex.try_scoped_lock();
    assert(left_result && left_result->has_value());
    assert(right_result && right_result->has_value());
    auto left = std::move(**left_result);
    auto right = std::move(**right_result);
    bool waiter_ran = false;
    auto waiter = [&]() -> Task<void> {
        auto result = co_await mutex.scoped_lock();
        assert(result.has_value());
        waiter_ran = true;
    }();
    waiter.start();
    assert(mutex.pending_waiters() == 1);

    left = std::move(right);
    assert(waiter_ran);
    assert(left.owns_lock());
    assert(!right.owns_lock());
    assert(mutex.is_locked());
    assert(left.unlock().has_value());
    assert(!mutex.is_locked());
    assert(waiter.done());

    auto empty_guard = AsyncMutex::create();
    assert(empty_guard.has_value());
    AsyncMutexGuard unused;
    auto not_locked = unused.unlock();
    assert(!not_locked && not_locked.error().code == AsyncErrorCode::NotLocked);
}

void test_destroyed_waiter_is_cancelled() {
    auto created = AsyncSemaphore::create(0, 1, 2);
    assert(created.has_value());
    auto semaphore = std::move(*created);
    bool resumed = false;

    {
        auto abandoned = wait_then_mark(semaphore, resumed);
        abandoned.start();
        assert(semaphore.pending_waiters() == 1);
        // Destroying the suspended Task destroys its awaiter and removes its
        // queued wait node, so a later release cannot resume the dead frame.
    }

    assert(semaphore.pending_waiters() == 0);
    assert(semaphore.release().has_value());
    assert(!resumed);
    assert(semaphore.available() == 1);
}

void test_semaphore_transfer_and_errors() {
    auto invalid_capacity = AsyncSemaphore::create(0, 0);
    assert(!invalid_capacity);
    assert(invalid_capacity.error().code == AsyncErrorCode::InvalidCapacity);

    auto excessive_initial = AsyncSemaphore::create(2, 1);
    assert(!excessive_initial);
    assert(excessive_initial.error().code == AsyncErrorCode::CountOverflow);

    auto created = AsyncSemaphore::create(0, 2, 1);
    assert(created.has_value());
    auto semaphore = std::move(*created);
    std::vector<int> order;

    auto first = wait_for_permits(semaphore, 2, 1, order);
    auto second = wait_for_permits(semaphore, 1, 2, order);
    first.start();
    second.start();
    assert(semaphore.pending_waiters() == 1);
    assert(second.done());
    assert(!order.empty() && order.front() == 2);

    // Oversized permit requests and zero permits are rejected by the awaiter.
    auto bad_zero = semaphore.acquire(0);
    assert(bad_zero.await_ready());
    auto zero_result = bad_zero.await_resume();
    assert(!zero_result && zero_result.error().code == AsyncErrorCode::InvalidPermits);
    auto bad_large = semaphore.acquire(3);
    assert(bad_large.await_ready());
    auto large_result = bad_large.await_resume();
    assert(!large_result && large_result.error().code == AsyncErrorCode::InvalidPermits);

    auto bad_release = semaphore.release(0);
    assert(!bad_release && bad_release.error().code == AsyncErrorCode::InvalidPermits);
    auto overflow_release = semaphore.release(3);
    assert(!overflow_release && overflow_release.error().code == AsyncErrorCode::CountOverflow);

    // The queued two-permit request remains at the front until enough permits
    // arrive. The one-permit request is rejected because the waiter queue is full.
    assert(semaphore.pending_waiters() == 1);
    auto third = wait_for_permits(semaphore, 1, 3, order);
    third.start();
    assert(third.done());
    assert(order.back() == 3);

    assert(semaphore.release(1).has_value());
    assert(semaphore.pending_waiters() == 1);
    assert(semaphore.release(1).has_value());
    assert(first.done());
    assert(order.back() == 1);
    assert(semaphore.pending_waiters() == 0);
    assert(semaphore.available() == 0);

    bool guard_acquired = false;
    auto guard_task = wait_for_guard(semaphore, guard_acquired);
    guard_task.start();
    assert(guard_task.done());
    assert(guard_acquired);
    assert(semaphore.available() == 1);

    auto held = semaphore.try_acquire_guard();
    assert(held && held->has_value());
    auto moved_guard = std::move(**held);
    assert(moved_guard.owns_permits());
    assert(moved_guard.permits() == 1);
    auto released = moved_guard.release();
    assert(released.has_value());
    assert(!moved_guard.owns_permits());
    assert(semaphore.available() == 1);
    auto second_release = moved_guard.release();
    assert(!second_release && second_release.error().code == AsyncErrorCode::InvalidPermits);

    semaphore.close();
    assert(semaphore.is_closed());
    auto closed_acquire = semaphore.try_acquire();
    assert(!closed_acquire && closed_acquire.error().code == AsyncErrorCode::Closed);
    auto closed_release = semaphore.release();
    assert(!closed_release && closed_release.error().code == AsyncErrorCode::Closed);
}

}  // namespace

int main() {
    test_mutex_fifo_and_guard_moves();
    test_destroyed_waiter_is_cancelled();
    test_semaphore_transfer_and_errors();
}
