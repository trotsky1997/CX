#include "support/cx/async/async_channel.hpp"
#include "support/cx/async/mutex.hpp"
#include "support/cx/async/semaphore.hpp"
#include "support/cx/async/task.hpp"

#include <cassert>
#include <cstddef>
#include <expected>
#include <memory>
#include <optional>

namespace {

using cx::async::AsyncChannel;
using cx::async::AsyncErrorCode;
using cx::async::AsyncMutex;
using cx::async::AsyncSemaphore;
using cx::async::ChannelErrorCode;
using cx::async::Task;

Task<void> receive_one(AsyncChannel<int>& channel, std::optional<int>& output,
                       bool& completed) {
  auto result = co_await channel.receive();
  assert(result.has_value());
  output = *result;
  completed = true;
}

Task<void> send_one(AsyncChannel<int>& channel, int value, bool& completed) {
  auto result = co_await channel.send(value);
  assert(result.has_value());
  completed = true;
}

Task<void> receive_closed(AsyncChannel<int>& channel, bool& closed) {
  auto result = co_await channel.receive();
  closed = !result && result.error() == ChannelErrorCode::Closed;
}

Task<void> send_closed(AsyncChannel<int>& channel, bool& closed) {
  auto result = co_await channel.send(2);
  closed = !result && result.error() == ChannelErrorCode::Closed;
}

Task<void> acquire_one(AsyncSemaphore& semaphore, bool& acquired) {
  auto result = co_await semaphore.acquire();
  acquired = result.has_value();
}

Task<void> lock_one(AsyncMutex& mutex, bool& acquired) {
  auto result = co_await mutex.lock();
  acquired = result.has_value();
}

void test_channel_send_receive_and_full_capacity() {
  AsyncChannel<int> channel(1);
  assert(channel.try_send(10).has_value());
  assert(channel.full());
  auto full = channel.try_send(11);
  assert(!full && full.error() == ChannelErrorCode::Full);

  auto first = channel.try_receive();
  assert(first.has_value() && *first == 10);
  assert(channel.empty());

  bool receive_completed = false;
  std::optional<int> received;
  auto receiver = receive_one(channel, received, receive_completed);
  receiver.start();
  assert(!receive_completed);
  assert(channel.receive_waiter_count() == 1);
  assert(channel.try_send(12).has_value());
  assert(receive_completed && received == 12);
  assert(channel.receive_waiter_count() == 0);

  bool send_completed = false;
  assert(channel.try_send(20).has_value());
  auto sender = send_one(channel, 21, send_completed);
  sender.start();
  assert(!send_completed);
  assert(channel.send_waiter_count() == 1);
  auto buffered = channel.try_receive();
  assert(buffered.has_value() && *buffered == 20);
  assert(send_completed && channel.send_waiter_count() == 0);
  auto promoted = channel.try_receive();
  assert(promoted.has_value() && *promoted == 21);
}

void test_move_only_value_ownership_after_close() {
  AsyncChannel<std::unique_ptr<int>> channel(1);
  auto buffered = std::make_unique<int>(11);
  auto retained = std::make_unique<int>(22);
  const auto* buffered_identity = buffered.get();
  const auto* retained_identity = retained.get();
  assert(channel.try_send(std::move(buffered)));
  assert(!buffered && channel.full());
  auto full = channel.try_send(std::move(retained));
  assert(!full && full.error() == ChannelErrorCode::Full);
  assert(retained.get() == retained_identity);
  channel.close();
  channel.close();
  assert(channel.is_closed() && !channel.is_drained());
  auto closed = channel.try_send(std::move(retained));
  assert(!closed && closed.error() == ChannelErrorCode::Closed);
  assert(retained.get() == retained_identity);
  auto drained = channel.try_receive();
  assert(drained && drained->get() == buffered_identity && **drained == 11);
  assert(channel.is_drained());
  auto empty = channel.try_receive();
  assert(!empty && empty.error() == ChannelErrorCode::Closed);
  assert(*retained == 22 && **drained == 11);
}

void test_close_wakes_waiters_and_errors_after_close() {
  AsyncChannel<int> receive_channel(1);
  bool receive_was_closed = false;
  auto receiver = receive_closed(receive_channel, receive_was_closed);
  receiver.start();
  assert(receive_channel.receive_waiter_count() == 1);
  receive_channel.close();
  assert(receive_was_closed);
  assert(receive_channel.is_closed());
  assert(receive_channel.try_send(1).error() == ChannelErrorCode::Closed);
  assert(receive_channel.try_receive().error() == ChannelErrorCode::Closed);

  AsyncChannel<int> send_channel(1);
  assert(send_channel.try_send(1).has_value());
  bool send_was_closed = false;
  auto sender = send_closed(send_channel, send_was_closed);
  sender.start();
  assert(send_channel.send_waiter_count() == 1);
  send_channel.close();
  assert(send_was_closed);
  assert(send_channel.send_waiter_count() == 0);
  assert(send_channel.try_send(3).error() == ChannelErrorCode::Closed);
  auto buffered = send_channel.try_receive();
  assert(buffered.has_value() && *buffered == 1);
  assert(send_channel.try_receive().error() == ChannelErrorCode::Closed);
}

void test_destroy_suspended_task_then_close_or_destroy_channel() {
  {
    AsyncChannel<int> channel(1);
    {
      bool completed = false;
      auto receiver = receive_closed(channel, completed);
      receiver.start();
      assert(channel.receive_waiter_count() == 1);
    }
    assert(channel.receive_waiter_count() == 0);
    channel.close();
    assert(channel.is_closed());
  }

  {
    AsyncChannel<int> channel(1);
    {
      assert(channel.try_send(1).has_value());
      bool completed = false;
      auto sender = send_closed(channel, completed);
      sender.start();
      assert(channel.send_waiter_count() == 1);
    }
    assert(channel.send_waiter_count() == 0);
    channel.close();
  }

  bool completed = false;
  {
    auto channel = std::make_unique<AsyncChannel<int>>(1);
    auto receiver = receive_closed(*channel, completed);
    receiver.start();
    assert(channel->receive_waiter_count() == 1);
    channel.reset();
    assert(completed);
  }
}

void test_semaphore_and_mutex_public_waiting_behavior() {
  auto created = AsyncSemaphore::create(0, 1, 2);
  assert(created.has_value());
  AsyncSemaphore semaphore = std::move(*created);
  bool acquired = false;
  auto waiter = acquire_one(semaphore, acquired);
  waiter.start();
  assert(!acquired && semaphore.pending_waiters() == 1);
  assert(semaphore.release().has_value());
  assert(acquired && semaphore.pending_waiters() == 0);
  semaphore.close();
  auto after_close = semaphore.try_acquire();
  assert(!after_close && after_close.error().code == AsyncErrorCode::Closed);

  AsyncMutex mutex;
  auto locked = mutex.try_lock();
  assert(locked.has_value() && *locked);
  bool lock_acquired = false;
  auto lock_waiter = lock_one(mutex, lock_acquired);
  lock_waiter.start();
  assert(!lock_acquired && mutex.pending_waiters() == 1);
  assert(mutex.unlock().has_value());
  assert(lock_acquired && mutex.is_locked());
  assert(mutex.unlock().has_value());
  assert(!mutex.is_locked());
  mutex.close();
  assert(mutex.is_closed());
}

}  // namespace

int main() {
  test_channel_send_receive_and_full_capacity();
  test_move_only_value_ownership_after_close();
  test_close_wakes_waiters_and_errors_after_close();
  test_destroy_suspended_task_then_close_or_destroy_channel();
  test_semaphore_and_mutex_public_waiting_behavior();
}
