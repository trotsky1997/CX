#include "../support/cx/async/select_channels.hpp"
#include "../support/cx/async/task.hpp"

#include <cassert>
#include <memory>
#include <stop_token>
#include <utility>

namespace {
using namespace cx::async;

Task<SelectChannelsAwaiter<int>::result_type> select_int(
    AsyncChannel<int>& first, AsyncChannel<int>& second, std::stop_token token = {}) {
    co_return co_await select_channels(first, second, token);
}

void competing_ready_inputs() {
    AsyncChannel<int> first(2), second(2);
    const auto a = first.try_send(11);
    const auto b = second.try_send(22);
    assert(a && b);
    auto task = select_int(first, second);
    task.start();
    assert(task.done());
    const auto& result = task.result();
    assert(result && result->index == 0 && result->value == 11);
    auto remaining = second.try_receive();
    assert(remaining && *remaining == 22);
    assert(first.empty());
}

void pending_competition() {
    AsyncChannel<int> first(1), second(1);
    auto task = select_int(first, second);
    task.start();
    assert(!task.done());
    assert(first.receive_waiter_count() == 1);
    assert(second.receive_waiter_count() == 1);
    const auto sent = second.try_send(42);
    assert(sent && task.done());
    const auto& result = task.result();
    assert(result && result->index == 1 && result->value == 42);
    assert(first.receive_waiter_count() == 0);
    assert(second.receive_waiter_count() == 0);
    const auto later = first.try_send(17);
    assert(later);
    auto remaining = first.try_receive();
    assert(remaining && *remaining == 17);
}

void cancellation() {
    AsyncChannel<int> first(1), second(1);
    std::stop_source source;
    auto task = select_int(first, second, source.get_token());
    task.start();
    assert(!task.done());
    source.request_stop();
    assert(task.done());
    const auto& result = task.result();
    assert(!result && result.error().kind == SelectChannelError::Kind::cancelled);
    assert(first.receive_waiter_count() == 0);
    assert(second.receive_waiter_count() == 0);
    const auto a = first.try_send(1);
    const auto b = second.try_send(2);
    assert(a && b);
    auto x = first.try_receive();
    auto y = second.try_receive();
    assert(x && *x == 1 && y && *y == 2);
}

void precancelled_preserves_ready_values() {
    AsyncChannel<int> first(1), second(1);
    const auto sent = first.try_send(7);
    assert(sent);
    std::stop_source source;
    source.request_stop();
    auto task = select_int(first, second, source.get_token());
    task.start();
    const auto& result = task.result();
    assert(!result && result.error().kind == SelectChannelError::Kind::cancelled);
    auto remaining = first.try_receive();
    assert(remaining && *remaining == 7);
}

void abandoned_task_unlinks_waiters() {
    AsyncChannel<int> first(1), second(1);
    {
        auto task = select_int(first, second);
        task.start();
        assert(!task.done());
    }
    assert(first.receive_waiter_count() == 0);
    assert(second.receive_waiter_count() == 0);
    const auto sent = second.try_send(9);
    assert(sent);
    auto remaining = second.try_receive();
    assert(remaining && *remaining == 9);
}

void closed_channel() {
    AsyncChannel<int> first(1), second(1);
    auto task = select_int(first, second);
    task.start();
    second.close();
    assert(task.done());
    const auto& result = task.result();
    assert(!result && result.error().kind == SelectChannelError::Kind::channel);
    assert(result.error().index == 1);
    assert(result.error().channel_error == ChannelErrorCode::Closed);
    assert(first.receive_waiter_count() == 0);
}

void waiter_limit() {
    AsyncChannel<int> first(1), second(1, 1, 0);
    auto task = select_int(first, second);
    task.start();
    assert(task.done());
    const auto& result = task.result();
    assert(!result && result.error().index == 1);
    assert(result.error().channel_error == ChannelErrorCode::WaiterLimitExceeded);
    assert(first.receive_waiter_count() == 0);
}

Task<SelectChannelsAwaiter<std::unique_ptr<int>>::result_type> select_pointer(
    AsyncChannel<std::unique_ptr<int>>& first,
    AsyncChannel<std::unique_ptr<int>>& second) {
    co_return co_await select_channels(first, second);
}

void move_only_value() {
    AsyncChannel<std::unique_ptr<int>> first(1), second(1);
    auto task = select_pointer(first, second);
    task.start();
    const auto sent = first.try_send(std::make_unique<int>(31));
    assert(sent && task.done());
    auto result = std::move(task).result();
    assert(result && result->index == 0 && *result->value == 31);
    assert(second.receive_waiter_count() == 0);
}

void same_channel() {
    AsyncChannel<int> channel(1);
    auto task = select_int(channel, channel);
    task.start();
    assert(channel.receive_waiter_count() == 2);
    const auto sent = channel.try_send(5);
    assert(sent && task.done());
    assert(task.result() && task.result()->index == 0);
    assert(channel.receive_waiter_count() == 0);
}
} // namespace

int main() {
    competing_ready_inputs();
    pending_competition();
    cancellation();
    precancelled_preserves_ready_values();
    abandoned_task_unlinks_waiters();
    closed_channel();
    waiter_limit();
    move_only_value();
    same_channel();
}
