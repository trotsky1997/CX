// SPDX-License-Identifier: Apache-2.0
#include "cx/test/parallel.hpp"
#include "cx/test/report.hpp"
#include <algorithm>
#include <array>
#include <cassert>
#include <chrono>
#include <condition_variable>
#include <iostream>
#include <memory>
#include <mutex>
#include <thread>
using namespace cx::test;
namespace {
using Clock=std::chrono::steady_clock;
struct Shared {
    std::mutex mutex;
    std::condition_variable changed;
    bool a_entered=false,b_observed=false;
    int active=0,peak=0,constructed=0,destroyed=0,setups=0,teardowns=0;
    std::array<std::thread::id,3> workers;
    std::array<std::uint64_t,3> body_ns{};
};
struct TimedFixture final : Fixture {
    Shared& state; std::size_t index;
    TimedFixture(Shared& s,std::size_t i):state(s),index(i) { std::lock_guard lock(state.mutex); ++state.constructed; }
    ~TimedFixture() override { std::lock_guard lock(state.mutex); ++state.destroyed; }
    void set_up(Context&) override { std::lock_guard lock(state.mutex); ++state.setups; }
    void tear_down(Context&) override { std::lock_guard lock(state.mutex); ++state.teardowns; }
    void body(Context& ctx) override {
        struct BodyInterval {
            Shared& state; std::size_t index; Clock::time_point begin=Clock::now();
            BodyInterval(Shared& s,std::size_t i):state(s),index(i) {
                std::lock_guard lock(state.mutex);
                state.workers[index]=std::this_thread::get_id();
                state.peak=std::max(state.peak,++state.active);
            }
            ~BodyInterval() {
                const auto end=Clock::now();
                std::lock_guard lock(state.mutex);
                state.body_ns[index]=std::chrono::duration_cast<std::chrono::nanoseconds>(end-begin).count();
                --state.active;
            }
        } interval(state,index);
        if(index==0) {
            std::unique_lock lock(state.mutex);
            state.a_entered=true; state.changed.notify_all();
            ctx.require(state.changed.wait_for(lock,std::chrono::seconds(5),[&]{ return state.b_observed; }),
                        "worker b overlapped worker a");
            ctx.check(true,"worker a completed");
        } else if(index==1) {
            std::unique_lock lock(state.mutex);
            ctx.require(state.changed.wait_for(lock,std::chrono::seconds(5),[&]{ return state.a_entered; }),
                        "worker a overlapped worker b");
            state.b_observed=true; state.changed.notify_all();
            ctx.check(false,"intentional worker b failure");
        } else ctx.skip("worker c inapplicable");
    }
};
}
int main(int argc,char** argv) {
    const bool snapshot=argc==2 && std::string(argv[1])=="--fixture-snapshot";
    Shared state; Registry tests;
    for(std::size_t i=0;i<3;++i) {
        const auto name=std::string(1,static_cast<char>('a'+i));
        assert(tests.add({{"parallel-elapsed",name,{},SourceLocation::current(),{}},
                           [&,i]{ return std::make_unique<TimedFixture>(state,i); }}));
    }
    const auto actual=ParallelRunner(2).run(tests);
    assert(actual.selected==3 && actual.tests.size()==3 && actual.passed==1 && actual.failed==1 && actual.skipped==1);
    assert(actual.error.empty() && actual.exit_code()==1);
    assert(state.a_entered && state.b_observed && state.peak==2 && state.active==0);
    assert(state.constructed==3 && state.destroyed==3 && state.setups==3 && state.teardowns==3);
    const auto caller=std::this_thread::get_id();
    assert(state.workers[0]!=state.workers[1] && state.workers[0]!=caller && state.workers[1]!=caller);
    const auto human=format_report(actual,ReportFormat::human);
    assert(human.find("run elapsed: "+std::to_string(actual.elapsed_ns)+" ns\n")!=std::string::npos);
    for(std::size_t i=0;i<actual.tests.size();++i) {
        const auto& record=actual.tests[i];
        assert(record.info.name==std::string(1,static_cast<char>('a'+i)));
        assert(record.elapsed_ns>=state.body_ns[i] && actual.elapsed_ns>=record.elapsed_ns);
        assert(record.setup_completed && record.teardown_completed && !record.events.empty() && !record.output);
        assert(human.find("parallel-elapsed."+record.info.name+" [0] "+std::to_string(record.elapsed_ns)+" ns")!=std::string::npos);
    }
    std::cout<<"workers-distinct=1 overlap=1 peak=2 active-after-join=0 constructed=3 destroyed=3 setups=3 teardowns=3\n";
    std::cout<<"body-ns="<<state.body_ns[0]<<','<<state.body_ns[1]<<','<<state.body_ns[2]<<'\n';
    if(snapshot) {
        std::cout<<"---JSON---\n"<<format_report(actual,ReportFormat::json)
                 <<"\n---HUMAN---\n"<<human
                 <<"---JUNIT---\n"<<format_report(actual,ReportFormat::junit)
                 <<"---JUNIT-SUITES---\n"<<format_report(actual,ReportFormat::junit_suites);
        return actual.exit_code();
    }
    std::cout<<"actual worker records and synchronous run-total elapsed validated\n";
}
