// SPDX-License-Identifier: Apache-2.0


#include <cassert>
#include <chrono>
#include <memory>
#include <stop_token>
#include <thread>
#include <utility>

#include <atomic>
#include <latch>
#include <iostream>
#ifdef CX_CORE_MODULE_SIDE
import cx.async;
#else
#include <cx/async.hpp>
#endif

namespace {
using namespace std::chrono_literals;
using Clock = std::chrono::steady_clock;
using cx::async::ChannelError;
using Value = std::unique_ptr<int>;

void test_deadlines_and_ownership() {
    auto created = cx::async::make_channel<Value>(1);
    assert(created);
    auto& [sender, receiver] = *created;
    auto first = std::make_unique<int>(10);
    auto second = std::make_unique<int>(20);
    auto sent = sender.send_until(first, Clock::now() + 1s);
    assert(sent && !first);
    auto full = sender.try_send(second);
    assert(!full && full.error() == ChannelError::full && second && *second == 20);
    auto timeout = sender.send_for(second, 5ms);
    assert(!timeout && timeout.error() == ChannelError::timed_out && second && *second == 20);
    auto received = receiver.receive_until(Clock::now() + 1s);
    assert(received && *received && ***received == 10);
    auto empty = receiver.receive_for(5ms);
    assert(!empty && empty.error() == ChannelError::timed_out);
    auto sent_again = sender.send_for(second, 1s);
    assert(sent_again && !second);
    sender.close();
    auto drained = receiver.receive_for(1s);
    assert(drained && *drained && ***drained == 20);
    auto end = receiver.receive_until(Clock::now());
    assert(end && !*end);
}

void test_cancel_and_closed() {
    auto created = cx::async::make_channel<Value>(1);
    assert(created);
    auto& [sender, receiver] = *created;
    auto value = std::make_unique<int>(42);
    auto initial = std::make_unique<int>(1);
    auto sent = sender.try_send(initial);
    assert(sent);
    std::stop_source stop;
    stop.request_stop();
    auto cancelled = sender.send_for(value, 1s, stop.get_token());
    assert(!cancelled && cancelled.error() == ChannelError::cancelled && value && *value == 42);
    auto cancelled_receive = receiver.receive_for(1s, stop.get_token());
    assert(!cancelled_receive && cancelled_receive.error() == ChannelError::cancelled);
    auto preserved = receiver.try_receive();
    assert(preserved && *preserved && ***preserved == 1);
    receiver.close();
    auto closed = sender.send_until(value, Clock::now() + 1s);
    assert(!closed && closed.error() == ChannelError::closed && value && *value == 42);
    auto closed_receive = receiver.receive_for(1s);
    assert(!closed_receive && closed_receive.error() == ChannelError::closed);
}

void test_endpoint_lifetimes() {
    auto created = cx::async::make_channel<int>(1);
    assert(created);
    auto& [sender, receiver] = *created;
    auto sender_clone = sender.clone();
    auto receiver_clone = receiver.clone();
    auto moved_sender = std::move(sender);
    auto moved_receiver = std::move(receiver);
    auto dead_sender = sender.clone();
    auto dead_receiver = receiver.clone();
    sender.close();
    receiver.close();
    dead_sender.close();
    dead_receiver.close();
    int value = 7;
    auto bad_send = dead_sender.send_for(value, 1ms);
    auto bad_receive = dead_receiver.try_receive();
    assert(!bad_send && bad_send.error() == ChannelError::closed);
    assert(!bad_receive && bad_receive.error() == ChannelError::closed);
    moved_sender.close();
    auto sent = sender_clone.send_for(value, 1s);
    assert(sent);
    moved_receiver.close();
    auto received = receiver_clone.receive_for(1s);
    assert(received && *received && **received == 7);
    auto closed_sender_clone = moved_sender.clone();
    auto closed_receiver_clone = moved_receiver.clone();
    auto still_closed = closed_sender_clone.try_send(value);
    auto still_closed_receive = closed_receiver_clone.receive();
    assert(!still_closed && still_closed.error() == ChannelError::closed);
    assert(!still_closed_receive);
    sender_clone.close();
    auto end = receiver_clone.receive_for(1s);
    assert(end && !*end);
    receiver_clone.close();
}

void test_waiters() {
    auto created = cx::async::make_channel<int>(1);
    assert(created);
    auto& [sender, receiver] = *created;
    int first = 1;
    auto initial = sender.try_send(first);
    assert(initial);
    bool sent = false;
    std::jthread worker([&] {
        int second = 2;
        auto result = sender.send_for(second, 5s);
        sent = result.has_value();
    });
    auto one = receiver.receive_for(5s);
    assert(one && *one && **one == 1);
    auto two = receiver.receive_until(Clock::now() + 5s);
    assert(two && *two && **two == 2);
    worker.join();
    assert(sent);

    std::stop_source stop;
    bool cancelled = false;
    std::jthread waiting([&] {
        auto result = receiver.receive_for(5s, stop.get_token());
        cancelled = !result && result.error() == ChannelError::cancelled;
    });
    stop.request_stop();
    waiting.join();
    assert(cancelled);
}
struct CountDelete {
    std::atomic<int>* destroyed;
    void operator()(int* p) const noexcept { ++*destroyed; delete p; }
};
void test_real_move_only_close_and_cancel_trace() {
    using Tracked=std::unique_ptr<int,CountDelete>;
    std::atomic<int> queued_destroyed{}, retained_destroyed{};
    auto created=cx::async::make_channel<Tracked>(1);
    assert(created);
    auto& [sender,receiver]=*created;
    Tracked queued(new int(10),CountDelete{&queued_destroyed});
    Tracked retained(new int(20),CountDelete{&retained_destroyed});
    assert(sender.send_for(queued,0ns) && !queued); // predicate ready even at deadline
    auto exact_timeout=sender.send_until(retained,Clock::now());
    assert(!exact_timeout && exact_timeout.error()==ChannelError::timed_out);
    assert(retained && *retained==20 && retained_destroyed==0 && queued_destroyed==0);
    auto worker_sender=sender.clone();
    std::latch entered(1);
    unsigned calls=0;
    bool closed=false;
    std::jthread worker([&] {
        ++calls; entered.count_down();
        auto result=worker_sender.send_for(retained,5s);
        closed=!result && result.error()==ChannelError::closed;
    });
    entered.wait();
    receiver.close();
    worker.join();
    assert(closed && calls==1);
    assert(queued_destroyed==1 && retained_destroyed==0);
    assert(retained && *retained==20);

    auto second=cx::async::make_channel<Tracked>(1);
    assert(second);
    auto& [s2,r2]=*second;
    assert(s2.send_for(retained,0ns) && !retained);
    std::stop_source stop; stop.request_stop();
    auto canceled=r2.receive_for(1s,stop.get_token());
    assert(!canceled && canceled.error()==ChannelError::cancelled && retained_destroyed==0);
    auto owned=r2.receive_until(Clock::now());
    assert(owned && *owned && ***owned==20);
    s2.close(); auto eof=r2.receive_for(0ns);
    assert(eof && !*eof);
    owned->reset();
    assert(retained_destroyed==1);
    std::cout << "TRACE channel real worker calls=" << calls
              << " queued_destroyed=" << queued_destroyed.load()
              << " retained_destroyed=" << retained_destroyed.load()
              << " cancelled preserved=20 EOF=1\n";
}

} // namespace

int main() {
    test_deadlines_and_ownership();
    test_cancel_and_closed();
    test_endpoint_lifetimes();
    test_waiters();
    test_real_move_only_close_and_cancel_trace();
}
