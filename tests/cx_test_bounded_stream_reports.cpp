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
    tests.add_function("capture","a-fail",[](Context&) {
        const char bytes[]={'A','\0',char(0xFF),'B','C','D'};
        std::cout.write(bytes,sizeof bytes);
        std::cerr<<"err"; std::clog<<"log";
        CX_CHECK(std::cout.good() && std::cerr.good() && std::clog.good());
        CX_CHECK(false);
    },SourceLocation::current(),{"mixed"});
    tests.add_function("capture","b-skip",[](Context&) {
        std::cout<<"okay"; std::cerr<<"12"; std::clog<<"3"; CX_SKIP("ordinary skip");
    },SourceLocation::current(),{"mixed"});
    tests.add_function("capture","default-bound",[](Context&) {
        std::cout<<std::string(65537,'x'); std::clog<<"L"; std::cerr<<"E";
        CX_CHECK(std::cout.good());
    },SourceLocation::current());
}
}
int main(int argc,char** argv) {
    Registry tests; fixtures(tests);
    const bool snapshot=argc==2 && std::string(argv[1])=="--fixture-snapshot";
    if(argc>1 && !snapshot) return run_main(tests,argc,argv,std::cout,std::cerr);
    const auto cout_buffer=std::cout.rdbuf(),cerr_buffer=std::cerr.rdbuf(),clog_buffer=std::clog.rdbuf();
    RunOptions options; options.capture_output=true; options.max_stdout_bytes=5; options.max_stderr_bytes=5;
    options.filter=[](const TestInfo& info){ return info.name!="default-bound"; };
    auto actual=Runner{}.run(tests,options);
    assert(std::cout.rdbuf()==cout_buffer && std::cerr.rdbuf()==cerr_buffer && std::clog.rdbuf()==clog_buffer);
    assert(actual.selected==2 && actual.failed==1 && actual.skipped==1 && actual.tests.size()==2);
    const auto& first=*actual.tests[0].output;
    const auto& second=*actual.tests[1].output;
    const char raw[]={'A','\0',char(0xFF),'B','C'};
    assert(first.stdout_bytes==std::string(raw,sizeof raw) && first.stderr_bytes=="errlo");
    assert(first.stdout_truncated && first.stderr_truncated);
    assert(second.stdout_bytes=="okay" && second.stderr_bytes=="123" && !second.stdout_truncated && !second.stderr_truncated);
    for(auto format:{ReportFormat::junit,ReportFormat::junit_suites}) {
        auto xml=format_report(actual,format);
        auto first_marker=xml.find("[truncated]");
        assert(first_marker!=std::string::npos && xml.find("[truncated]",first_marker+11)!=std::string::npos);
        assert(xml.find("errlo&#10;[truncated]</system-err>")!=std::string::npos);
        assert(xml.find("<system-out>okay</system-out><system-err>123</system-err>")!=std::string::npos);
    }
    std::cout<<"caller-streams-restored=1 independent-prefix-limits=5/5\n";
    if(snapshot) {
        std::cout<<"---JSON---\n"<<format_report(actual,ReportFormat::json)
                 <<"\n---HUMAN---\n"<<format_report(actual,ReportFormat::human)
                 <<"---JUNIT---\n"<<format_report(actual,ReportFormat::junit)
                 <<"---JUNIT-SUITES---\n"<<format_report(actual,ReportFormat::junit_suites);
        return actual.exit_code();
    }
    std::cout<<"actual bounded stdout/cerr/clog and both JUnit truncation markers validated\n";
}
