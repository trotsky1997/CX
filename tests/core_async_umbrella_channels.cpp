#include "support/cx/async/channel.hpp"
#include "support/cx/async/async_channel.hpp"
#include "support/cx/async/select_channels.hpp"

#include "support/cx/async/task.hpp"

#include <cassert>
#include <expected>
#include <optional>
#include <stop_token>
#include <type_traits>
#include <utility>

namespace {

using cx::async::AsyncChannel;
using cx::async::AsyncChannelError;
using cx::async::ChannelError;
using cx::async::ChannelErrorCode;
using cx::async::ChannelSelection;
using cx::async::SelectChannelError;
using cx::async::Task;

static_assert(std::is_enum_v<ChannelError>);
static_assert(!std::is_same_v<ChannelError, AsyncChannelError>);
static_assert(std::is_same_v<AsyncChannel<int>::error_type, AsyncChannelError>);
static_assert(std::is_same_v<decltype(SelectChannelError::channel_error), AsyncChannelError>);
static_assert(AsyncChannelError{ChannelErrorCode::Closed} == ChannelErrorCode::Closed);
static_assert(ChannelErrorCode::Empty == AsyncChannelError{ChannelErrorCode::Empty});
static_assert(AsyncChannelError{ChannelErrorCode::Full}.code_string() == "channel_full");
static_assert(AsyncChannelError{ChannelErrorCode::WaiterLimitExceeded}.message() ==
              "async channel waiter limit exceeded");

Task<void> select_one(AsyncChannel<int>& first, AsyncChannel<int>& second,
                      std::optional<std::expected<ChannelSelection<int>, SelectChannelError>>& output,
                      std::stop_token token = {}) {
  output.emplace(co_await cx::async::select_channels(first, second, token));
}

void test_blocking_channel() {
  auto endpoints = cx::async::make_channel<int>(1);
  assert(endpoints.has_value());
  auto& [sender, receiver] = *endpoints;
  int value = 42;
  auto sent = sender.try_send(value);
  assert(sent.has_value());
  int another = 43;
  auto full = sender.try_send(another);
  assert(!full && full.error() == ChannelError::full);
  assert(another == 43);
  (void)receiver;
}

void test_async_channel_and_select() {
  AsyncChannel<int> first(1);
  AsyncChannel<int> second(1);
  auto empty = first.try_receive();
  assert(!empty && empty.error() == ChannelErrorCode::Empty);
  auto sent = second.try_send(17);
  assert(sent.has_value());
  auto full = second.try_send(18);
  assert(!full && full.error() == ChannelErrorCode::Full);

  std::optional<std::expected<ChannelSelection<int>, SelectChannelError>> selected;
  auto task = select_one(first, second, selected);
  task.start();
  assert(selected && selected->has_value());
  assert((*selected)->index == 1 && (*selected)->value == 17);
  assert(second.empty());

  first.close();
  auto closed = first.try_receive();
  assert(!closed && closed.error() == ChannelErrorCode::Closed);
  selected.reset();
  auto closed_task = select_one(first, second, selected);
  closed_task.start();
  assert(selected && !selected->has_value());
  assert(selected->error().kind == SelectChannelError::Kind::channel);
  assert(selected->error().index == 0);
  assert(selected->error().channel_error == ChannelErrorCode::Closed);
}

void test_pending_select_and_cancellation() {
  AsyncChannel<int> first(1);
  AsyncChannel<int> second(1);
  std::optional<std::expected<ChannelSelection<int>, SelectChannelError>> selected;
  {
    auto task = select_one(first, second, selected);
    task.start();
    assert(!selected);
    assert(first.receive_waiter_count() == 1);
    assert(second.receive_waiter_count() == 1);
    auto sent = first.try_send(29);
    assert(sent.has_value());
    assert(selected && selected->has_value());
    assert((*selected)->index == 0 && (*selected)->value == 29);
    assert(first.receive_waiter_count() == 0);
    assert(second.receive_waiter_count() == 0);
  }
  selected.reset();
  std::stop_source stop;
  {
    auto task = select_one(first, second, selected, stop.get_token());
    task.start();
    assert(!selected);
    assert(first.receive_waiter_count() == 1);
    assert(second.receive_waiter_count() == 1);
    stop.request_stop();
    assert(selected && !selected->has_value());
    assert(selected->error().kind == SelectChannelError::Kind::cancelled);
    assert(first.receive_waiter_count() == 0);
    assert(second.receive_waiter_count() == 0);
  }
}

} // namespace

int main() {
  test_blocking_channel();
  test_async_channel_and_select();
  test_pending_select_and_cancellation();
}
