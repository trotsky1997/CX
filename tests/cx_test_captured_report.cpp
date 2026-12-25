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
    const auto jsonl=format_report(result,ReportFormat::jsonl);
    const auto first_end=jsonl.find('\n');
    assert(first_end!=std::string::npos);
    const auto first=jsonl.substr(0,first_end);
    assert(first.find("\"type\":\"test\"")!=std::string::npos);
    assert(first.find("\"stdout_bytes\":[97,0,98]")!=std::string::npos);
    assert(first.find("\"stderr_bytes\":[101,114]")!=std::string::npos);
    assert(first.find("\"stdout_truncated\":true,\"stderr_truncated\":true")!=std::string::npos);
    assert(jsonl.find("\"type\":\"run\"",first_end+1)!=std::string::npos);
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

    // JSONL is also a report format that automatically captures user output.
    std::ostringstream line_report, line_error;
    char lines[]="jsonl";
    char* line_argv[]={program,format,lines};
    assert(run_main(registry,3,line_argv,line_report,line_error)==0);
    assert(line_error.str().empty());
    const auto complete=line_report.str();
    assert(complete.starts_with("{") && complete.find("\"type\":\"test\"")!=std::string::npos);
    assert(complete.find("\"stdout_bytes\":[97,0,98,99]")!=std::string::npos);
    assert(complete.find("\"stderr_bytes\":[101,114,114,111,114]")!=std::string::npos);
    assert(complete.find("\"stdout_truncated\":false,\"stderr_truncated\":false")!=std::string::npos);
    assert(complete.find("\"type\":\"run\"")!=std::string::npos);
}