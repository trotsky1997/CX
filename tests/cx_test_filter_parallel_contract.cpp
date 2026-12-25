// SPDX-License-Identifier: Apache-2.0
#include <atomic>
#include <chrono>
#include <iostream>
#include <stop_token>
#include <string>
#include <string_view>
#include <thread>
#include <vector>
import cx.test.filter;
import cx.test.parallel;

namespace {
using namespace cx::test;
void emit(const RunResult& result) { std::cout<<format_report(result,ReportFormat::json)<<"\n"; }
void selection_budget(Context& c) {
    Registry local; std::atomic<unsigned> calls{0}, excluded{0};
    for(const std::string name:{"beta","alpha-2","alpha-1","alpha-blocked"}) {
        const bool blocked=name=="alpha-blocked" || name=="beta";
        c.require(local.add_function("selector",name,[&,name,blocked](Context& x){
            ++calls; if(blocked) ++excluded;
            x.check(!blocked,name);
        },SourceLocation::current(),{name=="alpha-blocked"?"blocked":"unit"}),"registered body");
    }
    Filter filter;
    filter.add(RegexRule{FilterAction::include,RegexScope::any,"^alpha-.*$",true,false});
    filter.add(FilterRule{FilterAction::exclude,FilterField::tag,"blocked"});
    c.check(filter.diagnostics().empty() && filter.select(local.list()).size()==2 && calls==0,"selection has no execution");
    RunOptions options; options.filter=[&](const TestInfo& i){return filter.matches(i);};
    options.seed=0; options.repeat=2; options.max_invocations=3;
    auto rejected=ParallelRunner(2).run(local,options);
    c.check(rejected.exit_code()==2 && rejected.tests.empty() && calls==0,"preflight rejects excess before bodies");
    options.max_invocations=4;
    auto first=ParallelRunner(2).run(local,options);
    auto second=ParallelRunner(2).run(local,options);
    auto serial=Runner{}.run(local,options);
    c.check(first.passed==4 && second.passed==4 && serial.passed==4 && calls==12 && excluded==0,"actual filtered repeat count");
    std::cout<<"calls="<<calls<<";excluded="<<excluded<<"\n";
    emit(rejected); emit(first); emit(second); emit(serial);
}
void cancellation_fail_fast(Context& c) {
    Registry local;
    std::stop_source source;
    std::atomic<unsigned> entered{0}, departed{0}, late{0};
    auto rendezvous=[&](Context& x){
        ++entered;
        auto deadline=std::chrono::steady_clock::now()+std::chrono::seconds(5);
        while(entered.load()<2 && std::chrono::steady_clock::now()<deadline) std::this_thread::yield();
        x.require(entered==2,"two workers entered");
    };
    c.require(local.add_function("cancel","a",[&](Context& x){
        rendezvous(x); x.check(source.request_stop(),"stop requested");
        x.check(x.stop_requested(),"requester sees stop"); ++departed;
    }),"registered requester");
    c.require(local.add_function("cancel","b",[&](Context& x){
        rendezvous(x);
        auto deadline=std::chrono::steady_clock::now()+std::chrono::seconds(5);
        while(!x.stop_requested() && std::chrono::steady_clock::now()<deadline) std::this_thread::yield();
        x.check(x.stop_requested(),"peer sees stop"); ++departed;
    }),"registered peer");
    for(const char* name:{"c","d"}) c.require(local.add_function("cancel",name,[&](Context&){++late;}),"registered later");
    RunOptions stop; stop.stop=source.get_token(); stop.max_invocations=4;
    auto cancelled=ParallelRunner(2).run(local,stop);
    c.check(cancelled.cancelled && cancelled.exit_code()==2 && cancelled.passed==2 &&
        entered==2 && departed==2 && late==0,"active two joined no later dispatch");
    Registry fail;
    std::atomic<unsigned> later{0};
    c.require(fail.add_function("fail-fast","a",[](Context& x){x.check(false,"expected failure");}),"registered failing body");
    c.require(fail.add_function("fail-fast","b",[&](Context&){++later;}),"registered later body");
    RunOptions ff; ff.fail_fast=true; ff.repeat=2;
    auto serial=Runner{}.run(fail,ff);
    auto parallel=ParallelRunner(1).run(fail,ff);
    c.check(serial.failed==1&&parallel.failed==1 && serial.tests.size()==1 && parallel.tests.size()==1 && later==0,"fail-fast no later invocation");
    std::cout<<"entered="<<entered<<";departed="<<departed<<";late="<<late<<";later="<<later<<"\n";
    emit(cancelled); emit(serial); emit(parallel);
}
}
int main(int argc,char** argv) {
    Registry tests;
    if(!tests.add_function("imported","selection_budget",selection_budget)||
       !tests.add_function("imported","cancellation_fail_fast",cancellation_fail_fast)) return 2;
    return run_main(tests,argc,argv,std::cout,std::cerr);
}
