// SPDX-License-Identifier: Apache-2.0
#include <iostream>
#include <string>
import cx.test;
namespace {
using namespace cx::test;
void human_registration(Context& c) {
    Registry inner;
    int bodies=0;
    auto body=[&](Context&){++bodies;};
    const std::string name="same \"quoted\"\nUnicode\u2028end";
    c.require(inner.add_function("suite/a",name,body,SourceLocation::current()),"first declaration");
    c.require(!inner.add_function("suite/a",name,body,SourceLocation::current()),"duplicate declaration");
    c.require(inner.add_function("suite/b",name,body,SourceLocation::current()),"different suite");
    c.require(!inner.add_function("suite/b",name,body,SourceLocation::current()),"different suite duplicate");
    const SourceLocation owned{"fixture/a\nb.cpp",std::string(1023,'x')+"é",7,13};
    c.require(!inner.add_function("suite/c","invalid tag\u0085label",body,owned,{""}),"invalid tag with caller-owned source");
    auto result=Runner{}.run(inner);
    c.require(result.exit_code()==2 && result.tests.empty() && bodies==0 && result.registration_issues.size()==3,"actual registration failure no bodies");
    const auto text=format_report(result,ReportFormat::human);
    c.check(text.find("registration: id=")!=std::string::npos && text.find("previous source:")!=std::string::npos,"identity and genuine previous source");
    c.check(text.find("same \\\"quoted\\\"\\u000aUnicode\\u2028end")!=std::string::npos,"escaped one-line display values");
    c.check(text.find("...[truncated]")!=std::string::npos,"bounded display source");
    std::cout<<"HUMAN-BEGIN\n"<<text<<"JSON-BEGIN\n"<<format_report(result,ReportFormat::json);
}
}
int main(int argc,char** argv) {
    Registry tests;
    if(!tests.add_function("runner","human-registration",human_registration))return 2;
    return run_main(tests,argc,argv,std::cout,std::cerr);
}
