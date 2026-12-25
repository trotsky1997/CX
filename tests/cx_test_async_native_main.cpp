// SPDX-License-Identifier: Apache-2.0
#include <cx/test/unit.hpp>
#include <cx/test/async.hpp>
#include <cx/test/report.hpp>
#include <cassert>
#include <thread>
#include <iostream>

namespace {
using namespace cx::test;
using namespace std::chrono_literals;
using cx::async::Task;
using cx::async::EventLoop;

Task<void> instrument_task(EventLoop& loop,std::stop_token stop,std::string_view mode,
                           unsigned& callbacks,unsigned& destroyed,std::stop_source* external) {
    struct Guard {
        unsigned& count;
        std::thread::id driver;
        ~Guard(){assert(std::this_thread::get_id()==driver); ++count; std::cout<<"destroy;";}
    } guard{destroyed,std::this_thread::get_id()};
    std::cout<<"start;";
    if(mode=="success"){
        auto slept=co_await loop.sleep_for(1ms,stop);
        assert(slept);
        std::cout<<"complete;";
        co_return;
    }
    if(mode=="budget"||mode=="cancel"){
        assert(loop.post([&callbacks,external]{
            ++callbacks; std::cout<<"callback;";
            if(external) {assert(external->request_stop()); std::cout<<"stop-request;";}
        }));
    }
    auto slept=co_await loop.sleep_for(1h,stop);
    assert(!slept);
    std::cout<<"cancel-resume;";
}
RunResult actual(bool cancel) {
    Registry tests;
    std::stop_source external;
    unsigned destroyed=0,callbacks=0;
    auto add=[&](std::string mode){
        assert(tests.add_function("Async",mode,[&,mode](Context& c){
            const auto before=destroyed;
            AsyncOptions opts;
            opts.timeout=mode=="timeout"?10ms:5s;
            opts.max_callbacks=mode=="budget"?1:64;
            const bool passed=check_async(c,[&](EventLoop& loop,std::stop_token stop){
                return instrument_task(loop,stop,mode,callbacks,destroyed,mode=="cancel"?&external:nullptr);
            },opts,SourceLocation{"async_probe.cpp","actual",42,7});
            assert(passed==(mode=="success") && destroyed==before+1);
            std::cout<<"after;";
        }));
    };
    if(cancel) {add("cancel"); assert(tests.add_function("Async","later",[](Context&){assert(false);}));}
    else {add("success"); add("budget"); add("timeout");}
    RunOptions opts; opts.capture_output=true;
    if(cancel) opts.stop=external.get_token();
    auto actual=Runner{}.run(tests,opts);
    if(cancel) assert(actual.cancelled && actual.failed==1 && actual.tests.size()==1 && callbacks==1 && destroyed==1);
    else assert(!actual.cancelled && actual.failed==2 && actual.passed==1 && callbacks==1 && destroyed==3);
    for(const auto& row:actual.tests) {
        assert(row.events.size()==1 && row.output->stdout_bytes.ends_with("destroy;after;"));
        assert(row.events[0].source.line==42);
    }
    return actual;
}
}
int main(int argc,char** argv) {
    if(argc>1) {
        const std::string_view mode=argv[1];
        assert(mode=="--async-probe" || mode=="--async-cancel");
        const auto result=actual(mode=="--async-cancel");
        std::cout<<cx::test::format_report(result,cx::test::ReportFormat::json);
        return result.exit_code();
    }
    (void)actual(false); (void)actual(true);
    const auto result = cx::test::run(cx::test::registry());
    for (const auto& test : result.tests) {
        if (test.status != cx::test::Status::failed) continue;
        for (const auto& event : test.events) {
            if (!event.passed)
                std::cerr << test.info.name << ": " << event.expression << " " << event.message << '\n';
        }
    }
    return result.exit_code();
}
