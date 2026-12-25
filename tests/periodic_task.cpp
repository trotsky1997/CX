#include <cassert>
#include <chrono>
#include <iostream>
#include <stop_token>
#include <vector>
#ifdef CX_CORE_MODULE_SIDE
import cx.async;
#else
#include <cx/async.hpp>
#endif

namespace {
using namespace cx::async;
using namespace std::chrono_literals;

void completed_and_cancelled_jobs() {
    EventLoop loop;
    std::vector<std::size_t> started, finished;
    auto completed=run_periodic(loop,1ms,3,[&](PeriodicTick tick)->Task<void>{
        started.push_back(tick.index);
        assert(finished.size()==tick.index);
        auto ready=co_await loop.sleep_until(EventLoop::clock::now()+1ms);
        assert(ready);
        finished.push_back(tick.index);
    });
    completed.start();
    assert(!completed.done()&&started.empty());
    for(int i=0;i<6&&!completed.done();++i) {
        auto step=loop.run_one();
        assert(step&&*step);
    }
    assert(completed.done());
    auto normal=completed.result();
    assert(normal&&normal->completed==3&&!normal->cancelled);
    assert((started==std::vector<std::size_t>{0,1,2}));
    assert(finished==started);
    auto drained=loop.run_until_idle();
    assert(drained&&*drained==0);

    std::stop_source stop;
    started.clear();
    finished.clear();
    auto cancelled=run_periodic(loop,1ms,3,[&](PeriodicTick tick)->Task<void>{
        started.push_back(tick.index);
        auto ready=co_await loop.sleep_until(EventLoop::clock::now()+1ms);
        assert(ready);
        finished.push_back(tick.index);
        stop.request_stop();
    },stop.get_token());
    cancelled.start();
    for(int i=0;i<2&&!cancelled.done();++i) {
        auto step=loop.run_one();
        assert(step&&*step);
    }
    assert(cancelled.done());
    auto stopped=cancelled.result();
    assert(stopped&&stopped->completed==1&&stopped->cancelled);
    assert((started==std::vector<std::size_t>{0}));
    assert(finished==started);
    drained=loop.run_until_idle();
    assert(drained&&*drained==0);
}
void actual_timer_and_stop_transitions() {
    EventLoop loop;
    std::stop_source stop;
    unsigned started = 0, finished = 0;
    EventLoop::time_point finished_at{};
    auto next = run_periodic(loop, 1ms, 2, [&](PeriodicTick tick)->Task<void>{
        ++started;
        assert(tick.index == finished && EventLoop::clock::now() >= tick.scheduled);
        if (tick.index) assert(tick.scheduled >= finished_at + 1ms);
        assert(loop.stats().pending_timers == 0);
        auto ready = co_await loop.sleep_until(EventLoop::clock::now()+1ms);
        assert(ready);
        ++finished;
        finished_at = EventLoop::clock::now();
    });
    next.start();
    assert(loop.stats().pending_timers == 1 && started == 0);
    for (unsigned i=0; i<4; ++i) {
        auto step = loop.run_one();
        assert(step && *step);
        assert(loop.stats().pending_timers == (i==3 ? 0 : 1));
    }
    assert(next.done() && next.result()->completed == 2 && !next.result()->cancelled);
    assert(started == 2 && finished == 2);
    unsigned cancelled_calls=0;
    auto parked = run_periodic(loop, 1h, 2, [&](PeriodicTick)->Task<void>{
        ++cancelled_calls;
        co_return;
    }, stop.get_token());
    parked.start();
    assert(loop.stats().pending_timers == 1 && cancelled_calls == 0);
    assert(stop.request_stop());
    auto step=loop.run_one();
    assert(step && *step && parked.done());
    assert(parked.result()->cancelled && parked.result()->completed==0);
    assert(cancelled_calls == 0 && loop.stats().pending_timers == 0);
    auto invalid = run_periodic(loop, 0ms, 2, [](PeriodicTick)->Task<void>{co_return;});
    invalid.start();
    assert(invalid.done() && !invalid.result() && invalid.result().error()==LoopError::invalid_callback);
    assert(loop.stats().pending_timers == 0);
    std::cout << "TRACE periodic started=" << started << " finished=" << finished
              << " dispatches=4 cancelled_calls=" << cancelled_calls
              << " remaining_timers=" << loop.stats().pending_timers << '\n';
}
} // namespace
int main(){
    using namespace cx::async;using namespace std::chrono_literals;
    EventLoop loop;
    std::stop_source stop;stop.request_stop();
    auto cancelled=run_periodic(loop,1ms,3,[](PeriodicTick)->Task<void>{co_return;},stop.get_token());
    cancelled.start();assert(cancelled.done()&&cancelled.result()->cancelled);
    auto empty=run_periodic(loop,1ms,0,[](PeriodicTick)->Task<void>{co_return;});
    empty.start();assert(empty.done()&&empty.result()->completed==0);
    completed_and_cancelled_jobs();
    actual_timer_and_stop_transitions();
}
