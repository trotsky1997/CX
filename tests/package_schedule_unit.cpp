// SPDX-License-Identifier: Apache-2.0
#include "package_schedule.hpp"
#include <atomic>
#include <cassert>
#include <chrono>
#include <condition_variable>
#include <iostream>
#include <mutex>

namespace {
using namespace cx;
Json graph() {
    return {{"schema","cx-package-action-graph/1"},{"status","resolved"},
        {"roots",Json::array({"product/app"})},
        {"order",Json::array({"product/a","product/b","product/app"})},
        {"actions",Json::array({
            {{"id","product/a"},{"package","a"},{"needs",Json::array()}},
            {{"id","product/b"},{"package","b"},{"needs",Json::array()}},
            {{"id","product/app"},{"package","app"},{"needs",Json::array({"product/a","product/b"})}}
        })}};
}
bool invalid(Json g) {
    try {(void)make_package_schedule(g,"link/app","product/app");}
    catch(const internal::Failure& e) {return e.code=="graph";}
    return false;
}
}
int main() {
    using namespace cx;
    auto schedule=make_package_schedule(graph(),"link/app","product/app");
    assert(schedule.ids.size()==4 && schedule.needs.back()==std::vector<size_t>{2});
    DispatchReport report;
    std::atomic<bool> a=false,b=false,app=false,link=false;
    schedule.run(2,[&](size_t index) {
        if(index==0)a=true;
        else if(index==1)b=true;
        else if(index==2){assert(a&&b);app=true;}
        else{assert(app);link=true;}
    },report);
    assert(a&&b&&app&&link);
    assert(report.started==4&&report.succeeded==4&&report.failed==0&&report.skipped==0);
    assert(report.dependencyEdges==3&&report.readyPops==4&&report.readyPushes==4&&
           report.effectiveJobs==2&&report.peakActive>=1&&report.peakActive<=2);
    auto json=schedule.data(report);
    assert(json.at("schema")=="cx-native-package-schedule/1"&&json.at("status")=="succeeded");
    assert(json.at("failureObservedUs").is_null());
    for(size_t i=0;i<schedule.needs.size();++i)for(auto parent:schedule.needs[i])
        assert(report.actions[parent].finishOrdinal<report.actions[i].startOrdinal);
    // Exactly two actual callbacks enter. One fails while the other is
    // active; both complete before report publication. This rendezvous is
    // a correctness unit, not a duration benchmark or artificial work load.
    std::mutex mutex;
    std::condition_variable entered;
    unsigned active=0;
    std::atomic<bool> finished_other=false,ran_consumer=false;
    bool failed=false;
    try {
        schedule.run(2,[&](size_t index) {
            if(index>=2){ran_consumer=true;return;}
            std::unique_lock lock(mutex);
            ++active;
            entered.notify_all();
            if(!entered.wait_for(lock,std::chrono::seconds(2),[&]{return active==2;}))
                throw std::runtime_error("fixture rendezvous failed");
            lock.unlock();
            if(index==0)throw std::runtime_error("fixture prerequisite failed");
            finished_other=true;
        },report);
    }catch(const std::runtime_error& e){failed=std::string(e.what())=="fixture prerequisite failed";}
    assert(failed&&finished_other&&!ran_consumer);
    assert(report.started==2&&report.succeeded==1&&report.failed==1&&report.skipped==2&&report.peakActive==2);
    json=schedule.data(report);
    assert(json.at("status")=="failed"&&json.at("failureOrdinal").is_number_unsigned());
    assert(report.actions[0].finishOrdinal==report.failureOrdinal&&report.failureObservedUs>=0);
    for(size_t i=2;i<4;++i) {
        assert(report.actions[i].state==DispatchState::skipped);
        assert(json.at("actions")[i].at("startUs").is_null()&&
               json.at("actions")[i].at("finishUs").is_null());
    }
    // Even an independent ready action cannot start after observed failure.
    try {
        schedule.run(1,[&](size_t index) {
            assert(index==0);
            throw std::runtime_error("serial fail");
        },report);
        assert(false);
    }catch(const std::runtime_error&) {}
    assert(report.started==1&&report.failed==1&&report.skipped==3&&report.peakActive==1);
    assert(report.actions[1].state==DispatchState::skipped&&report.actions[1].ready==0);
    assert(report.actions[1].started==-1&&report.readyPops==1);
    // Actual graph-adapter shape/closure validation, before dispatch.
    auto g=graph();g["status"]="blocked";assert(invalid(g));
    g=graph();g["actions"][2]["needs"].push_back("product/missing");assert(invalid(g));
    g=graph();g["actions"][2]["needs"].push_back("product/a");assert(invalid(g));
    g=graph();g["actions"][2]["needs"]=Json::array({"product/a"});assert(invalid(g));
    g=graph();g["actions"][0]["needs"]=Json::array({"product/app"});assert(invalid(g));
    bool refused=false;
    try {(void)dispatch_graph(std::vector<std::vector<size_t>>(4098),2,[](size_t){assert(false);},&report);}
    catch(const std::length_error&){refused=true;}
    assert(refused&&report.started==0);
    refused=false;
    try {(void)dispatch_graph(std::vector<std::vector<size_t>>{std::vector<size_t>(65538,0)},2,[](size_t){assert(false);},&report);}
    catch(const std::length_error&){refused=true;}
    assert(refused&&report.started==0);
    std::cout<<"CX_S24_PACKAGE_SCHEDULE_UNIT_PASS 12\n";
}
