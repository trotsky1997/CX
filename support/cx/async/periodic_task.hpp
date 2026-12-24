// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "loop.hpp"
#include "task.hpp"
namespace cx::async {
struct PeriodicTick {std::size_t index;EventLoop::time_point scheduled;};
struct PeriodicResult {std::size_t completed=0;bool cancelled=false;};
using PeriodicJob=std::function<Task<void>(PeriodicTick)>;
// Fixed delay between completed jobs. A callback must return a lazy Task
// whose operations honor the caller's cancellation through its own captures.
inline Task<std::expected<PeriodicResult,LoopError>> run_periodic(
    EventLoop& loop,std::chrono::steady_clock::duration period,std::size_t max_ticks,
    PeriodicJob job,std::stop_token stop={}){
    if(period<=period.zero()||!job)co_return std::expected<PeriodicResult,LoopError>(std::unexpected(LoopError::invalid_callback));
    PeriodicResult report;
    while(report.completed<max_ticks){
        if(stop.stop_requested()){report.cancelled=true;break;}
        const auto next=detail::deadline_after(period);
        auto ready=co_await loop.sleep_until(next,stop);
        if(!ready){
            if(ready.error()==LoopError::cancelled){report.cancelled=true;break;}
            co_return std::expected<PeriodicResult,LoopError>(std::unexpected(ready.error()));
        }
        if(stop.stop_requested()){report.cancelled=true;break;}
        co_await job(PeriodicTick{report.completed,next});
        ++report.completed;
    }
    co_return report;
}
}
