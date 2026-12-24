// SPDX-License-Identifier: Apache-2.0
#include <cx/test/unit.hpp>
#include <cx/test/parallel.hpp>
#include <cx/test/report.hpp>
#include <cassert>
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
}
int main() { seeded_selection(); cancellation_between_cases(); }
