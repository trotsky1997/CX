// SPDX-License-Identifier: Apache-2.0
#include "cx/test/runner_main.hpp"
#include "../src/cx_test_runner.hpp"
#include <cassert>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>
using namespace cx::test;
namespace {
int child_main(int argc,char** argv,std::ostream& out,std::ostream& err,std::vector<std::string>& bodies) {
    Registry tests;
    tests.add_function("regex","alpha12", [&](Context&) {
        bodies.push_back("alpha12"); std::cout << "alpha12-body"; CX_CHECK(6*7==42);
    }, SourceLocation::current(), {"fast"});
    tests.add_function("regex","alpha34", [&](Context&) {
        bodies.push_back("alpha34"); std::cout << "alpha34-body"; CX_CHECK(true);
    }, SourceLocation::current(), {"slow"});
    tests.add_function("regex","alpha.*", [&](Context&) {
        bodies.push_back("literal"); std::cout << "literal-body"; CX_CHECK(true);
    }, SourceLocation::current(), {"fast"});
    return run_main(tests,argc,argv,out,err);
}
struct Invocation { int code; std::string output,error; std::vector<std::string> bodies; };
Invocation invoke(std::initializer_list<std::string> args) {
    std::vector<std::string> command{"runner"};
    command.insert(command.end(),args.begin(),args.end());
    std::vector<char*> values; for(auto& arg:command) values.push_back(arg.data());
    std::ostringstream out,err; std::vector<std::string> bodies;
    const auto code=child_main(static_cast<int>(values.size()),values.data(),out,err,bodies);
    return {code,out.str(),err.str(),std::move(bodies)};
}
}
int main(int argc,char** argv) {
    if(argc>1) { std::vector<std::string> bodies; return child_main(argc,argv,std::cout,std::cerr,bodies); }
    auto result=invoke({"--name-regex","^alpha[0-9]+$","--tag","fast","--format","json"});
    assert(result.code==0 && result.error.empty() && result.bodies==std::vector<std::string>{"alpha12"});
    const auto report=cx::Json::parse(result.output);
    assert(report.at("passed")==1 && report.at("selected")==1 && report.at("tests").at(0).at("output").at("stdout")=="alpha12-body");
    result=invoke({"--name","alpha.*","--format","json"});
    assert(result.code==0 && result.bodies==std::vector<std::string>{"literal"});
    result=invoke({"--list","--name-regex","^alpha[0-9]+$","--format","json"});
    assert(result.code==0 && result.bodies.empty() && cx::Json::parse(result.output).at("selected")==2);
    result=invoke({"--name-regex","[","--format","json"});
    assert(result.code==2 && result.bodies.empty() && result.error.find("invalid --name-regex")!=std::string::npos);
    result=invoke({"--list","--name-regex","[","--format","json"});
    assert(result.code==2 && result.bodies.empty());
    result=invoke({"--name-regex","^alpha[0-9]+$","--name","34","--format","json"});
    assert(result.code==0 && result.bodies==std::vector<std::string>{"alpha34"});
    cx::Json native={{"kind","test"},{"testRunner",{{"kind","cx-test"},{"nameRegex","^alpha[0-9]+$"},{"tag","fast"}}}};
    auto parsed=cx::cx_test_target(native);
    assert(parsed.name_regex=="^alpha[0-9]+$");
    cx::Options options;
    auto args=cx::cx_test_arguments(parsed,options);
    assert(std::find(args.begin(),args.end(),"--name-regex")!=args.end());
    options.filter="alpha.*"; args=cx::cx_test_arguments(parsed,options);
    assert(std::find(args.begin(),args.end(),"--name-regex")==args.end());
    native["testRunner"]["nameRegex"]="[";
    bool rejected=false; try { (void)cx::cx_test_target(native); }
    catch(const cx::internal::Failure& e) { rejected=e.code=="test-runner"; }
    assert(rejected);
    std::cout << "regex/literal/list/report/invalid and manifest forwarding/override verified\n";
}
