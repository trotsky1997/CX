#include <cassert>
#include <expected>
#include <optional>
#include <stop_token>
#include <type_traits>
#include <utility>
#include <atomic>
#include <chrono>
#include <coroutine>
#include <iostream>
#include <memory>
#include <string>
#include <string_view>
#include <vector>
#ifdef CX_CORE_MODULE_SIDE
import cx.async;
#else
#include <cx/async.hpp>
#endif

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

void test_public_umbrella_composition() {
  using namespace cx::async;
  using namespace std::chrono_literals;
  // Worker produces a number; the consumer thread owns all async channels.
  auto executor=Executor::create(1,4);
  assert(executor);
  auto scope=WorkScope::create(**executor,2);
  assert(scope);
  std::atomic<int> produced{0};
  auto submitted=(*scope)->submit([&](std::stop_token) { produced.store(42); });
  assert(submitted && *submitted==0);
  auto outcomes=(*scope)->drain();
  assert(outcomes && outcomes->size()==1 && (*outcomes)[0].succeeded());
  assert(produced.load()==42);
  auto endpoints=make_channel<int>(1);
  assert(endpoints);
  auto& [sender,receiver]=*endpoints;
  int incoming=produced.load();
  assert(sender.try_send(incoming));
  auto received=receiver.try_receive();
  assert(received && *received && **received==42);

  EventLoop loop;
  AsyncChannel<std::unique_ptr<int>> left(0),right(0);
  AsyncOnce<int,std::string> once;
  auto producer=once.producer();
  std::shared_ptr<const int> settled;
  int live=0, selected_count=0, once_resumes=0, abandoned_resumes=0;
  struct Frame {
    int& live;
    explicit Frame(int& n):live(n){++live;}
    ~Frame(){--live;}
  };
  auto abandoned_wait = [&]() -> Task<void> {
    Frame frame(live);
    (void)co_await select_channels(left,right);
    ++abandoned_resumes;
  };
  auto abandoned=abandoned_wait();
  abandoned.start();
  assert(live==1 && left.receive_waiter_count()==1 && right.receive_waiter_count()==1);
  abandoned=Task<void>{};
  assert(live==0 && left.receive_waiter_count()==0 && right.receive_waiter_count()==0);

  auto observe = [&]() -> Task<void> {
    Frame frame(live);
    auto result=co_await once.wait();
    assert(result);
    settled=*result;
    ++once_resumes;
  };
  auto selected = [&]() -> Task<void> {
    Frame frame(live);
    auto winner=co_await select_channels(left,right);
    assert(winner && winner->index==1 && winner->value && *winner->value==42);
    ++selected_count;
    assert(left.receive_waiter_count()==0 && right.receive_waiter_count()==0);
    assert(producer.set_value(*winner->value));
  };
  auto consumer=observe();
  auto selector=selected();
  consumer.start(); selector.start();
  assert(live==2 && left.receive_waiter_count()==1 && right.receive_waiter_count()==1);
  unsigned periodic_calls=0;
  auto periodic=run_periodic(loop,1ms,1,[&](PeriodicTick tick)->Task<void>{
    assert(tick.index==0);
    ++periodic_calls;
    auto owner=std::make_unique<int>(**received);
    assert(right.try_send(std::move(owner)) && !owner);
    co_return;
  });
  periodic.start();
  assert(loop.stats().pending_timers==1);
  auto dispatched=loop.run_one();
  assert(dispatched && *dispatched && periodic.done() && periodic.result()->completed==1);
  assert(consumer.done() && selector.done() && settled && *settled==42);
  assert(once_resumes==1 && selected_count==1 && periodic_calls==1 && abandoned_resumes==0);
  assert(live==0 && loop.stats().pending_timers==0 && left.receive_waiter_count()==0 && right.receive_waiter_count()==0);
  std::cout << "TRACE umbrella worker=" << produced.load() << " ordered=" << outcomes->size()
            << " periodic=" << periodic_calls << " selected=" << selected_count
            << " once=" << once_resumes << " abandoned_resumes=" << abandoned_resumes
            << " remaining_frames=" << live << " remaining_timers=" << loop.stats().pending_timers
            << " remaining_waiters=" << left.receive_waiter_count()+right.receive_waiter_count()
            << " value=" << *settled << '\n';
}

} // namespace

int main() {
  test_blocking_channel();
  test_async_channel_and_select();
  test_pending_select_and_cancellation();
  test_public_umbrella_composition();
}
