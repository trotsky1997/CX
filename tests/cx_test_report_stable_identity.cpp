// SPDX-License-Identifier: Apache-2.0
#include "cx/test/unit.hpp"
#include "cx/test/report.hpp"
#include "cx/test/runner_main.hpp"
#include <cassert>
#include <iostream>
#include <string>
using namespace cx::test;
namespace {
void fixtures(Registry& tests) {
    tests.add_function("a","b.c",[](Context&) { std::cout<<"pass-body"; CX_CHECK(true); },SourceLocation::current());
    tests.add_function("a.b","c",[](Context& c) {
        c.check(false,"nonfatal-expression",SourceLocation::current(),"nonfatal <message>");
        std::cout<<"after-nonfatal";
        c.require(false,"fatal-expression",SourceLocation::current(),"fatal & message");
        std::cout<<"unreachable-after-fatal";
    },SourceLocation::current());
    tests.add_function("a","skip",[](Context&) { CX_SKIP("local skip"); },SourceLocation::current());
}
}
int main(int argc,char** argv) {
    Registry tests; fixtures(tests);
    const bool snapshot=argc==2 && std::string(argv[1])=="--fixture-snapshot";
    if(argc>1 && !snapshot) return run_main(tests,argc,argv,std::cout,std::cerr);
    RunOptions options; options.capture_output=true;
    const auto actual=Runner{}.run(tests,options);
    assert(actual.passed==1 && actual.failed==1 && actual.skipped==1);
    const auto human=format_report(actual,ReportFormat::human);
    assert(human.find("id=\"a/b.c\"")!=std::string::npos && human.find("id=\"a.b/c\"")!=std::string::npos);
    assert(human.find("nonfatal-expression: nonfatal <message> [nonfatal]")!=std::string::npos);
    assert(human.find("fatal-expression: fatal & message [fatal]")!=std::string::npos);
    assert(human.find("after-nonfatal")!=std::string::npos && human.find("unreachable-after-fatal")==std::string::npos);
    for(auto format:{ReportFormat::junit,ReportFormat::junit_suites}) {
        const auto xml=format_report(actual,format);
        assert(xml.find("classname=\"a\" name=\"b.c\"")!=std::string::npos);
        assert(xml.find("classname=\"a.b\" name=\"c\"")!=std::string::npos);
        assert(xml.find("nonfatal-expression")!=std::string::npos && xml.find("[nonfatal]")!=std::string::npos);
        assert(xml.find("fatal-expression")!=std::string::npos && xml.find("[fatal]")!=std::string::npos);
    }
    if(snapshot) {
        std::cout<<"---JSON---\n"<<format_report(actual,ReportFormat::json)
                 <<"\n---HUMAN---\n"<<human
                 <<"---JUNIT---\n"<<format_report(actual,ReportFormat::junit)
                 <<"---JUNIT-SUITES---\n"<<format_report(actual,ReportFormat::junit_suites);
        return actual.exit_code();
    }
    std::cout<<"stable distinct IDs, nonfatal/fatal failure detail and real control flow preserved\n";
}
