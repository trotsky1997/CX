// SPDX-License-Identifier: Apache-2.0
#include <cx/test/filter.hpp>
#include <cx/test/parallel.hpp>
#include <cx/test/report.hpp>
#include <atomic>
#include <chrono>
#include <iostream>
#include <thread>

#include <cassert>
#include <string>
#include <vector>

namespace {
using namespace cx::test;
RunResult filtered(bool parallel,bool fail_fast) {
    Registry registry;
    std::atomic<int> active{0},peak{0},started{0},finished{0},excluded{0};
    for(const char* name:{"beta","blocked","alpha","gamma"}) {
        const bool disallowed=std::string_view(name)=="blocked" || std::string_view(name)=="gamma";
        assert(registry.add_function("filter",name,[&,name,disallowed](Context& c){
            if(disallowed) {++excluded; return;}
            const int count=++active;
            int old=peak.load(); while(old<count && !peak.compare_exchange_weak(old,count)){}
            int serial=++started;
            if(parallel && !fail_fast && serial<=2){
                const auto deadline=std::chrono::steady_clock::now()+std::chrono::seconds(5);
                while(started.load()<2 && std::chrono::steady_clock::now()<deadline) std::this_thread::yield();
                assert(started.load()>=2);
                c.check(true,"two jobs entered");
            }
            c.check(count<=(parallel&&!fail_fast?2:1),"worker bound");
            if(fail_fast) c.check(false,"expected first failure",SourceLocation::current(),"stop later jobs");
            --active; ++finished;
        },SourceLocation::current(),{disallowed?"blocked":"unit"}));
    }
    Filter mixed;
    mixed.add(RegexRule{FilterAction::include,RegexScope::any,"^a|^b",true,false});
    mixed.add(FilterRule{FilterAction::exclude,FilterField::tag,"blocked"});
    assert(mixed.diagnostics().empty());
    const auto selected=mixed.select(registry.list());
    assert(selected.size()==2 && started==0);
    RunOptions opts; opts.repeat=2; opts.fail_fast=fail_fast;
    int filter_calls=0;
    opts.filter=[&](const TestInfo& info){++filter_calls; return mixed.matches(info);};
    auto actual=parallel?ParallelRunner(fail_fast?1:2).run(registry,opts):Runner{}.run(registry,opts);
    assert(actual.selected==2 && actual.repeat==2 && filter_calls==4 && excluded==0 && active==0);
    if(fail_fast) assert(started==1 && finished==1 && actual.failed==1 && actual.tests.size()==1 && actual.tests[0].info.name=="alpha");
    else assert(started==4 && finished==4 && actual.passed==4 && actual.tests.size()==4 && peak==(parallel?2:1));
    return actual;
}
}
int main(int argc,char** argv) {
    if(argc>1) {
        const std::string_view mode=argv[1];
        assert(mode=="--parallel" || mode=="--serial-fail-fast" || mode=="--parallel-fail-fast");
        const auto actual=filtered(mode!="--serial-fail-fast",mode!="--parallel");
        std::cout<<format_report(actual,ReportFormat::json);
        return actual.exit_code();
    }
    using namespace cx::test;
    const std::vector<TestInfo> tests{
        {"math", "adds", "math.adds", SourceLocation{"math.cpp", "adds", 1, 0}, {"fast", "unit"}},
        {"math", "divides", "math.divides", SourceLocation{"math.cpp", "divides", 1, 0}, {"slow", "unit"}},
        {"io", "reads", "io.reads", SourceLocation{"io.cpp", "reads", 1, 0}, {"fast"}},
    };

    Filter literal;
    literal.add({FilterAction::include, FilterField::tag, "fast"});
    literal.add({FilterAction::exclude, FilterField::name, "reads"});
    assert(literal.matches(tests[0]));
    assert(!literal.matches(tests[1]));
    assert(!literal.matches(tests[2]));
    assert(literal.select(tests).size() == 1);

    Filter regex_any;
    regex_any.add(RegexRule{FilterAction::include, RegexScope::any, "^math\\.", true, true});
    assert(regex_any.matches(tests[0]));
    assert(!regex_any.matches(tests[2]));

    Filter regex_all;
    regex_all.add(RegexRule{FilterAction::include, RegexScope::all, "math", true, true});
    assert(!regex_all.matches(tests[0]));

    Filter invalid;
    invalid.add(RegexRule{FilterAction::include, RegexScope::any, "[", true, false});
    assert(!invalid.diagnostics().empty());
    assert(!invalid.matches(tests[0]));

    Filter owned;
    {
        std::string pattern = "adds";
        owned.add(RegexRule{FilterAction::include, RegexScope::any, pattern, true, false});
        pattern.assign("changed");
    }
    assert(owned.matches(tests[0]));
    assert(!owned.matches(tests[1]));

    Filter empty;
    assert(empty.matches(tests[0]));

    Registry registry;
    std::vector<std::string> ran;
    for (const auto& name : {"a.*", "alpha", "alpine", "beta"}) {
        const auto tags = std::string_view(name) == "alpine" ?
            std::vector<std::string>{"blocked"} : std::vector<std::string>{"unit"};
        assert(registry.add_function("names", name, [&, name](Context&) { ran.emplace_back(name); },
                                     SourceLocation::current(), tags));
    }
    Filter exact;
    exact.add(FilterRule{FilterAction::include, FilterField::name, "a.*"});
    const auto listed = exact.select(registry.list());
    assert(listed.size() == 1 && listed.front().name == "a.*" && ran.empty());

    Filter mixed;
    mixed.add(RegexRule{FilterAction::include, RegexScope::any, "^a", true, false});
    mixed.add(FilterRule{FilterAction::exclude, FilterField::tag, "blocked"});
    mixed.add(FilterRule{FilterAction::include, FilterField::name, "beta"});
    RunOptions options;
    options.repeat = 2;
    options.filter = [&](const TestInfo& info) { return mixed.matches(info); };
    const auto result = Runner{}.run(registry, options);
    assert(result.ok() && result.selected == 3 && result.passed == 6);
    assert((ran == std::vector<std::string>{"a.*", "alpha", "beta", "a.*", "alpha", "beta"}));

    Filter closed;
    closed.add(FilterRule{FilterAction::include, FilterField::tag, "unit"});
    closed.add(RegexRule{FilterAction::exclude, RegexScope::any, "[", true, false});
    assert(closed.diagnostics().size() == 1 && closed.diagnostics()[0].rule_index == 1);
    options.filter = [&](const TestInfo& info) { return closed.matches(info); };
    ran.clear();
    auto rejected = Runner{}.run(registry, options);
    assert(rejected.ok() && rejected.selected == 0 && rejected.tests.empty() && ran.empty());
    (void)filtered(false,false);
    (void)filtered(true,false);
    (void)filtered(false,true);
    (void)filtered(true,true);
}
