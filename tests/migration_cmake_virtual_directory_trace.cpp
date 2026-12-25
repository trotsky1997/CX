// SPDX-License-Identifier: Apache-2.0
#include "migration_ir.hpp"
#include <cassert>
#include <chrono>
using namespace cx;
using namespace cx::migration;
int main() {
    auto root=fs::temp_directory_path()/path("cx-migration-virtual-trace-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    assert(fs::create_directory(root));
    struct Cleanup{Path root;~Cleanup(){std::error_code e;fs::remove_all(root,e);}} cleanup{root};
    const auto src=root/"original", stage=root/"candidate";
    assert(fs::create_directory(src)); assert(fs::create_directory(stage));
    Options opt; opt.arg="cmake"; Context ctx(src,opt); Location at{"CMakeLists.txt",9,1};
    auto graphs=evaluate_profiles(ctx,{"Debug","Release"},[&](const string& profile){
        const auto other=profile=="Debug"?"Release":"Debug";
        assert(!ctx.available(src/path("cx-generated/"+string(other)+"/empty"),at,true));
        const auto dir="cx-generated/"+profile+"/empty";
        ctx.make_directory(src/path(dir),at);
        Target target;target.name="probe";target.kind="app";target.output="probe";target.origin=at;
        target.units={{"main.cpp",at,{},false}};
        assert(ctx.available(src/path(dir),at,true));
        target.common.includes={ctx.file(src,dir,at,true)};
        Graph graph;graph.profile=profile;graph.roots={"probe"};graph.targets.emplace("probe",target);
        return graph;
    });
    const std::set<string> expected={"cx-generated/Debug/empty","cx-generated/Release/empty"};
    assert(ctx.virtual_directories==expected && ctx.generated.empty() && !fs::exists(src/"cx-generated"));
    for(const auto& graph:graphs)
        assert(graph.data().at("targets").at(0).at("config").at("native").at("common").at("includes")==
               Json::array({"cx-generated/"+graph.profile+"/empty"}));
    Json probes=Json::object();
    const auto events=materialize_candidate_directories(src,stage,expected,{},probes,ctx.virtual_directories);
    assert(events==Json::array({
        Json{{"path","cx-generated/Debug/empty"},{"outcome","created-generated"}},
        Json{{"path","cx-generated/Release/empty"},{"outcome","created-generated"}}
    }));
    for(const auto& dir:expected)
        assert(fs::is_directory(stage/path(dir)) && fs::is_empty(stage/path(dir)));
    assert(probes.empty() && !fs::exists(src/"cx-generated"));
}
