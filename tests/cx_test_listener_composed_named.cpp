// SPDX-License-Identifier: Apache-2.0
#include "cx/test/scoped_fixture.hpp"
#include "cx/test/named_cases.hpp"
#include "cx/test/event_listener.hpp"
#include "cx/test/report.hpp"
#include <cassert>
#include <iostream>
#include <memory>
#include <stdexcept>
#include <string>
#include <vector>
using namespace cx::test;
namespace {
struct State {
    std::vector<std::string> live;
    int created=0,destroyed=0;
    std::string mode;
};
struct Child final : Fixture {
    State& state; std::string name; bool setup_fail;
    Child(State& s,std::string n,bool f):state(s),name(std::move(n)),setup_fail(f) {
        state.live.push_back(name); ++state.created; std::cout<<"construct:"<<name<<';';
    }
    ~Child() override {
        assert(!state.live.empty() && state.live.back()==name);
        state.live.pop_back(); ++state.destroyed; std::cout<<"destroy:"<<name<<';';
    }
    void set_up(Context& ctx) override {
        std::cout<<"setup:"<<name<<';';
        if(setup_fail) ctx.check(false,"partial resource setup");
    }
    void body(Context&) override { assert(false && "composed child body is not invoked"); }
    void tear_down(Context&) override {
        std::cout<<"tear:"<<name<<';';
        if(name=="B" && state.mode=="fail") throw std::runtime_error("named resource B cleanup");
    }
};
FixtureFactory child(State& s,const std::string& name,bool failure=false) {
    return [&,name,failure]{ return std::make_unique<Child>(s,name,failure); };
}
struct Notice {
    std::string kind,id,message; std::size_t rep; std::uint32_t line=0;
};
struct Listener final : EventListener {
    State& state;
    std::streambuf* original=std::cout.rdbuf();
    std::vector<Notice> events;
    explicit Listener(State& s):state(s){}
    void check_state() {
        assert(state.live.empty() && !active_context() && std::cout.rdbuf()==original);
    }
    void on_start(const TestInfo& info,std::size_t repetition) override {
        check_state(); state.mode.clear(); events.push_back({"start",info.id,{},repetition});
    }
    void on_failure(const TestInfo& info,std::size_t repetition,const Event& event) override {
        check_state(); events.push_back({"failure",info.id,event.message.empty()?event.expression:event.message,repetition,event.source.line});
    }
    void on_end(const TestResult& result) override {
        check_state();
        const auto status=result.status==Status::passed?"passed":result.status==Status::failed?"failed":"skipped";
        events.push_back({"end",result.info.id,status,result.repetition});
        assert(result.output && result.output->stdout_bytes.ends_with("destroy:B;destroy:A;"));
    }
};
}
int main(int argc,char** argv) {
    const bool snapshot=argc==2 && std::string(argv[1])=="--fixture-snapshot";
    State state; Registry tests;
    std::vector<NamedCase<std::unique_ptr<int>>> values;
    values.emplace_back("pass input",std::make_unique<int>(11));
    values.emplace_back("fail input",std::make_unique<int>(22));
    values.emplace_back("skip input",std::make_unique<int>(33));
    const auto named=add_named_cases<std::unique_ptr<int>>(tests,"combined","named",std::move(values),
        [&](Context& ctx,const std::unique_ptr<int>& value) {
            assert(value); std::cout<<"body:"<<*value<<';';
            if(*value==22) { state.mode="fail"; ctx.check(false,"named body failure"); }
            if(*value==33) ctx.skip("named optional");
        },SourceLocation::current(),{"named"},scoped_fixture({child(state,"A"),child(state,"B")}));
    assert(named.ok() && named.registered==3);
    assert(tests.add({{"combined","partial",{},SourceLocation::current(),{}},
                     scoped_fixture({child(state,"A"),child(state,"B",true),child(state,"C")})}));
    Listener listener(state); RunOptions options; options.repeat=2; options.capture_output=true;
    const auto actual=run_with_listener(tests,listener,options);
    assert(actual.selected==4 && actual.tests.size()==8 && actual.passed==2 && actual.failed==4 && actual.skipped==2);
    assert(state.created==16 && state.destroyed==16 && state.live.empty());
    std::size_t index=0; int failures=0;
    for(const auto& row:actual.tests) {
        assert(listener.events.at(index).kind=="start" && listener.events.at(index).id==row.info.id &&
               listener.events.at(index++).rep==row.repetition);
        for(const auto& event:row.events) {
            if(event.kind!=EventKind::exception && !(event.kind==EventKind::assertion && !event.passed)) continue;
            ++failures;
            const auto& n=listener.events.at(index++);
            assert(n.kind=="failure" && n.id==row.info.id && n.rep==row.repetition &&
                   n.line==event.source.line && n.message==(event.message.empty()?event.expression:event.message));
        }
        const auto& end=listener.events.at(index++);
        assert(end.kind=="end" && end.id==row.info.id && end.rep==row.repetition);
        if(row.info.name=="partial") {
            assert(!row.body_started && row.events.size()==1 && row.events[0].phase==Phase::setup);
            assert(row.output->stdout_bytes=="construct:A;setup:A;construct:B;setup:B;tear:B;tear:A;destroy:B;destroy:A;");
        } else {
            assert(row.output->stdout_bytes.starts_with("construct:A;setup:A;construct:B;setup:B;body:"));
            if(row.info.name.ends_with("fail input")) assert(row.events.size()==2 && row.events[1].message.find("named resource B cleanup")!=std::string::npos);
        }
    }
    assert(index==listener.events.size() && failures==6);
    std::cout<<"resource-counts="<<state.created<<','<<state.destroyed<<','<<state.live.size()<<" failures="<<failures<<"\n";
    if(snapshot) {
        std::cout<<"---LISTENER---\n";
        for(const auto& notice:listener.events)
            std::cout<<notice.kind<<'|'<<notice.id<<'|'<<notice.rep<<'|'<<notice.line<<'|'<<notice.message<<'\n';
        std::cout<<"---JSON---\n"<<format_report(actual,ReportFormat::json);
        return actual.exit_code();
    }
}
