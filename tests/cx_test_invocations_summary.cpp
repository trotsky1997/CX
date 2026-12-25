// SPDX-License-Identifier: Apache-2.0
#include "../src/cx_test_runner.hpp"
#include "../src/child.hpp"
#include "cx/test/runner_main.hpp"
#include <cassert>
#include <iostream>
#include <filesystem>
using namespace cx;
namespace {
int child_main(int argc,char** argv) {
    using namespace cx::test;
    Registry tests;
    int mixed_calls=0;
    tests.add_function("counts","a-pass",[](Context&) { std::cout<<"pass"; CX_CHECK(true); },
        SourceLocation::current(),{"mixed"});
    tests.add_function("counts","b-mixed",[&](Context&) {
        std::cout<<"mixed"; if(++mixed_calls==1) CX_SKIP("first call"); CX_CHECK(false);
    },SourceLocation::current(),{"mixed"});
    tests.add_function("counts","c-skip",[](Context&) { CX_SKIP("always"); },
        SourceLocation::current(),{"mixed"});
    tests.add_function("counts","z-fail",[](Context&) { std::cout<<"fail-fast"; CX_REQUIRE(false); });
    return run_main(tests,argc,argv,std::cout,std::cerr);
}
}
int main(int argc,char** argv) {
    if(argc>1) {
        if(string(argv[1])=="--fixture-nonreport") { std::cout<<"ordinary non-report fixture"; return 7; }
        return child_main(argc,argv);
    }
    Json runners=Json::object();
    const auto self=fs::absolute(argv[0]);
    auto observe=[&](const string& id,const Strings& args,int expected_exit) {
        const auto process=child::run(self,args,{},true,-1,nullptr);
        assert(process.status==expected_exit);
        auto observed=cx_test_observation(process.out,process.status,id);
        runners[id]={{"problem",observed.problem},{"invocations",observed.invocations}};
        std::cout<<id<<" exit="<<process.status<<" summary="<<observed.invocations.dump()
                 <<" problem="<<observed.problem<<'\n';
        return observed;
    };
    auto mixed=observe("mixed",{"--tag","mixed","--repeat","2","--format","json"},1);
    assert(mixed.problem.empty() && mixed.passed==1 && mixed.failed==1 && mixed.skipped==1);
    const Json mixed_counts={{"planned",6},{"completed",6},{"notRun",0},{"passed",2},{"failed",1},{"skipped",3}};
    assert(mixed.invocations==mixed_counts);
    const auto& failed=mixed.cases.at("mixed/counts/b-mixed").at("repetitions").at(1);
    assert(failed.at("output").at("stdout")=="mixed" && failed.at("teardown_completed")==true);
    assert(failed.at("events").at(0).at("source").at("line").get<int>()>0);
    auto stopped=observe("stopped",{"--name","z-fail","--repeat","3","--fail-fast","--format","json"},1);
    const Json stopped_counts={{"planned",3},{"completed",1},{"notRun",2},{"passed",0},{"failed",1},{"skipped",0}};
    assert(stopped.invocations==stopped_counts && stopped.cases.size()==1 && stopped.problem.empty());
    const auto& row=stopped.report.at("tests").at(0);
    assert(row.at("output").at("stdout")=="fail-fast" && row.at("events").at(0).at("fatal")==true);
    auto empty=observe("empty",{"--name","absent","--format","json"},2);
    assert(!empty.problem.empty() && empty.invocations.at("planned")==0 && empty.cases.empty());
    auto invalid=observe("invalid",{"--fixture-nonreport"},7);
    assert(!invalid.problem.empty() && invalid.invocations.is_null() && invalid.cases.empty());
    auto mismatched=cx_test_observation(mixed.report.dump(),7,"mismatched");
    assert(!mismatched.problem.empty() && mismatched.invocations.is_null() && mismatched.cases.empty());
    const Json expected={{"runnerTargets",4},{"validatedRunnerTargets",3},{"invalidRunnerTargets",1},{"runnerErrors",2},
                         {"planned",9},{"completed",7},{"notRun",2},{"passed",2},{"failed",2},{"skipped",3}};
    const auto aggregate=cx_test_invocations_summary(runners);
    assert(aggregate==expected);
    std::cout<<"aggregate="<<aggregate.dump()<<" actual report events/lifecycle/exit observed\n";
}
