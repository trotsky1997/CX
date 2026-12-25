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
    tests.add_function("elapsed","pass",[](Context&) { std::cout<<"pass-body"; CX_CHECK(true); },SourceLocation::current());
    tests.add_function("elapsed","fail",[](Context&) { std::cout<<"fail-body"; CX_CHECK(false); },SourceLocation::current());
    tests.add_function("elapsed","skip",[](Context&) { CX_SKIP("inapplicable"); },SourceLocation::current());
}
}
int main(int argc,char** argv) {
    Registry tests; fixtures(tests);
    const bool snapshot=argc==2 && std::string(argv[1])=="--fixture-snapshot";
    if(argc>1 && !snapshot) return run_main(tests,argc,argv,std::cout,std::cerr);
    RunOptions options; options.capture_output=true;
    const auto actual=Runner{}.run(tests,options);
    assert(actual.tests.size()==3 && actual.passed==1 && actual.failed==1 && actual.skipped==1);
    const auto human=format_report(actual,ReportFormat::human);
    assert(human.find("run elapsed: "+std::to_string(actual.elapsed_ns)+" ns\n")!=std::string::npos);
    for(const auto& record:actual.tests) {
        assert(human.find("elapsed."+record.info.name+" [0] "+std::to_string(record.elapsed_ns)+" ns")!=std::string::npos);
        assert(record.setup_completed && record.teardown_completed && !record.events.empty());
    }
    assert(human.ends_with("1 passed, 1 failed, 1 skipped\n"));
    // Zero is a legitimate supplied report duration, not missing evidence.
    RunResult zero;
    assert(format_report(zero,ReportFormat::human).find("run elapsed: 0 ns\n")!=std::string::npos);
    if(snapshot) {
        // All renderings derive from one actual observed run, not separate timing measurements.
        std::cout<<"---JSON---\n"<<format_report(actual,ReportFormat::json)
                 <<"\n---HUMAN---\n"<<human
                 <<"---JUNIT---\n"<<format_report(actual,ReportFormat::junit)
                 <<"---JUNIT-SUITES---\n"<<format_report(actual,ReportFormat::junit_suites);
        return actual.exit_code();
    }
    std::cout<<"actual per-case and run elapsed field, zero-model boundary, unchanged summary\n";
}
