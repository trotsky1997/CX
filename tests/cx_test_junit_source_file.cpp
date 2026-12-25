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
    tests.add_function("source","known-registration",[](Context&) {
        std::cout<<"known-body"; CX_CHECK(false);
    },SourceLocation::current());
    tests.add_function("source","unknown-registration",[](Context&) {
        std::cout<<"unknown-body"; CX_CHECK(false);
    },{});
}
}
int main(int argc,char** argv) {
    Registry tests; fixtures(tests);
    if(argc>1) return run_main(tests,argc,argv,std::cout,std::cerr);
    RunOptions options; options.capture_output=true;
    auto run=Runner{}.run(tests,options);
    assert(run.tests.size()==2 && run.failed==2 && run.tests[0].info.source.line>0);
    assert(!run.tests[0].info.source.file.empty() && run.tests[1].info.source.file.empty());
    assert(run.tests[1].events.at(0).source.line>0 && run.tests[1].teardown_completed);
    for(auto format:{ReportFormat::junit,ReportFormat::junit_suites}) {
        auto xml=format_report(run,format);
        const auto known=xml.find("name=\"known-registration\"");
        const auto unknown=xml.find("name=\"unknown-registration\"");
        assert(known!=std::string::npos && unknown!=std::string::npos);
        const auto known_tag=xml.substr(known,xml.find('>',known)-known);
        const auto unknown_tag=xml.substr(unknown,xml.find('>',unknown)-unknown);
        assert(known_tag.find("file=\""+run.tests[0].info.source.file+"\"")!=std::string::npos);
        assert(unknown_tag.find("file=")==std::string::npos);
    }
    // Explicit model-only escape case, independent of actual registration above.
    run.tests[0].info.source.file="fixture<&\".cpp";
    for(auto format:{ReportFormat::junit,ReportFormat::junit_suites}) {
        auto xml=format_report(run,format);
        assert(xml.find("file=\"fixture&lt;&amp;&quot;.cpp\"")!=std::string::npos);
    }
    std::cout<<"known registration file present, unknown absent, body event source preserved, XML attribute escaped\n";
}
