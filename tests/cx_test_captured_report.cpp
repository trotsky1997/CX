// SPDX-License-Identifier: Apache-2.0
#include <cx/test/unit.hpp>
#include <cx/test/report.hpp>
#include <cx/test/runner_main.hpp>
#include <cx/test/parallel.hpp>
#include <cassert>
#include <iostream>
#include <sstream>

int main() {
    using namespace cx::test;
    Registry registry;
    assert(registry.add_function("capture","bytes",[](Context&) {
        std::cout.write("a\0bc",4);
        std::cerr<<"error";
    }));
    RunOptions options;
    options.capture_output=true;
    options.max_stdout_bytes=3;
    options.max_stderr_bytes=2;
    auto result=Runner{}.run(registry,options);
    assert(result.ok() && result.tests.size()==1 && result.tests[0].output);
    const auto& output=*result.tests[0].output;
    assert(output.stdout_bytes==std::string("a\0b",3) && output.stdout_truncated);
    assert(output.stderr_bytes=="er" && output.stderr_truncated);
    const auto json=format_report(result,ReportFormat::json);
    assert(json.find("\"stdout_bytes\":[97,0,98]")!=std::string::npos);
    assert(json.find("\"stderr_truncated\":true")!=std::string::npos);
    const auto junit=format_report(result,ReportFormat::junit);
    assert(junit.find("<system-out>")!=std::string::npos);
    assert(!ParallelRunner(2).run(registry,options).ok());

    std::ostringstream report, error;
    char program[]="test";
    char format[]="--format";
    char kind[]="json";
    char* argv[]={program,format,kind};
    assert(run_main(registry,3,argv,report,error)==0);
    assert(report.str().find("\"stdout_bytes\":[97,0,98,99]")!=std::string::npos);
}