// SPDX-License-Identifier: Apache-2.0
#include "cx/test/property.hpp"
#include "cx/test/runner_main.hpp"
#include <cassert>
#include <iostream>
using namespace cx::test;
namespace {
void register_cases(Registry& registry) {
    assert(registry.add_function("Property","generated",[](Context& c){
        unsigned calls=0;
        const bool passed=check_property(c,[&](PropertyRandom& rng,std::size_t t){
            const auto n=rng.below(17);
            ++calls; std::cout<<"generate:"<<t<<":"<<n<<";"; return n;
        },[](std::uint64_t n){std::cout<<"test:"<<n<<";"; return n<17;},
        {2026,5,0},NoPropertyShrink{},NoPropertyDescription{},
        SourceLocation{"property_replay.cpp","success",31,4});
        assert(passed && calls==5);
    },SourceLocation::current(),{"property"}));
    assert(registry.add_function("Property","shrinking",[](Context& c){
        unsigned generated=0, evaluated=0, shrinking=0, descriptions=0;
        int failed=0;
        const bool passed=check_property(c,[&](PropertyRandom& rng,std::size_t t){
            ++generated; const int n=int(rng.below(20))+(t==2?30:0);
            if(t==2) failed=n;
            std::cout<<"generate:"<<t<<":"<<n<<";"; return n;
        },[&](int n){++evaluated; std::cout<<"test:"<<n<<";"; return n<25;},
        {2026,8,5},[&](int n){
            ++shrinking; std::cout<<"shrink:"<<n<<";"; return std::array{0,n-1};
        },[&](int n){
            ++descriptions; assert(n==failed-2);
            std::cout<<"describe:"<<n<<";"; return std::to_string(n);
        },SourceLocation{"property_replay.cpp","failure",52,6});
        assert(!passed && generated==3 && evaluated==8 && shrinking==3 && descriptions==1);
    },SourceLocation::current(),{"property"}));
}
}
int main(int argc,char** argv) {
    Registry tests; register_cases(tests);
    if(argc>1) return run_main(tests,argc,argv,std::cout,std::cerr);
    RunOptions options; options.capture_output=true; options.repeat=2;
    const auto actual=Runner{}.run(tests,options);
    assert(actual.selected==2 && actual.passed==2 && actual.failed==2 && actual.tests.size()==4);
    assert(actual.tests[0].info.name=="generated" && actual.tests[1].info.name=="shrinking");
    for(std::size_t i=0;i<2;++i) {
        const auto& a=actual.tests[i]; const auto& b=actual.tests[i+2];
        assert(a.output->stdout_bytes==b.output->stdout_bytes);
        assert(a.events.size()==1 && b.events.size()==1);
        assert(a.events[0].message==b.events[0].message && a.events[0].passed==b.events[0].passed);
    }
    assert(actual.tests[0].events[0].passed && !actual.tests[1].events[0].passed);
    const auto& failure=actual.tests[1].events[0];
    assert(failure.expression=="property" && failure.source.line==52 && !failure.fatal);
    assert(failure.message.starts_with("seed=2026 trial=2 shrink_attempts=5 counterexample="));
    std::cout<<"actual deterministic generated trials, bounded shrink predicate and repeated Context outcomes\n";
}
