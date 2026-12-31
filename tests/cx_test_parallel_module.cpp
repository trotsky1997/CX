// SPDX-License-Identifier: Apache-2.0
#include <atomic>
#include <chrono>
#include <coroutine>
#include <cx/async/loop.hpp>
#include <cx/async/task.hpp>
#include <initializer_list>
#include <iostream>
#include <thread>
#include <cassert>
import cx.test.parallel;
using namespace std::chrono_literals;

cx::async::Task<void> sleep_once(cx::async::EventLoop& loop,std::stop_token stop,unsigned& destroyed) {
    struct Guard { unsigned& value; ~Guard(){++value; std::cout<<"destroy;";} } guard{destroyed};
    std::cout<<"start;";
    auto result=co_await loop.sleep_for(1ms,stop);
    assert(result);
    std::cout<<"resumed;";
}

int main(int argc,char** argv) {
    using namespace cx::test;
    Registry tests;
    assert(tests.add_function("module","async",[](Context& c){
        unsigned destroyed=0;
        c.check(check_async(c,[&](cx::async::EventLoop& loop,std::stop_token stop){
            return sleep_once(loop,stop,destroyed);
        }),"actual imported async adapter");
        c.check(destroyed==1,"frame guard destroyed");
        std::cout<<"returned;";
    }));
    assert(tests.add_function("module","parallel",[](Context& c){
        Registry local; std::atomic<unsigned> entered{0}, finished{0};
        for(const auto name:{"b","a"}) assert(local.add_function("parallel",name,[&](Context& nested){
            ++entered;
            auto deadline=std::chrono::steady_clock::now()+5s;
            while(entered.load()<2 && std::chrono::steady_clock::now()<deadline) std::this_thread::yield();
            nested.check(entered==2,"two workers observed");
            ++finished;
        }));
        auto actual=ParallelRunner(2).run(local);
        c.check(actual.ok() && actual.passed==2 && finished==2,"actual imported parallel joined");
        std::cout<<format_report(actual,ReportFormat::json);
    }));
    return run_main(tests,argc,argv,std::cout,std::cerr);
}
