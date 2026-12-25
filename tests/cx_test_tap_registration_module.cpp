// SPDX-License-Identifier: Apache-2.0
#include <iostream>
#include <string>
import cx.test;
namespace {
using namespace cx::test;
void tap_registration(Context& c) {
    Registry inner;
    int bodies=0;
    auto body=[&](Context&){++bodies;};
    const std::string name="same # case \"quoted\"";
    c.require(inner.add_function("suite/a",name,body,SourceLocation::current()),"first suite declaration");
    c.require(!inner.add_function("suite/a",name,body,SourceLocation::current()),"second suite declaration");
    c.require(inner.add_function("suite/b",name,body,SourceLocation::current()),"different suite");
    c.require(!inner.add_function("suite/b",name,body,SourceLocation::current()),"different suite duplicate");
    const auto long_name=std::string(1023,'x')+"é";
    c.require(!inner.add_function("suite/c",long_name,body,SourceLocation::current(),{""}),"invalid long tag case");
    auto result=Runner{}.run(inner);
    c.require(result.exit_code()==2 && result.tests.empty() && bodies==0 && result.registration_issues.size()==3,"actual registration prevents body execution");
    const auto tap=format_report(result,ReportFormat::tap);
    c.check(tap.starts_with("TAP version 13\n1..3\n"),"registration points unchanged");
    c.check(tap.find("previous_source:")!=std::string::npos && tap.find("id:")!=std::string::npos,"identity and earlier declaration appear");
    c.check(tap.find("...[truncated]")!=std::string::npos,"bounded long identity");
    std::cout<<"TAP-BEGIN\n"<<tap<<"JSON-BEGIN\n"<<format_report(result,ReportFormat::json)
        <<"\nJSONL-BEGIN\n"<<format_report(result,ReportFormat::jsonl);
}
}
int main(int argc,char** argv) {
    Registry tests;
    if(!tests.add_function("runner","tap-registration",tap_registration))return 2;
    return run_main(tests,argc,argv,std::cout,std::cerr);
}
