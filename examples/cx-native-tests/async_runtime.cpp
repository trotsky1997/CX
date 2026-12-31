// SPDX-License-Identifier: Apache-2.0
#include <cx/async/channel.hpp>
#include <cx/async/task.hpp>
#include <cx/test/runner_main.hpp>
#include <cx/test/unit.hpp>

#include <atomic>
#include <chrono>
#include <iostream>
#include <memory>
#include <optional>
#include <stdexcept>
#include <stop_token>
#include <string>
#include <thread>
#include <utility>
#include <vector>

namespace {

cx::async::Task<void> set_flag_task(bool& ran) {
    ran = true;
    co_return;
}

cx::async::Task<int> produce_int_task(int value) {
    co_return value;
}

cx::async::Task<std::unique_ptr<int>> produce_ptr_task(int value) {
    co_return std::make_unique<int>(value);
}

cx::async::Task<int> failing_int_task(std::string message) {
    throw std::runtime_error(std::move(message));
    co_return 0;
}

cx::async::Task<void> coordinator_task(
    int& out_sum,
    bool& out_borrowed_done,
    std::string& out_error_message) {
    const int owned = co_await produce_int_task(19);

    auto borrowed = produce_ptr_task(23);
    auto& borrowed_ptr = co_await borrowed;
    out_borrowed_done = borrowed.valid() && borrowed.done();
    out_sum = owned + *borrowed_ptr;

    try {
        (void)co_await failing_int_task("task failed");
    } catch (const std::runtime_error& ex) {
        out_error_message = ex.what();
    }
    co_return;
}

cx::async::Task<void> misuse_await_task(
    bool& out_caught_empty_rvalue,
    bool& out_caught_empty_lvalue,
    bool& out_caught_completed) {
    auto src = produce_int_task(7);
    auto moved = std::move(src);

    try {
        (void)co_await std::move(src);
    } catch (const std::logic_error&) {
        out_caught_empty_rvalue = true;
    }

    try {
        (void)co_await src;
    } catch (const std::logic_error&) {
        out_caught_empty_lvalue = true;
    }

    moved.start();
    try {
        (void)co_await moved;
    } catch (const std::logic_error&) {
        out_caught_completed = true;
    }
    co_return;
}

CX_TEST("async_runtime", "channel_zero_capacity_and_fifo_bounds") {
    auto zero = cx::async::make_channel<int>(0);
    CX_REQUIRE(!zero);
    CX_CHECK(zero.error() == cx::async::ChannelError::zero_capacity);

    auto ch = cx::async::make_channel<int>(2);
    CX_REQUIRE(ch);

    int first = 10;
    int second = 20;
    int third = 30;

    CX_CHECK(ch->sender.try_send(first).has_value());
    CX_CHECK(ch->sender.try_send(second).has_value());

    auto full_res = ch->sender.try_send(third);
    CX_REQUIRE(!full_res);
    CX_CHECK(full_res.error() == cx::async::ChannelError::full);

    auto r1 = ch->receiver.try_receive();
    CX_REQUIRE(r1);
    CX_REQUIRE(r1->has_value());
    CX_CHECK(**r1 == 10);

    auto r2 = ch->receiver.try_receive();
    CX_REQUIRE(r2);
    CX_REQUIRE(r2->has_value());
    CX_CHECK(**r2 == 20);

    auto empty_res = ch->receiver.try_receive();
    CX_REQUIRE(!empty_res);
    CX_CHECK(empty_res.error() == cx::async::ChannelError::empty);

    CX_CHECK(ch->sender.try_send(third).has_value());
    ch->sender.close();

    auto r3 = ch->receiver.try_receive();
    CX_REQUIRE(r3);
    CX_REQUIRE(r3->has_value());
    CX_CHECK(**r3 == 30);

    auto eof = ch->receiver.try_receive();
    CX_REQUIRE(eof);
    CX_CHECK(!eof->has_value());
    std::cout<<"fifo:"<<**r1<<","<<**r2<<","<<**r3
             <<";full:"<<(!full_res)<<";eof:"<<(!eof->has_value())<<";";
}

CX_TEST("async_runtime", "channel_clone_and_close_ownership") {
    auto ch = cx::async::make_channel<std::unique_ptr<int>>(4);
    CX_REQUIRE(ch);

    auto s2 = ch->sender.clone();
    auto r2 = ch->receiver.clone();

    auto p1 = std::make_unique<int>(101);
    auto p2 = std::make_unique<int>(202);
    CX_CHECK(ch->sender.try_send(p1).has_value());
    CX_CHECK(s2.try_send(p2).has_value());
    CX_CHECK(p1 == nullptr);
    CX_CHECK(p2 == nullptr);

    ch->sender.close();

    auto d1 = ch->receiver.try_receive();
    CX_REQUIRE(d1);
    CX_REQUIRE(d1->has_value());
    CX_CHECK(***d1 == 101);

    auto d2 = r2.try_receive();
    CX_REQUIRE(d2);
    CX_REQUIRE(d2->has_value());
    CX_CHECK(***d2 == 202);

    // One sender clone remains open, so receiver sees empty rather than EOF.
    auto still_open = r2.try_receive();
    CX_REQUIRE(!still_open);
    CX_CHECK(still_open.error() == cx::async::ChannelError::empty);

    s2.close();
    auto eof = r2.try_receive();
    CX_REQUIRE(eof);
    CX_CHECK(!eof->has_value());

    // Closing one receiver keeps channel writable while a receiver clone lives.
    auto ch2 = cx::async::make_channel<int>(2);
    CX_REQUIRE(ch2);
    auto r_clone = ch2->receiver.clone();
    ch2->receiver.close();

    int item = 7;
    CX_CHECK(ch2->sender.try_send(item).has_value());

    auto closed_rx = ch2->receiver.try_receive();
    CX_REQUIRE(!closed_rx);
    CX_CHECK(closed_rx.error() == cx::async::ChannelError::closed);

    r_clone.close();
    int rejected = 8;
    auto closed_try_tx = ch2->sender.try_send(rejected);
    CX_REQUIRE(!closed_try_tx);
    CX_CHECK(closed_try_tx.error() == cx::async::ChannelError::closed);

    auto closed_blocking_tx = ch2->sender.send(rejected);
    CX_REQUIRE(!closed_blocking_tx);
    CX_CHECK(closed_blocking_tx.error() == cx::async::ChannelError::closed);
    std::cout<<"owned:"<<***d1<<","<<***d2<<";moved:"<<(p1==nullptr && p2==nullptr)
             <<";closed:"<<(!closed_blocking_tx)<<";";
}

CX_TEST("async_runtime", "channel_stop_token_cancellation") {
    auto ch = cx::async::make_channel<int>(1);
    CX_REQUIRE(ch);

    // Pre-cancelled stop token fails immediately without blocking.
    std::stop_source pre_stop;
    pre_stop.request_stop();

    int immediate = 5;
    auto pre_send = ch->sender.send(immediate, pre_stop.get_token());
    CX_REQUIRE(!pre_send);
    CX_CHECK(pre_send.error() == cx::async::ChannelError::cancelled);

    auto pre_recv = ch->receiver.receive(pre_stop.get_token());
    CX_CHECK(!pre_recv.has_value());

    // Blocking receive wakes and returns nullopt on stop request.
    std::stop_source rx_stop;
    std::atomic<bool> rx_entered{false};
    std::optional<int> rx_out{999};
    {
        auto rx = ch->receiver.clone();
        std::jthread consumer([&, r = std::move(rx)](std::stop_token) mutable {
            rx_entered.store(true);
            rx_out = r.receive(rx_stop.get_token());
        });
        while (!rx_entered.load()) {
            std::this_thread::yield();
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
        rx_stop.request_stop();
    }
    CX_CHECK(!rx_out.has_value());

    // Fill channel to capacity=1, then cancel a blocking sender.
    int filler = 1;
    CX_REQUIRE(ch->sender.try_send(filler).has_value());

    std::stop_source tx_stop;
    std::atomic<bool> tx_entered{false};
    std::optional<cx::async::ChannelError> tx_err;
    {
        auto tx = ch->sender.clone();
        std::jthread producer([&, s = std::move(tx)](std::stop_token) mutable {
            int blocked_val = 2;
            tx_entered.store(true);
            auto res = s.send(blocked_val, tx_stop.get_token());
            if (!res) {
                tx_err = res.error();
            }
        });
        while (!tx_entered.load()) {
            std::this_thread::yield();
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
        tx_stop.request_stop();
    }
    CX_REQUIRE(tx_err.has_value());
    CX_CHECK(*tx_err == cx::async::ChannelError::cancelled);

    auto drained = ch->receiver.try_receive();
    CX_REQUIRE(drained);
    CX_REQUIRE(drained->has_value());
    CX_CHECK(**drained == 1);
    std::cout<<"rx-cancel:"<<(rx_entered && !rx_out)<<";tx-cancel:"
             <<(tx_entered && tx_err==cx::async::ChannelError::cancelled)
             <<";preserved:"<<**drained<<";";
}

CX_TEST("async_runtime", "jthread_group_stop_ownership") {
    auto ch = cx::async::make_channel<int>(4);
    CX_REQUIRE(ch);

    std::stop_source group_stop;
    std::atomic<int> consumed_sum{0};
    std::atomic<int> consumed_count{0};

    std::vector<std::jthread> consumers;
    consumers.reserve(2);
    for (int i = 0; i < 2; ++i) {
        auto rx = ch->receiver.clone();
        consumers.emplace_back([&, r = std::move(rx)](std::stop_token) mutable {
            while (auto item = r.receive(group_stop.get_token())) {
                consumed_sum.fetch_add(*item);
                consumed_count.fetch_add(1);
            }
        });
    }

    std::vector<std::jthread> producers;
    producers.reserve(2);
    for (int p = 0; p < 2; ++p) {
        auto tx = ch->sender.clone();
        const int base = p * 10 + 1;
        producers.emplace_back([&, base, s = std::move(tx)](std::stop_token) mutable {
            for (int offset = 0; offset < 10; ++offset) {
                int v = base + offset;
                if (!s.send(v, group_stop.get_token())) {
                    break;
                }
            }
        });
    }

    // Release parent endpoints so channel closes when worker producers finish.
    ch->sender.close();
    ch->receiver.close();

    producers.clear();
    consumers.clear();

    CX_CHECK(consumed_count.load() == 20);
    CX_CHECK(consumed_sum.load() == 210);

    // Scoped jthread stop ownership cancels blocked receive and drops last receiver.
    auto ch2 = cx::async::make_channel<int>(2);
    CX_REQUIRE(ch2);
    std::atomic<bool> worker_entered{false};
    std::optional<int> worker_result{42};
    {
        auto worker_rx = std::move(ch2->receiver);
        std::jthread worker([&, r = std::move(worker_rx)](std::stop_token st) mutable {
            worker_entered.store(true);
            worker_result = r.receive(st);
        });
        while (!worker_entered.load()) {
            std::this_thread::yield();
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    CX_CHECK(!worker_result.has_value());

    int after_stop = 99;
    auto send_after_drop = ch2->sender.try_send(after_stop);
    CX_REQUIRE(!send_after_drop);
    CX_CHECK(send_after_drop.error() == cx::async::ChannelError::closed);
    std::cout<<"consumed:"<<consumed_count.load()<<";sum:"<<consumed_sum.load()
             <<";worker-stopped:"<<(!worker_result)<<";closed:"<<(!send_after_drop)<<";";
}

CX_TEST("async_runtime", "task_coroutine_lifecycle_and_errors") {
    bool ran = false;
    auto flag_task = set_flag_task(ran);
    CX_CHECK(flag_task.valid());
    CX_CHECK(static_cast<bool>(flag_task));
    CX_CHECK(!flag_task.done());
    CX_CHECK(!ran);

    flag_task.start();
    CX_CHECK(flag_task.done());
    CX_CHECK(ran);

    bool double_start_threw = false;
    try {
        flag_task.start();
    } catch (const std::logic_error&) {
        double_start_threw = true;
    }
    CX_CHECK(double_start_threw);

    int sum = 0;
    bool borrowed_done = false;
    std::string caught_message;
    auto coord = coordinator_task(sum, borrowed_done, caught_message);
    coord.start();
    CX_CHECK(coord.done());
    CX_CHECK(borrowed_done);
    CX_CHECK(sum == 42);
    CX_CHECK(caught_message == "task failed");

    // Moved-from empty task rejects start().
    bool empty_ran = false;
    auto empty_task = set_flag_task(empty_ran);
    auto moved_task = std::move(empty_task);
    CX_CHECK(!empty_task.valid());
    CX_CHECK(!static_cast<bool>(empty_task));
    CX_CHECK(!empty_task.done());

    bool empty_start_threw = false;
    try {
        empty_task.start();
    } catch (const std::logic_error&) {
        empty_start_threw = true;
    }
    CX_CHECK(empty_start_threw);

    moved_task.start();
    CX_CHECK(moved_task.done());
    CX_CHECK(empty_ran);

    // Awaiting empty (rvalue/lvalue) or completed tasks throws std::logic_error.
    bool caught_empty_rvalue = false;
    bool caught_empty_lvalue = false;
    bool caught_completed = false;
    auto misuse = misuse_await_task(
        caught_empty_rvalue, caught_empty_lvalue, caught_completed);
    misuse.start();
    CX_CHECK(misuse.done());
    CX_CHECK(caught_empty_rvalue);
    CX_CHECK(caught_empty_lvalue);
    CX_CHECK(caught_completed);
    std::cout<<"task-value:"<<sum<<";borrowed-complete:"<<borrowed_done
             <<";error:"<<caught_message<<";misuse:"
             <<caught_empty_rvalue<<caught_empty_lvalue<<caught_completed<<";";
}

} // namespace

int main(int argc, char** argv) {
    return cx::test::run_main(cx::test::registry(), argc, argv, std::cout, std::cerr);
}
