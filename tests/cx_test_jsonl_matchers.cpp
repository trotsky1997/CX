// SPDX-License-Identifier: Apache-2.0
#include "cx/test/matchers.hpp"
#include "cx/test/report.hpp"
#include "cx/test/runner_main.hpp"
#include <cassert>
#include <initializer_list>
#include <iostream>
#include <string>
#include <vector>
using namespace cx::test;
namespace {
struct Owned {
    int* live;
    int value;
    Owned(int& count,int v):live(&count),value(v) { ++*live; }
    Owned(const Owned& other):live(other.live),value(other.value) { ++*live; }
    ~Owned() { --*live; }
    friend bool operator==(int a,const Owned& b) { return a==b.value; }
};
auto make_expected(int& live) {
    const std::initializer_list<Owned> expected{Owned(live,1),Owned(live,2)};
    assert(live==2);
    auto matcher=range_equal(expected);
    // Reject a non-owning capture while the original values are still alive.
    assert(live==4);
    return matcher;
}
void fixtures(Registry& tests) {
    tests.add_function("matchers","a-pass",[](Context& c) {
        auto saved=range_equal(std::initializer_list<int>{1,2});
        check_that(c,std::vector<int>{1,2},saved,"owned-list");
        check_that(c,std::string("sample"),equal_to(std::string("sample")),"equal");
        check_that(c,std::vector<int>{1,2},contains(2),"contains");
        check_that(c,100.5,near_relative(100.0,0.0,0.01),"near-relative");
        std::cout<<"matcher-pass";
    },SourceLocation::current());
    tests.add_function("matchers","b-fail",[](Context& c) {
        check_that(c,std::vector<int>{1,9},range_equal(std::vector<int>{1,2}),"range-check");
        check_that(c,std::vector<int>{1,2},contains(7),"contains-check");
        std::cout<<"after-nonfatal";
        require_that(c,std::string("wrong"),equal_to(std::string("right\nvalue")),"fatal-equal");
        std::cout<<"unreachable-after-fatal";
    },SourceLocation::current());
    tests.add_function("matchers","c-skip",[](Context&) { CX_SKIP("optional matcher"); },SourceLocation::current());
}
}
int main(int argc,char** argv) {
    int live=0;
    {
        auto matcher=make_expected(live);
        assert(live==2 && matcher(std::vector<int>{1,2}).matched);
        const auto failed=matcher(std::vector<int>{1,3});
        assert(!failed.matched && failed.detail.find("index 1")!=std::string::npos);
    }
    assert(live==0);
    Registry tests; fixtures(tests);
    const bool snapshot=argc==2 && std::string(argv[1])=="--fixture-snapshot";
    if(argc>1 && !snapshot) return run_main(tests,argc,argv,std::cout,std::cerr);
    RunOptions options; options.capture_output=true;
    const auto actual=Runner{}.run(tests,options);
    assert(actual.selected==3 && actual.passed==1 && actual.failed==1 && actual.skipped==1);
    assert(actual.tests[0].events.size()==4 && actual.tests[1].events.size()==3);
    assert(actual.tests[1].events[0].message.find("index 1")!=std::string::npos);
    assert(!actual.tests[1].events[0].fatal && actual.tests[1].events[2].fatal);
    assert(actual.tests[1].output->stdout_bytes=="after-nonfatal" && actual.tests[1].teardown_completed);
    const auto lines=format_report(actual,ReportFormat::jsonl);
    assert(lines.ends_with("\n") && lines.find("\"type\":\"test\"")!=std::string::npos &&
           lines.find("\"type\":\"event\"")!=std::string::npos && lines.find("\"type\":\"run\"")!=std::string::npos);
    if(snapshot) {
        std::cout<<"---JSON---\n"<<format_report(actual,ReportFormat::json)
                 <<"\n---JSONL---\n"<<lines;
        return actual.exit_code();
    }
    std::cout<<"owned list copy/release and common matcher context events on genuine JSONL run\n";
}
