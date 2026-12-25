// SPDX-License-Identifier: Apache-2.0
#include <iostream>
#include <memory>
#include <stop_token>
#include <stdexcept>
#include <string>
import cx.test;
namespace {
using namespace cx::test;
struct Owned final:Fixture {
    std::string& trace;
    explicit Owned(std::string& t):trace(t){trace+="C";}
    ~Owned() override {trace+="D";}
    void set_up(Context&) override {trace+="S";}
    void body(Context&) override {trace+="B";}
    void tear_down(Context&) override {trace+="T";}
};
void construction_stop(Context& c) {
    for(int mode=0;mode<5;++mode) {
        Registry inner;
        std::stop_source source; std::string trace;
        c.require(inner.add({{"fixture","a",{},SourceLocation::current(),{}},[&]()->std::unique_ptr<Fixture>{
            auto value=std::make_unique<Owned>(trace);
            if(mode!=4)source.request_stop();
            if(mode==1)current_context().fail("factory nonfatal");
            if(mode==2)throw std::runtime_error("factory exception");
            if(mode==3)current_context().skip("factory explicit skip");
            return value;
        }}),"register owned fixture");
        c.require(inner.add_function("fixture","b",[&](Context&){trace+="L";}),"later test");
        RunOptions options; options.stop=source.get_token();
        auto result=Runner{}.run(inner,options);
        if(mode==4) {
            c.check(result.ok() && result.passed==2 && trace=="CSBTDL","normal construction→setup/body/teardown/destruction then later");
        } else {
            c.require(result.cancelled && result.exit_code()==2 && result.tests.size()==1 && result.selected==2,"actual cancelled first fixture only");
            const auto& test=result.tests.front();
            c.check(trace=="CD","constructed owned resource destroyed, no setup/body/teardown or later");
            c.check(!test.setup_started && !test.setup_completed && !test.body_started && !test.body_completed && !test.teardown_started && !test.teardown_completed,"all unentered hook flags false");
            c.require(test.events.size()==1 && test.events[0].phase==Phase::construction,"one actual construction event");
            if(mode==0)c.check(test.status==Status::skipped && test.events[0].message=="test cancelled after construction","explicit cancellation skip");
            if(mode==1)c.check(test.status==Status::failed && test.events[0].message=="factory nonfatal","real nonfatal preserved");
            if(mode==2)c.check(test.status==Status::failed && test.events[0].kind==EventKind::exception,"real factory exception preserved");
            if(mode==3)c.check(test.status==Status::skipped && test.events[0].message=="factory explicit skip","explicit skip preserved");
        }
        std::cout<<format_report(result,ReportFormat::json)<<"\nTRACE:"<<trace<<'\n';
    }
}
}
int main(int argc,char** argv) {
    Registry tests;
    if(!tests.add_function("runner","construction-stop",construction_stop))return 2;
    return run_main(tests,argc,argv,std::cout,std::cerr);
}
