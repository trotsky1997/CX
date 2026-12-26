// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "cx.hpp"
#include "ready.hpp"
#include <set>
namespace cx {
// Internal adapter for the actual S23 resolved package action graph. It
// translates selected action IDs into bounded scheduler indices and appends
// the independently performed final link. No second package resolution.
struct PackageSchedule {
    Strings ids;
    std::vector<std::vector<size_t>> needs;
    template<class Action>
    void run(int jobs,Action action,DispatchReport& report)const {
        (void)dispatch_graph(needs,jobs,action,&report);
    }
    Json data(const DispatchReport& report)const {
        if(report.actions.size()!=ids.size()||report.plannedActions!=ids.size())
            fail("graph","package schedule has no completed dispatch observation");
        auto time=[](int64_t v)->Json{return v<0?Json(nullptr):Json(v);};
        auto ordinal=[](size_t v)->Json{return v?Json(v):Json(nullptr);};
        auto state=[](DispatchState value)->const char* {
            switch(value) {
            case DispatchState::pending:return "pending";
            case DispatchState::ready:return "ready";
            case DispatchState::running:return "running";
            case DispatchState::succeeded:return "succeeded";
            case DispatchState::failed:return "failed";
            case DispatchState::skipped:return "skipped";
            }
            return "unknown";
        };
        Json actions=Json::array();
        for(size_t i=0;i<ids.size();++i) {
            Strings prerequisites;
            for(auto parent:needs[i])prerequisites.push_back(ids.at(parent));
            const auto& row=report.actions[i];
            actions.push_back({{"id",ids[i]},{"kind",ids[i].starts_with("link/")?"link":"product"},
                {"needs",prerequisites},{"status",state(row.state)},{"readyUs",time(row.ready)},
                {"startUs",time(row.started)},{"finishUs",time(row.finished)},
                {"startOrdinal",ordinal(row.startOrdinal)},{"finishOrdinal",ordinal(row.finishOrdinal)}});
        }
        const bool success=!report.runtimeFailed&&!report.failed&&report.succeeded==ids.size();
        return {{"schema","cx-native-package-schedule/1"},{"status",success?"succeeded":"failed"},
            {"actions",actions},{"plannedActions",report.plannedActions},{"dependencyEdges",report.dependencyEdges},
            {"requestedJobs",report.requestedJobs},{"effectiveJobs",report.effectiveJobs},
            {"workerLoops",report.workerLoops},{"peakActive",report.peakActive},
            {"started",report.started},{"succeeded",report.succeeded},{"failed",report.failed},
            {"skipped",report.skipped},{"readyPushes",report.readyPushes},{"readyPops",report.readyPops},
            {"elapsedUs",report.elapsedUs},{"failureObservedUs",time(report.failureObservedUs)},
            {"failureOrdinal",ordinal(report.failureOrdinal)},{"runtimeFailed",report.runtimeFailed}};
    }
};
inline PackageSchedule make_package_schedule(const Json& graph,const string& link_id,const string& root_product) {
    if(!graph.is_object()||graph.value("schema",string{})!="cx-package-action-graph/1"||
       graph.value("status",string{})!="resolved")
        fail("graph","package scheduling requires a resolved selected action graph");
    PackageSchedule schedule;
    std::map<string,size_t> positions;
    try {
        const auto& rows=graph.at("actions");
        const auto& order=graph.at("order");
        const auto& roots=graph.at("roots");
        if(!rows.is_array()||rows.empty()||rows.size()>4096||!order.is_array()||
           rows.size()!=order.size()||!roots.is_array()||roots.size()!=1||
           !roots[0].is_string()||roots[0].get<string>()!=root_product||!root_product.starts_with("product/")||
           link_id!="link/"+root_product.substr(8))
            fail("graph","package scheduling requires one valid selected root and at most 4096 products");
        schedule.ids.reserve(rows.size()+1);
        schedule.needs.reserve(rows.size()+1);
        for(const auto& row:rows) {
            const auto id=row.at("id").get<string>();
            if(!id.starts_with("product/")||id.size()<=8||!order[schedule.ids.size()].is_string()||id!=order[schedule.ids.size()].get<string>()||
               id!="product/"+row.at("package").get<string>()||!positions.emplace(id,schedule.ids.size()).second)
                fail("graph","invalid selected package product: "+id);
            schedule.ids.push_back(id);
        }
        if(!positions.contains(root_product))fail("graph","package schedule lacks its selected root");
        size_t edges=0;
        for(size_t i=0;i<rows.size();++i) {
            const auto& prerequisites=rows[i].at("needs");
            if(!prerequisites.is_array()||prerequisites.size()>65536-edges)
                fail("graph","package schedule edge budget exceeded (65536)");
            edges+=prerequisites.size();
            std::vector<size_t> needs;
            std::set<size_t> unique;
            for(const auto& need:prerequisites) {
                if(!need.is_string()||!positions.contains(need.get<string>()))
                    fail("graph","package action has an unknown prerequisite");
                size_t provider=positions.at(need.get<string>());
                if(provider>=i||!unique.insert(provider).second)
                    fail("graph","package action prerequisite is not unique and provider-first");
                needs.push_back(provider);
            }
            schedule.needs.push_back(std::move(needs));
        }
        // Verify the scheduled set is exactly the selected root's closure.
        // This is cheap index reachability, not a resolver replay.
        std::vector<bool> reachable(rows.size(),false);
        std::vector<size_t> queue{positions.at(root_product)};
        reachable[queue.front()]=true;
        for(size_t n=0;n<queue.size();++n)
            for(auto dep:schedule.needs[queue[n]])if(!reachable[dep]) {
                reachable[dep]=true;
                queue.push_back(dep);
            }
        if(queue.size()!=rows.size())fail("graph","package schedule includes an unselected product");
        schedule.ids.push_back(link_id);
        schedule.needs.push_back({positions.at(root_product)});
    } catch(const Json::exception&) {
        fail("graph","malformed selected package schedule graph");
    }
    return schedule;
}
} // namespace cx
