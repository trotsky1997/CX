// SPDX-License-Identifier: Apache-2.0
#include <iostream>
#include <memory>
#include <stop_token>
#include <string>
#include <vector>
import cx.test;
namespace {
using namespace cx::test;
struct CancelSetup final:Fixture {
    std::stop_source& source;
    std::string& trace;
    int mode;
    CancelSetup(std::stop_source& s,std::string& t,int m):source(s),trace(t),mode(m){trace+="C";}
    ~CancelSetup() override {trace+="D";}
    void set_up(Context& c) override {
        trace+="S";
        source.request_stop();
        if(mode==1)c.fail("setup failure");
        if(mode==2)c.skip("fixture requested skip");
    }
    void body(Context&) override {trace+="B";}
    void tear_down(Context& c) override {
        trace+="T";
        if(mode==3)c.fail("cleanup failure");
    }
};
void stop_fixture(Context& c) {
    for(int mode=0; mode<4; ++mode) {
        Registry inner;
        std::stop_source source;
        std::string trace;
        c.require(inner.add({{"fixture","a",{},SourceLocation::current(),{}},
            [&]{return std::make_unique<CancelSetup>(source,trace,mode);}}),"register actual fixture");
        c.require(inner.add_function("fixture","b",[&](Context&){trace+="L";}),"register subsequent fixture");
        RunOptions options;
        options.stop=source.get_token();
        auto result=Runner{}.run(inner,options);
        c.require(result.cancelled && result.exit_code()==2 && result.selected==2 && result.tests.size()==1,"cancelled run preserves actual invocation only");
        const auto& row=result.tests.front();
        c.check(trace=="CSTD","construction/setup/teardown/destruction, no body or later fixture");
        c.check(row.setup_started && row.teardown_started && row.teardown_completed && !row.body_started && !row.body_completed,"actual lifecycle flags");
        c.check(row.setup_completed==(mode!=2),"explicit setup skip reports incomplete setup");
        if(mode==1 || mode==3) c.check(result.failed==1 && row.status==Status::failed,"actual failure wins");
        else c.check(result.skipped==1 && row.status==Status::skipped,"actual interrupted started test is skipped");
        if(mode==1) c.check(row.events.size()==1 && row.events[0].phase==Phase::setup && row.events[0].message=="setup failure","existing setup failure retained");
        if(mode==2) c.check(row.events.size()==1 && row.events[0].message=="fixture requested skip","existing skip retained");
        if(mode==0 || mode==3) c.check(row.events[0].kind==EventKind::skip && row.events[0].phase==Phase::setup && row.events[0].message=="test cancelled after setup","cancelled setup explicit event without false body");
        if(mode==3) c.check(row.events.size()==2 && row.events[1].phase==Phase::teardown && row.events[1].message=="cleanup failure","cleanup failure after cancellation preserved");
        std::cout<<format_report(result,ReportFormat::json)<<"\nTRACE:"<<trace<<'\n';
    }
    Registry pre;
    std::stop_source source;
    source.request_stop();
    c.require(pre.add_function("fixture","never",[](Context&){throw 7;}),"register pre-cancel");
    RunOptions options; options.stop=source.get_token();
    auto result=Runner{}.run(pre,options);
    c.check(result.cancelled && result.exit_code()==2 && result.tests.empty() && result.skipped==0 && result.passed==0,"never-started jobs gain no phantom skip");
    std::cout<<format_report(result,ReportFormat::json)<<"\nTRACE:none\n";
}
}
int main(int argc,char** argv) {
    Registry tests;
    if(!tests.add_function("runner","setup-stop",stop_fixture))return 2;
    return run_main(tests,argc,argv,std::cout,std::cerr);
}
