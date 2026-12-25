// SPDX-License-Identifier: Apache-2.0
#include <iostream>
#include <memory>
#include <string>
#include <vector>
import cx.test;
namespace {
using namespace cx::test;
struct Owned final:Fixture {
    std::string& trace; char id;
    Owned(std::string& t,char i):trace(t),id(i){trace+="C";trace+=id;}
    ~Owned() override {trace+="D";trace+=id;}
    void set_up(Context&) override {trace+="S";trace+=id;}
    void body(Context&) override {trace+="B";trace+=id;}
    void tear_down(Context&) override {trace+="T";trace+=id;}
};
void factory_failure(Context& c) {
    for(int mode=0;mode<6;++mode) {
        Registry inner;
        std::string trace;
        auto factory=[&](char id,bool fail)->FixtureFactory{
            return [&,id,fail] {
                auto object=std::make_unique<Owned>(trace,id);
                if(fail)current_context().fail("factory rejected");
                return object;
            };
        };
        if(mode==0 || mode==3){
            c.require(inner.add({{"fixture","ordinary",{},SourceLocation::current(),{}},
                factory('1',mode==0)}),"register ordinary");
        } else if(mode==1 || mode==4) {
            c.require(inner.add({{"fixture","composed",{},SourceLocation::current(),{}},
                scoped_fixture({factory('1',false),factory('2',false),factory('3',mode==1),factory('4',false)})}),"register composite");
        } else {
            std::vector<ParameterCase<int>> cases;
            cases.emplace_back("first",7);
            c.require(add_parameterized<int>(inner,"fixture","parameter",std::move(cases),
                [&](Context&,const int& value){trace+="P";trace+=std::to_string(value);},
                SourceLocation::current(),{},factory('1',mode==2)),"register parameterized");
        }
        auto result=Runner{}.run(inner);
        c.require(result.tests.size()==1 && !result.cancelled,"ordinary actual run");
        const auto& row=result.tests[0];
        if(mode==3){
            c.check(result.ok() && trace=="C1S1B1T1D1","full ordinary lifecycle");
        } else if(mode==4) {
            c.check(result.ok() && trace=="C1S1C2S2C3S3C4S4T4T3T2T1D4D3D2D1","normal composite lifecycle");
        } else if(mode==5) {
            c.check(result.ok() && trace=="C1S1P7T1D1","normal parameterized lifecycle");
        } else {
            c.check(result.failed==1 && result.exit_code()==1 && row.events.size()==1,"preserve one real failure");
            c.check(row.events[0].kind==EventKind::assertion && row.events[0].message=="factory rejected" && !row.events[0].fatal,"actual nonfatal factory event preserved");
            if(mode==0) c.check(trace=="C1D1" && row.events[0].phase==Phase::construction && !row.setup_started && !row.teardown_started,"ordinary no hooks");
            if(mode==1) c.check(trace=="C1S1C2S2C3D3T2T1D2D1" && row.events[0].phase==Phase::setup && row.setup_completed && row.teardown_completed && !row.body_started,"failed child released before reverse earlier cleanup");
            if(mode==2) c.check(trace=="C1D1" && row.events[0].phase==Phase::body && row.body_completed,"parameter body not entered; outer wrapper completed and cleaned");
        }
        std::cout<<format_report(result,ReportFormat::json)<<"\nTRACE:"<<trace<<'\n';
    }
}
}
int main(int argc,char** argv) {
    Registry tests;
    if(!tests.add_function("runner","factory-failure",factory_failure))return 2;
    return run_main(tests,argc,argv,std::cout,std::cerr);
}
