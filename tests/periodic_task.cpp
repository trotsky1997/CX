#include <cx/async/periodic_task.hpp>
#include <cx/async/with_timeout.hpp>
#include <cassert>
int main(){
    using namespace cx::async;using namespace std::chrono_literals;
    EventLoop loop;
    std::stop_source stop;stop.request_stop();
    auto cancelled=run_periodic(loop,1ms,3,[](PeriodicTick)->Task<void>{co_return;},stop.get_token());
    cancelled.start();assert(cancelled.done()&&cancelled.result()->cancelled);
    auto empty=run_periodic(loop,1ms,0,[](PeriodicTick)->Task<void>{co_return;});
    empty.start();assert(empty.done()&&empty.result()->completed==0);
}
