// SPDX-License-Identifier: Apache-2.0
#include "cx/test/fixture_hooks.hpp"
#include "cx/test/report.hpp"
#include "cx/test/runner_main.hpp"
#include <cassert>
#include <iostream>
#include <memory>
#include <stdexcept>
#include <string>
using namespace cx::test;
namespace {
struct Counts { int begun=0,ended=0,live=0; };
struct Traced final : Fixture {
    Counts& counts; std::string mode; int value=0; bool cleanup_error=false;
    Traced(Counts& c,std::string m):counts(c),mode(std::move(m)) {
        assert(counts.live==0); ++counts.live;
        std::cout<<"instance="<<++counts.begun<<";construct;";
    }
    ~Traced() override { --counts.live; ++counts.ended; std::cout<<"destroy;"; }
    void set_up(Context& ctx) override {
        std::cout<<"setup;"; ctx.check(value==0,"fresh state"); value=7;
        if(mode=="setup-skip") ctx.skip("setup unavailable");
    }
    void body(Context& ctx) override {
        assert(mode!="inner");
        std::cout<<"body;"; ctx.check(value==7,"initialized state"); value=9;
        if(mode=="body-exception") throw std::runtime_error("ordinary body");
    }
    void tear_down(Context& ctx) override {
        std::cout<<"teardown;";
        if(mode=="teardown-failure") ctx.require(false,"ordinary cleanup");
        if(cleanup_error) throw std::runtime_error("scoped cleanup failure");
    }
};
struct Parameter {
    std::unique_ptr<int> value;
    std::string mode;
};
void fixtures(Registry& tests,Counts& counts) {
    for(const std::string mode:{"pass","setup-skip","body-exception","teardown-failure"}) {
        assert(tests.add({{"ordinary",mode,{},SourceLocation::current(),{}},
                          [&,mode]{ return std::make_unique<Traced>(counts,mode); }}));
    }
    assert(tests.add({{"ordinary","construction-exception",{},SourceLocation::current(),{}},
        []()->std::unique_ptr<Fixture>{std::cout<<"factory-throw;"; throw std::runtime_error("ordinary construction");}}));
    std::vector<ParameterCase<Parameter>> cases;
    cases.emplace_back("pass / 42",Parameter{std::make_unique<int>(42),"pass"});
    cases.emplace_back("skip / 43",Parameter{std::make_unique<int>(43),"skip"});
    cases.emplace_back("fail / 44",Parameter{std::make_unique<int>(44),"fail"});
    assert(add_scoped_parameterized<Parameter>(tests,"parameter","owned",std::move(cases),
        [&]{return std::make_unique<Traced>(counts,"inner");},
        [](Context& ctx,Fixture& fixture,const Parameter& parameter) {
            auto& actual=static_cast<Traced&>(fixture);
            assert(parameter.value);
            std::cout<<"body;param="<<*parameter.value<<";";
            ctx.check(actual.value==7,"fresh scoped fixture state");
            actual.value=9;
            if(parameter.mode=="skip") ctx.skip("parameter unavailable");
            if(parameter.mode=="fail") {
                actual.cleanup_error=true;
                throw std::runtime_error("scoped body failure");
            }
        },SourceLocation::current(),{"param"}));
}
}
int main(int argc,char** argv) {
    Counts counts; Registry tests; fixtures(tests,counts);
    const bool snapshot=argc==2 && std::string(argv[1])=="--fixture-snapshot";
    if(argc>1 && !snapshot) return run_main(tests,argc,argv,std::cout,std::cerr);
    assert(counts.begun==0 && tests.list().size()==8);
    RunOptions options; options.repeat=2; options.capture_output=true;
    const auto actual=Runner{}.run(tests,options);
    assert(actual.selected==8 && actual.tests.size()==16 && actual.passed==4 && actual.failed==8 && actual.skipped==4);
    assert(counts.begun==14 && counts.ended==14 && counts.live==0);
    for(const auto& row:actual.tests) {
        const auto& output=row.output->stdout_bytes;
        if(row.info.name=="construction-exception") {
            assert(output=="factory-throw;" && !row.setup_started && !row.teardown_started);
            assert(row.events[0].phase==Phase::construction && row.events[0].kind==EventKind::exception);
        } else {
            assert(output.starts_with("instance=") && output.find(";construct;setup;")!=std::string::npos);
            assert(output.ends_with("teardown;destroy;"));
            if(row.info.name=="setup-skip")
                assert(!row.body_started && !row.setup_completed && row.teardown_completed && output.find("body;")==std::string::npos);
            else if(row.info.name=="teardown-failure") assert(!row.teardown_completed && row.events.back().phase==Phase::teardown);
            else if(row.info.name=="body-exception") assert(!row.body_completed && row.events.back().phase==Phase::body);
            else if(row.info.suite=="parameter" && row.info.name.ends_with("fail / 44")) {
                assert(output.find("param=44;")!=std::string::npos && row.events.size()>=2);
                assert(row.events[row.events.size()-2].message.find("scoped body failure")!=std::string::npos);
                assert(row.events.back().message.find("scoped cleanup failure")!=std::string::npos);
            }
        }
    }
    if(snapshot) {
        std::cout<<"fixture-counts="<<counts.begun<<","<<counts.ended<<","<<counts.live<<"\n---JSON---\n"
                 <<format_report(actual,ReportFormat::json);
        return actual.exit_code();
    }
    std::cout<<"actual 16 ordinary/parameterized repeat invocations, 14 fresh constructed/destroyed, failure/skip cleanup\n";
}
