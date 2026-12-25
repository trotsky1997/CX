// SPDX-License-Identifier: Apache-2.0
#include <iostream>
#include <memory>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>
import cx.test;
namespace {
using namespace cx::test;
struct FixtureTrace final:Fixture {
    std::string& trace;
    explicit FixtureTrace(std::string& t):trace(t){trace+="C";std::cout<<"C";}
    ~FixtureTrace() override {trace+="D";std::cout<<"D";}
    void set_up(Context&) override {trace+="S";std::cout<<"S";}
    void body(Context& c) override {trace+="B";std::cout<<"B";std::cerr<<"body err";c.fail("actual fixture body failure");}
    void tear_down(Context&) override {trace+="T";std::cout<<"T";}
};
struct Listener final:EventListener {
    std::string mode;
    std::vector<std::string> calls;
    bool outside=true;
    std::streambuf* out=std::cout.rdbuf();
    std::streambuf* err=std::cerr.rdbuf();
    std::streambuf* log=std::clog.rdbuf();
    explicit Listener(std::string m):mode(std::move(m)){}
    void notice(std::string_view kind,const TestInfo& info){
        outside &= !active_context() && std::cout.rdbuf()==out && std::cerr.rdbuf()==err && std::clog.rdbuf()==log;
        calls.push_back(std::string(kind)+":"+info.id);
        if(mode==kind)throw std::runtime_error("listener "+mode);
    }
    void on_start(const TestInfo& info,std::size_t) override {notice("start",info);}
    void on_failure(const TestInfo& info,std::size_t,const Event&) override {notice("failure",info);}
    void on_end(const TestResult& result) override {notice("end",result.info);}
};
int fixture(std::string mode){
    Registry tests;
    std::string trace;
    if(!tests.add({{"listener","a",{},SourceLocation::current(),{}},[&]{return std::make_unique<FixtureTrace>(trace);}}) ||
        !tests.add_function("listener","b",[&](Context& c){trace+="L";c.check(true,"actual later pass");}))return 3;
    Listener listener(mode);
    RunOptions options; options.capture_output=true;
    const auto result=run_with_listener(tests,listener,options);
    if(!listener.outside || active_context() || std::cout.rdbuf()!=listener.out ||
        std::cerr.rdbuf()!=listener.err || std::clog.rdbuf()!=listener.log || result.selected!=2)return 3;
    if(mode=="ordinary"){
        const std::vector<std::string> expected{"start:listener/a","failure:listener/a","end:listener/a","start:listener/b","end:listener/b"};
        if(result.exit_code()!=1 || result.tests.size()!=2 || trace!="CSBTDL" || listener.calls!=expected)return 3;
    } else {
        if(result.exit_code()!=2 || result.error!="cx-test runner could not complete: listener "+mode || result.cancelled)return 3;
        const bool before=mode=="start";
        if(before ? !result.tests.empty() || !trace.empty() : result.tests.size()!=1 || trace!="CSBTD")return 3;
        std::vector<std::string> expected{"start:listener/a"};
        if(!before)expected.push_back("failure:listener/a");
        if(mode=="end")expected.push_back("end:listener/a");
        if(listener.calls!=expected)return 3;
    }
    if(!result.tests.empty()){
        const auto& row=result.tests[0];
        if(row.status!=Status::failed || !row.teardown_completed || !row.output ||
            row.output->stdout_bytes!="CSBTD" || row.output->stderr_bytes!="body err" ||
            row.events.size()!=1 || row.events[0].message!="actual fixture body failure")return 3;
    }
    std::cout<<"TRACE:"<<trace<<"\n";
    for(const auto& call:listener.calls)std::cout<<call<<'\n';
    std::cout<<"RESTORED:"<<listener.outside<<"\nJSON-BEGIN\n"<<format_report(result,ReportFormat::json);
    return result.exit_code();
}
void native_contract(Context& c) {
    // The independent fixture invokes run_with_listener outside the outer
    // captured native runner; this ordinary unit only validates registration.
    Registry inner;
    c.require(inner.add_function("listener","a",[](Context&){}),"first unit registration");
    c.require(inner.add_function("listener","b",[](Context&){}),"second unit registration");
    c.check(inner.list().size()==2,"registered ordinary identities");
}
}
int main(int argc,char** argv){
    if(argc==3 && std::string_view(argv[1])=="--fixture-listener")return fixture(argv[2]);
    Registry tests;
    if(!tests.add_function("runner","listener-error",native_contract))return 3;
    return run_main(tests,argc,argv,std::cout,std::cerr);
}
