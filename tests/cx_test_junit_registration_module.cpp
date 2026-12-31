// SPDX-License-Identifier: Apache-2.0
#include <initializer_list>
#include <iostream>
#include <string>
import cx.test;
namespace {
using namespace cx::test;
void junit_registration(Context& c) {
    Registry inner;
    int bodies=0;
    auto body=[&](Context&){++bodies;};
    const std::string name="same & \"quoted\"";
    c.require(inner.add_function("suite/a",name,body,SourceLocation::current()),"first suite declaration");
    c.require(!inner.add_function("suite/a",name,body,SourceLocation::current()),"second declaration");
    c.require(!inner.add_function("suite/a",name,body,SourceLocation::current()),"third declaration");
    c.require(inner.add_function("suite/b",name,body,SourceLocation::current()),"different suite");
    c.require(!inner.add_function("suite/b",name,body,SourceLocation::current()),"different suite duplicate");
    const SourceLocation owned{"fixture/a&b\"c.cpp",std::string(1023,'x')+"é",7,13};
    c.require(!inner.add_function("suite/c","invalid tag",body,owned,{""}),"invalid tag with caller-owned source");
    auto result=Runner{}.run(inner);
    c.require(result.exit_code()==2 && result.tests.empty() && bodies==0 && result.registration_issues.size()==4,"actual registration failure no bodies");
    const auto legacy=format_report(result,ReportFormat::junit);
    const auto grouped=format_report(result,ReportFormat::junit_suites);
    for(const auto& text:{legacy,grouped}){
        c.check(text.find("suite%2Fa/same%20%26%20%22quoted%22#registration1")!=std::string::npos &&
            text.find("suite%2Fa/same%20%26%20%22quoted%22#registration2")!=std::string::npos,"same ID duplicates distinct");
        c.check(text.find("previous source:")!=std::string::npos && text.find("...[truncated]")!=std::string::npos,"previous source and bounded source detail");
    }
    std::cout<<"JUNIT-BEGIN\n"<<legacy<<"GROUP-BEGIN\n"<<grouped<<"JSON-BEGIN\n"<<format_report(result,ReportFormat::json);
}
}
int main(int argc,char** argv) {
    Registry tests;
    if(!tests.add_function("runner","junit-registration",junit_registration))return 2;
    return run_main(tests,argc,argv,std::cout,std::cerr);
}
