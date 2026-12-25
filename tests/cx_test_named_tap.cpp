// SPDX-License-Identifier: Apache-2.0
#include "cx/test/named_cases.hpp"
#include "cx/test/runner_main.hpp"
#include "cx/test/report.hpp"
#include <cassert>
#include <iostream>
using namespace cx::test;
namespace {
NamedCaseRegistration populate(Registry& tests, int& bodies) {
    std::vector<NamedCase<int>> cases;
    cases.emplace_back("pass",1);
    cases.emplace_back("pass",99);
    cases.emplace_back("",99);
    cases.emplace_back("bad\nname",99);
    cases.emplace_back("missing",99); cases.back().value.reset();
    cases.emplace_back("fail",2);
    cases.emplace_back("skip",3);
    return add_named_cases<int>(tests,"Named","values",std::move(cases),
        [&](Context& c,const int& mode){
            ++bodies;
            assert(mode>=1 && mode<=3);
            if(mode==1) c.check(true,"pass");
            else if(mode==2) for(int i=0;i<10;++i)
                c.check(false,"failure-"+std::to_string(i),
                    SourceLocation{"named_fixture.cpp","body",73,9},
                    "start-"+std::string(1300,'a')+"-end");
            else c.skip("skip-start-"+std::string(1300,'b')+"-end",
                SourceLocation{"named_fixture.cpp","body",91,5});
        },SourceLocation::current(),{"named"});
}
RunResult cancellation(int& bodies) {
    Registry tests; std::stop_source stop;
    std::vector<NamedCase<int>> cases;
    cases.emplace_back("first",1); cases.emplace_back("later",2);
    assert(add_named_cases<int>(tests,"Cancellation","values",std::move(cases),
        [&](Context& c,const int& n){++bodies; assert(n==1); c.check(true,"first"); stop.request_stop();}).ok());
    RunOptions options; options.stop=stop.get_token();
    return Runner{}.run(tests,options);
}
}
int main(int argc,char** argv) {
    int executed=0;
    if(argc==2 && std::string_view(argv[1])=="--cancellation-probe") {
        auto actual=cancellation(executed);
        assert(executed==1 && actual.cancelled);
        std::cout<<format_report(actual,ReportFormat::tap);
        return actual.exit_code();
    }
    Registry tests; auto registration=populate(tests,executed);
    assert(registration.registered==3 && registration.issues.size()==4 && !registration.ok());
    const auto& issues=registration.issues;
    assert(issues[0].index==1 && issues[0].name=="pass" && issues[0].message=="Duplicate case name");
    assert(issues[1].index==2 && issues[1].name.empty() && issues[1].message=="Invalid case name");
    assert(issues[2].index==3 && issues[2].name=="bad\nname" && issues[2].message=="Invalid case name");
    assert(issues[3].index==4 && issues[3].name=="missing" && issues[3].message=="Case has no value");
    if(argc>1) return run_main(tests,argc,argv,std::cout,std::cerr);
    const auto actual=Runner{}.run(tests);
    assert(executed==3 && actual.passed==1 && actual.failed==1 && actual.skipped==1 && !actual.cancelled);
    assert(actual.tests[0].events.size()==10 && actual.tests[2].events.size()==1);
    auto tap=format_report(actual,ReportFormat::tap);
    assert(tap.starts_with("TAP version 13\n1..3\n"));
    assert(tap.find("omitted_events: 2")!=std::string::npos);
    assert(tap.find("...[truncated]")!=std::string::npos);
    assert(tap.find("failure-8")==std::string::npos && tap.find("failure-9")==std::string::npos);
    int cancelled_bodies=0; const auto cancelled=cancellation(cancelled_bodies);
    assert(cancelled_bodies==1 && cancelled.cancelled && cancelled.tests.size()==1);
    const auto cancelled_tap=format_report(cancelled,ReportFormat::tap);
    assert(cancelled_tap.starts_with("TAP version 13\n1..2\n"));
    assert(cancelled_tap.find("not ok 2 - run cancelled")!=std::string::npos);
    std::cout<<"named independent registration issues preserved, later valid bodies executed, bounded TAP events/fields and real cancellation\n";
}
