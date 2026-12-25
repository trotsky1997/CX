// SPDX-License-Identifier: Apache-2.0
#include <cx/test/unit.hpp>
#include <cx/test/parallel.hpp>
#include <cx/test/report.hpp>
#include <cx/test/runner_main.hpp>
#include <chrono>
#include <iostream>
#include <thread>
#include <cassert>
#include <atomic>
#include <stop_token>
#include <string>
#include <vector>

namespace {
using namespace cx::test;

std::vector<std::string> order(const RunResult& result) {
    std::vector<std::string> ids;
    for(const auto& item : result.tests) ids.push_back(item.info.id);
    return ids;
}

void seeded_selection() {
    Registry registry;
    for(const auto name : {"b","e","c","d","a"})
        assert(registry.add_function("seed",name,[](Context&) {}));
    RunOptions options;
    options.seed=42;
    auto first=Runner{}.run(registry,options);
    auto second=Runner{}.run(registry,options);
    assert(first.ok() && first.seed==42 && order(first)==order(second));
    auto parallel_first=ParallelRunner(3).run(registry,options);
    auto parallel_second=ParallelRunner(3).run(registry,options);
    assert(parallel_first.ok() && order(parallel_first)==order(parallel_second));
    auto json=format_report(first,ReportFormat::json);
    assert(json.find("\"seed\":42")!=std::string::npos);
    options.max_invocations=4;
    auto limited=Runner{}.run(registry,options);
    auto parallel_limited=ParallelRunner(2).run(registry,options);
    assert(!limited.ok() && limited.tests.empty() && limited.selected==5);
    assert(!parallel_limited.ok() && parallel_limited.tests.empty());
}
void invocation_budget_preflight_and_exact_limit() {
    Registry registry;
    std::atomic<unsigned> calls{0};
    for (const auto name : {"b", "a", "c"})
        assert(registry.add_function("budget", name, [&](Context&) { ++calls; }));
    RunOptions options;
    options.seed = 0; // A supplied zero seed is a real deterministic request.
    options.repeat = 2;
    options.max_invocations = 5;
    auto limited = Runner{}.run(registry, options);
    assert(!limited.ok() && limited.exit_code() == 2 && limited.selected == 3);
    assert(limited.tests.empty() && calls.load() == 0);
    auto parallel_limited = ParallelRunner(2).run(registry, options);
    assert(!parallel_limited.ok() && parallel_limited.exit_code() == 2);
    assert(parallel_limited.selected == 3 && parallel_limited.tests.empty() && calls.load() == 0);

    options.max_invocations = 6;
    auto exact = Runner{}.run(registry, options);
    assert(exact.ok() && exact.seed == 0 && exact.passed == 6 && calls.load() == 6);
    auto parallel_exact = ParallelRunner(2).run(registry, options);
    assert(parallel_exact.ok() && parallel_exact.seed == 0 &&
           parallel_exact.passed == 6 && calls.load() == 12);
    auto serial_replay = Runner{}.run(registry, options);
    auto parallel_replay = ParallelRunner(2).run(registry, options);
    assert(order(exact) == order(serial_replay));
    assert(order(parallel_exact) == order(parallel_replay));
    assert(calls.load() == 24);
    for (const auto& result : {exact, parallel_exact}) {
        const auto json = format_report(result, ReportFormat::json);
        assert(json.find("\"seed\":0") != std::string::npos);
    }
}

void cancellation_between_cases() {
    Registry registry;
    std::stop_source stop;
    int calls=0;
    assert(registry.add_function("cancel","a",[&](Context& context) {
        ++calls;
        assert(!context.stop_requested());
        stop.request_stop();
        assert(context.stop_requested());
    }));
    assert(registry.add_function("cancel","b",[&](Context&) { ++calls; }));
    RunOptions options;
    options.stop=stop.get_token();
    auto result=Runner{}.run(registry,options);
    assert(result.cancelled && !result.ok() && result.exit_code()==2 && calls==1);
    assert(result.tests.size()==1);
    auto stopped=ParallelRunner(2).run(registry,options);
    assert(stopped.cancelled && stopped.tests.empty());
}

RunResult parallel_cooperative() {
    Registry registry;
    std::stop_source stop;
    std::atomic<int> started{0}, finished{0}, late{0};
    auto rendezvous=[&](Context& c){
        ++started;
        const auto deadline=std::chrono::steady_clock::now()+std::chrono::seconds(5);
        while(started.load()<2 && std::chrono::steady_clock::now()<deadline) std::this_thread::yield();
        assert(started.load()==2);
        c.check(true,"two workers entered");
    };
    assert(registry.add_function("stop","a",[&](Context& c){
        rendezvous(c);
        assert(stop.request_stop());
        c.check(c.stop_requested(),"requester observed stop");
        ++finished;
    }));
    assert(registry.add_function("stop","b",[&](Context& c){
        rendezvous(c);
        const auto deadline=std::chrono::steady_clock::now()+std::chrono::seconds(5);
        while(!c.stop_requested() && std::chrono::steady_clock::now()<deadline) std::this_thread::yield();
        c.check(c.stop_requested(),"peer observed stop");
        ++finished;
    }));
    for(const char* name:{"c","d"}) assert(registry.add_function("stop",name,[&](Context&){++late;}));
    RunOptions options; options.stop=stop.get_token(); options.max_invocations=4;
    auto actual=ParallelRunner(2).run(registry,options);
    assert(actual.cancelled && actual.exit_code()==2 && actual.selected==4);
    assert(started==2 && finished==2 && late==0 && actual.tests.size()==2 && actual.passed==2);
    assert(actual.tests[0].info.name=="a" && actual.tests[1].info.name=="b");
    return actual;
}

void cli_budget_registry(Registry& registry) {
    for(const auto name:{"c","a","b"}) assert(registry.add_function("budget",name,
        [name](Context& c){std::cout<<"ran:"<<name<<";"; c.check(true,"body executed");},
        SourceLocation::current(),{"budget"}));
}
}
int main(int argc,char** argv) {
    using namespace cx::test;
    if(argc==2 && std::string_view(argv[1])=="--parallel-cooperative"){
        const auto actual=parallel_cooperative();
        std::cout<<format_report(actual,ReportFormat::json);
        return actual.exit_code();
    }
    if(argc>1) {
        Registry registry; cli_budget_registry(registry);
        return run_main(registry,argc,argv,std::cout,std::cerr);
    }
    seeded_selection(); invocation_budget_preflight_and_exact_limit(); cancellation_between_cases();
    (void)parallel_cooperative();
}
