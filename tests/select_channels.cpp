
#include <cassert>
#include <memory>
#include <stop_token>
#include <utility>
#include <coroutine>
#include <expected>
#include <iostream>
#ifdef CX_CORE_MODULE_SIDE
import cx.async;
#else
#include <cx/async.hpp>
#endif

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

void closed_buffered_input_and_completed_selection() {
    AsyncChannel<int> first(1), second(1);
    assert(first.try_send(11) && second.try_send(22));
    first.close();
    assert(first.is_closed() && !first.is_drained());
    std::stop_source stop;
    auto completed = select_int(first, second, stop.get_token());
    completed.start();
    assert(completed.done() && completed.result());
    assert(completed.result()->index == 0 && completed.result()->value == 11);
    assert(first.is_drained());
    // A stop request after selection cannot retract the completed result.
    stop.request_stop();
    assert(completed.result() && completed.result()->value == 11);
    assert(first.receive_waiter_count() == 0 && second.receive_waiter_count() == 0);
    // A closed-and-drained first input is still an indexed ready error;
    // it takes precedence over the second ready value by input order.
    auto failed = select_int(first, second);
    failed.start();
    assert(failed.done() && !failed.result());
    assert(failed.result().error().kind == SelectChannelError::Kind::channel);
    assert(failed.result().error().index == 0);
    assert(failed.result().error().channel_error == ChannelErrorCode::Closed);
    auto remaining = second.try_receive();
    assert(remaining && *remaining == 22);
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
struct CountedDelete {
    unsigned* deleted;
    void operator()(int* p) const noexcept { ++*deleted; delete p; }
};
using Owned = std::unique_ptr<int,CountedDelete>;

void selected_owner_reentry_and_stop_trace() {
    unsigned deleted=0, sender_resumes=0, selected_resumes=0, live=0;
    struct Frame {
        unsigned& live;
        explicit Frame(unsigned& n):live(n){++live;}
        ~Frame(){--live;}
    };
    AsyncChannel<Owned> first(0),second(1);
    auto send_reentrantly=[&]() -> Task<void> {
        Frame frame(live);
        auto sent=co_await first.send(Owned(new int(11),CountedDelete{&deleted}));
        assert(sent);
        ++sender_resumes;
        // first.try_receive resumes this sender inline during the select
        // probe. No second receiver may have been installed.
        assert(second.receive_waiter_count()==0);
        auto other=Owned(new int(22),CountedDelete{&deleted});
        assert(second.try_send(std::move(other)) && !other);
    };
    auto sender=send_reentrantly();
    sender.start();
    assert(first.send_waiter_count()==1 && live==1);
    std::stop_source after_winner;
    auto select_owned=[&]() -> Task<SelectChannelsAwaiter<Owned>::result_type> {
        Frame frame(live);
        auto result=co_await select_channels(first,second,after_winner.get_token());
        ++selected_resumes;
        co_return result;
    };
    auto selector=select_owned();
    selector.start();
    assert(selector.done() && sender.done() && sender_resumes==1 && selected_resumes==1 && live==0);
    auto winner=std::move(selector).result();
    assert(winner && winner->index==0 && *winner->value==11);
    assert(after_winner.request_stop());
    assert(winner->value && *winner->value==11 && deleted==0);
    auto loser=second.try_receive();
    assert(loser && **loser==22);
    winner->value.reset();
    loser->reset();
    assert(deleted==2 && first.send_waiter_count()==0 &&
           first.receive_waiter_count()==0 && second.receive_waiter_count()==0);
    std::cout << "TRACE select reentrant_sender=" << sender_resumes << " selected=" << selected_resumes
              << " winner=11 buffered_loser=22 deletes=" << deleted << " remaining_frames=" << live
              << " remaining_waiters=" << first.receive_waiter_count()+second.receive_waiter_count() << '\n';

    EventLoop loop;
    std::stop_source stop;
    unsigned cancel_resumes=0, abandoned_resumes=0;
    auto pending=[&](unsigned& resumes) -> Task<void> {
        Frame frame(live);
        auto result=co_await select_channels(first,second,stop.get_token());
        assert(!result && result.error().kind==SelectChannelError::Kind::cancelled);
        ++resumes;
    };
    auto active=pending(cancel_resumes);
    auto abandoned=pending(abandoned_resumes);
    active.start(); abandoned.start();
    assert(live==2 && first.receive_waiter_count()==2 && second.receive_waiter_count()==2);
    abandoned=Task<void>{};
    assert(live==1 && first.receive_waiter_count()==1 && second.receive_waiter_count()==1);
    assert(loop.post([&] { assert(stop.request_stop()); }));
    auto step=loop.run_one();
    assert(step && *step && active.done() && cancel_resumes==1 && abandoned_resumes==0);
    assert(live==0 && first.receive_waiter_count()==0 && second.receive_waiter_count()==0);
    auto after=Owned(new int(33),CountedDelete{&deleted});
    assert(second.try_send(std::move(after)) && !after);
    auto preserved=second.try_receive();
    assert(preserved && **preserved==33);
    preserved->reset();
    assert(deleted==3 && loop.stats().pending_ready==0 && loop.stats().pending_timers==0);
    std::cout << "TRACE select cancel active_waiters=2 abandoned_two_waiters=1 cancel_resumes="
              << cancel_resumes << " abandoned_resumes=" << abandoned_resumes
              << " remaining_frames=" << live << " remaining_waiters="
              << first.receive_waiter_count()+second.receive_waiter_count()
              << " preserved=33 deletes=" << deleted << '\n';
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
    closed_buffered_input_and_completed_selection();
    same_channel();
    selected_owner_reentry_and_stop_trace();
}
