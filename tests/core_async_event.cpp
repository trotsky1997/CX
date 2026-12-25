// SPDX-License-Identifier: Apache-2.0

#include <cassert>
#include <expected>
#include <vector>
#include <coroutine>
#include <iostream>
#ifdef CX_CORE_MODULE_SIDE
import cx.async;
#else
#include <cx/async.hpp>
#endif

namespace {
using namespace cx::async;

struct Completion {
    int id;
    std::expected<void, EventError> result;
};

Task<void> observe(Event& event, int id, std::vector<Completion>& completions) {
    auto result = co_await event.wait();
    completions.push_back({id, result});
}

void manual_reset_test() {
    EventLoop loop;
    Event event(EventMode::manual_reset);
    std::vector<Completion> completions;
    auto first = observe(event, 1, completions);
    auto second = observe(event, 2, completions);
    first.start();
    second.start();
    assert(event.pending_waiters() == 2);
    assert(completions.empty());
    auto posted = loop.post([&] { event.signal(); });
    assert(posted);
    auto drained = loop.run_until_idle();
    assert(drained && *drained == 1);
    assert(first.done() && second.done());
    first.result();
    second.result();
    assert(completions.size() == 2);
    assert(completions[0].id == 1 && completions[0].result);
    assert(completions[1].id == 2 && completions[1].result);
    assert(event.is_signaled());

    auto late = observe(event, 3, completions);
    late.start();
    assert(late.done());
    late.result();
    assert(completions.size() == 3 && completions.back().result);
    event.reset();
    auto pending = observe(event, 4, completions);
    pending.start();
    assert(!pending.done() && event.pending_waiters() == 1);
    event.close();
    assert(pending.done());
    pending.result();
    assert(!completions.back().result);
    assert(completions.back().result.error() == EventError::closed);
}

void auto_reset_test() {
    Event event(EventMode::auto_reset, true);
    std::vector<Completion> completions;
    event.signal(); // Signals coalesce.
    auto first = observe(event, 1, completions);
    auto second = observe(event, 2, completions);
    auto third = observe(event, 3, completions);
    first.start();
    second.start();
    third.start();
    assert(first.done() && !second.done() && !third.done());
    assert(event.pending_waiters() == 2 && !event.is_signaled());
    event.signal();
    assert(second.done() && !third.done());
    event.signal();
    assert(third.done() && !event.is_signaled());
    first.result();
    second.result();
    third.result();
    assert(completions.size() == 3);
    for (int i = 0; i < 3; ++i) {
        assert(completions[i].id == i + 1 && completions[i].result);
    }
}

void cancellation_and_lifetime_test() {
    Event event(EventMode::auto_reset);
    std::vector<Completion> completions;
    {
        auto abandoned = observe(event, 1, completions);
        abandoned.start();
        assert(event.pending_waiters() == 1);
    }
    assert(event.pending_waiters() == 0);
    auto cancelled = observe(event, 2, completions);
    cancelled.start();
    event.cancel_waiters();
    assert(cancelled.done());
    cancelled.result();
    assert(completions.size() == 1 && !completions[0].result);
    assert(completions[0].result.error() == EventError::cancelled);
    auto pending = observe(event, 3, completions);
    pending.start();
    event.close();
    event.close();
    event.signal();
    event.reset();
    assert(pending.done());
    pending.result();
    assert(event.is_closed() && !event.is_signaled());
    assert(!completions.back().result && completions.back().result.error() == EventError::closed);
    auto late = observe(event, 4, completions);
    late.start();
    assert(late.done());
    late.result();
    assert(!completions.back().result && completions.back().result.error() == EventError::closed);
}

Task<void> destroy_other(Event& event, Task<void>& other, bool& resumed) {
    auto result = co_await event.wait();
    assert(result);
    other = Task<void>{};
    resumed = true;
}

void reentrant_destruction_test() {
    Event event(EventMode::manual_reset);
    std::vector<Completion> completions;
    bool resumed = false;
    Task<void> other;
    auto first = destroy_other(event, other, resumed);
    other = observe(event, 2, completions);
    first.start();
    other.start();
    event.signal();
    assert(first.done() && resumed && !other.valid());
    first.result();
    assert(completions.empty());
    assert(event.pending_waiters() == 0);
}

void cancel_and_rearm_test() {
    for (const auto mode : {EventMode::auto_reset, EventMode::manual_reset}) {
        Event event(mode);
        std::vector<Completion> completions;
        auto a = observe(event, 10, completions);
        auto b = observe(event, 11, completions);
        a.start();
        b.start();
        assert(event.pending_waiters() == 2);
        event.cancel_waiters();
        event.cancel_waiters(); // Repeated cancellation does not replay a waiter.
        assert(a.done() && b.done());
        a.result();
        b.result();
        assert(completions.size() == 2);
        assert(!event.is_closed() && !event.is_signaled() && event.pending_waiters() == 0);
        for (std::size_t i = 0; i < 2; ++i) {
            assert(completions[i].id == 10 + static_cast<int>(i));
            assert(!completions[i].result &&
                   completions[i].result.error() == EventError::cancelled);
        }
        auto next = observe(event, 12, completions);
        auto later = observe(event, 13, completions);
        next.start();
        later.start();
        event.signal();
        assert(next.done() && completions[2].id == 12 && completions[2].result);
        if (mode == EventMode::auto_reset) {
            assert(!later.done() && !event.is_signaled());
            event.signal();
        } else {
            assert(later.done() && event.is_signaled());
            event.reset();
        }
        assert(later.done() && completions.size() == 4);
        assert(completions[3].id == 13 && completions[3].result);
        assert(!event.is_signaled() && event.pending_waiters() == 0);
        next.result();
        later.result();
    }
}

void event_destruction_test() {
    std::vector<Completion> completions;
    Task<void> task;
    {
        Event event(EventMode::manual_reset);
        task = observe(event, 1, completions);
        task.start();
    }
    assert(task.done());
    task.result();
    assert(completions.size() == 1 && !completions[0].result);
    assert(completions[0].result.error() == EventError::closed);
}
void cancellation_batch_owner_probe() {
    EventLoop loop;
    Event event(EventMode::manual_reset);
    int live=0, cancelled=0, abandoned_resumes=0, rearmed=0;
    struct Frame {
        int& live;
        explicit Frame(int& n):live(n){++live;}
        ~Frame(){--live;}
    };
    Task<void> abandoned;
    auto replacement = [&]() -> Task<void> {
        Frame frame(live);
        auto result=co_await event.wait();
        assert(result);
        ++rearmed;
    };
    Task<void> replacement_owner;
    auto first = [&]() -> Task<void> {
        Frame frame(live);
        auto result=co_await event.wait();
        assert(!result && result.error()==EventError::cancelled);
        ++cancelled;
        assert(event.pending_waiters()==0); // entire old batch detached
        abandoned=Task<void>{};
        replacement_owner=replacement();
        replacement_owner.start();
        assert(event.pending_waiters()==1);
    };
    auto last = [&]() -> Task<void> {
        Frame frame(live);
        auto result=co_await event.wait();
        assert(!result && result.error()==EventError::cancelled);
        ++cancelled;
    };
    auto discarded = [&]() -> Task<void> {
        Frame frame(live);
        (void)co_await event.wait();
        ++abandoned_resumes;
    };
    auto a=first(); abandoned=discarded(); auto b=last();
    a.start(); abandoned.start(); b.start();
    assert(live==3 && event.pending_waiters()==3);
    assert(loop.post([&] { event.cancel_waiters(); }));
    auto step=loop.run_one();
    assert(step && *step && a.done() && b.done());
    assert(cancelled==2 && abandoned_resumes==0 && live==1 && event.pending_waiters()==1);
    assert(loop.post([&] { event.signal(); }));
    step=loop.run_one();
    assert(step && *step && replacement_owner.done());
    assert(rearmed==1 && live==0 && event.pending_waiters()==0);
    std::cout << "TRACE Event old_batch=3 cancelled=" << cancelled
              << " abandoned_resumes=" << abandoned_resumes << " rearmed=" << rearmed
              << " remaining_frames=" << live << " remaining_waiters=" << event.pending_waiters() << '\n';
}
} // namespace

int main() {
    manual_reset_test();
    auto_reset_test();
    cancellation_and_lifetime_test();
    reentrant_destruction_test();
    cancel_and_rearm_test();
    event_destruction_test();
    cancellation_batch_owner_probe();
}
