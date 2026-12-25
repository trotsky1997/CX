// SPDX-License-Identifier: Apache-2.0
#include <chrono>
#include <condition_variable>
#include <iostream>
#include <memory>
#include <mutex>
#include <stop_token>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>
import cx.test.parallel;
namespace {
using namespace cx::test;
struct Gate {
    std::mutex mutex;
    std::condition_variable cv;
    unsigned arrived=0;
    std::stop_source stop;
    void arrive() {
        std::unique_lock lock(mutex);
        if (++arrived==2) {
            stop.request_stop();
            cv.notify_all();
        } else if (!cv.wait_for(lock,std::chrono::seconds(5),[&]{return arrived==2;})) {
            stop.request_stop();
            throw std::runtime_error("peer did not reach fixture boundary");
        }
    }
};
struct Trace {
    std::string calls;
    std::thread::id worker;
};
struct Owned final:Fixture {
    Trace& trace;
    Gate& gate;
    bool in_setup;
    Owned(Trace& t,Gate& g,bool setup):trace(t),gate(g),in_setup(setup){
        trace.worker=std::this_thread::get_id();
        trace.calls+="C";
    }
    ~Owned() override {trace.calls+="D";}
    void set_up(Context&) override {
        trace.calls+="S";
        if(in_setup)gate.arrive();
    }
    void body(Context&) override {trace.calls+="B";}
    void tear_down(Context& c) override {
        trace.calls+="T";
        if(in_setup)c.fail("actual cleanup failure");
    }
};
struct Replay final:EventListener {
    std::thread::id caller;
    bool same_thread=true;
    std::vector<std::string> calls;
    explicit Replay(std::thread::id id):caller(id){}
    void add(std::string label,const TestInfo& info,std::size_t repetition) {
        same_thread &= std::this_thread::get_id()==caller;
        calls.push_back(label+":"+info.id+":"+std::to_string(repetition));
    }
    void on_start(const TestInfo& info,std::size_t repetition) override {add("start",info,repetition);}
    void on_failure(const TestInfo& info,std::size_t repetition,const Event&) override {add("failure",info,repetition);}
    void on_end(const TestResult& result) override {add("end",result.info,result.repetition);}
};
void stops(Context& c) {
    Gate gate;
    Trace construction,setup;
    const auto caller=std::this_thread::get_id();
    unsigned later=0;
    Registry inner;
    c.require(inner.add({{"parallel","a",{},SourceLocation::current(),{}},
        [&]()->std::unique_ptr<Fixture>{
            auto fixture=std::make_unique<Owned>(construction,gate,false);
            gate.arrive();
            return fixture;
        }}),"construction worker");
    c.require(inner.add({{"parallel","b",{},SourceLocation::current(),{}},
        [&] {return std::make_unique<Owned>(setup,gate,true);}}),"setup worker");
    c.require(inner.add_function("parallel","c",[&](Context&){++later;}),"later queued");
    RunOptions options; options.stop=gate.stop.get_token();
    const auto report=ParallelRunner(2).run(inner,options);
    c.require(report.cancelled && report.exit_code()==2 && report.selected==3 && report.tests.size()==2,"true joined canceled run");
    c.check(gate.arrived==2 && construction.worker!=setup.worker && construction.worker!=caller && setup.worker!=caller,"two distinct worker threads");
    c.check(construction.calls=="CD" && setup.calls=="CSTD" && later==0,"actual lifecycle no bodies/no queued");
    const auto& first=report.tests[0];
    const auto& second=report.tests[1];
    c.check(first.info.id=="parallel/a" && first.status==Status::skipped && !first.setup_started && !first.teardown_started,"constructed skip no hooks");
    c.check(second.info.id=="parallel/b" && second.status==Status::failed && second.setup_completed && !second.body_started && second.teardown_completed,"setup skip cleanup failure wins");
    c.require(first.events.size()==1 && second.events.size()==2,"actual distinct events");
    c.check(first.events[0].phase==Phase::construction && second.events[0].phase==Phase::setup && second.events[1].phase==Phase::teardown,"correct cancellation and failure phases");
    Replay replay(caller);
    notify_results(report,replay);
    const std::vector<std::string> expected{"start:parallel/a:0","end:parallel/a:0","start:parallel/b:0","failure:parallel/b:0","end:parallel/b:0"};
    c.check(replay.same_thread && replay.calls==expected,"caller replay planned order and actual failure only");
    std::cout<<"TRACE:"<<construction.calls<<"/"<<setup.calls<<"/"<<later<<"/"<<gate.arrived<<"/"<<replay.same_thread<<"\n";
    for(const auto& call:replay.calls)std::cout<<call<<'\n';
    std::cout<<"JSON-BEGIN\n"<<format_report(report,ReportFormat::json);
}
}
int main(int argc,char** argv) {
    Registry tests;
    if(!tests.add_function("runner","parallel-phase-stop",stops))return 2;
    return run_main(tests,argc,argv,std::cout,std::cerr);
}
