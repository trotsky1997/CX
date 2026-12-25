// SPDX-License-Identifier: Apache-2.0
#include "cx/test/unit.hpp"
#include "cx/test/report.hpp"
#include "cx/test/runner_main.hpp"
#include <cassert>
#include <iostream>
#include <string>
using namespace cx::test;
namespace {
void fixtures(Registry& tests,int& calls) {
    tests.add_function("suite/a","case#0",[&](Context&) {
        ++calls; std::cout<<"a-"<<calls;
        if(calls==1) CX_SKIP("first <skip>");
        std::cerr<<"expected <42>"; CX_CHECK(false);
    },SourceLocation::current());
    tests.add_function("suite/b","case#0",[](Context&) { std::cout<<"b-pass"; CX_CHECK(true); },SourceLocation::current());
}
}
int main(int argc,char** argv) {
    Registry tests; int calls=0; fixtures(tests,calls);
    if(argc>1) return run_main(tests,argc,argv,std::cout,std::cerr);
    RunOptions options; options.repeat=2; options.capture_output=true;
    auto result=Runner{}.run(tests,options);
    assert(result.selected==2 && result.tests.size()==4 && result.passed==2 && result.failed==1 && result.skipped==1);
    for(auto format:{ReportFormat::junit,ReportFormat::junit_suites}) {
        auto xml=format_report(result,format);
        for(const auto& name:{"suite%2Fa/case%230#0","suite%2Fa/case%230#1",
                             "suite%2Fb/case%230#0","suite%2Fb/case%230#1"}) {
            const auto needle="name=\""+std::string(name)+"\"";
            auto first=xml.find(needle);
            assert(first!=std::string::npos && xml.find(needle,first+needle.size())==std::string::npos);
        }
        assert(xml.find("a-1")!=std::string::npos && xml.find("a-2")!=std::string::npos &&
               xml.find("expected &lt;42&gt;")!=std::string::npos);
        assert(xml.find("name=\"case#0\"")==std::string::npos);
    }
    options.repeat=1;
    Registry single; single.add_function("single","plain-name",[](Context&) { CX_CHECK(true); });
    result=Runner{}.run(single,options);
    for(auto format:{ReportFormat::junit,ReportFormat::junit_suites}) {
        auto xml=format_report(result,format);
        assert(xml.find("name=\"plain-name\"")!=std::string::npos);
        assert(xml.find("name=\"single/plain-name#0\"")==std::string::npos);
    }
    std::cout<<"both JUnit formats preserve four distinct repeat IDs and single-run name compatibility\n";
}
