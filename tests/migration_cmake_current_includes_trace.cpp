// SPDX-License-Identifier: Apache-2.0
#include "cmake_frontend.hpp"
#include <cassert>
#include <chrono>
using namespace cx;
using namespace cx::migration;
using namespace cx::migration::cmake;
int main() {
    const auto root=fs::temp_directory_path()/path("cx-migration-current-trace-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    assert(fs::create_directory(root));
    struct Cleanup{Path root;~Cleanup(){std::error_code e;fs::remove_all(root,e);}} cleanup{root};
    const auto source=root/"original",stage=root/"candidate";
    assert(fs::create_directory(source));assert(fs::create_directory(stage));assert(fs::create_directory(source/"child"));
    Options options; options.arg="cmake"; Context ctx(source,options);
    auto graphs=evaluate_profiles(ctx,{"Debug","Release"},[&](const string& profile) {
        Scope parent;parent.dir=source;parent.binary=source/path("cx-generated/"+profile);
        parent.put("CMAKE_INCLUDE_CURRENT_DIR","ON");
        Scope child=parent;child.dir=source/"child";child.binary=parent.binary/"child";
        Model a,b;a.name="root";a.dir=parent.dir;a.binary=parent.binary;
        b.name="child";b.dir=child.dir;b.binary=child.binary;
        a.at={"CMakeLists.txt",5,1};b.at={"child/CMakeLists.txt",2,1};
        std::map<string,Model> models={{"root",a},{"child",b}};
        capture_current_include_setting(child,models);capture_current_include_setting(parent,models);
        Graph graph;graph.profile=profile;graph.roots={"root","child"};
        for(const auto& [name,model]:models) {
            Target target;target.name=name;target.kind="app";target.output=name;target.origin=model.at;
            target.units={{name=="root"?"main.cpp":"child/main.cpp",model.at,{},false}};
            target.common.includes={"ordinary"}; target.common.defines={"KEEP=1"};
            apply_current_directory_includes(ctx,model,target.common);
            graph.targets.emplace(name,target);
        }
        return graph;
    });
    std::set<string> material;
    for(const auto& graph:graphs) {
        const auto prefix="cx-generated/"+graph.profile;
        const auto projected=graph.data();
        for(const auto& row:projected.at("targets")) {
            const bool parent=row.at("name")=="root";
            const auto& common=row.at("config").at("native").at("common");
            assert(common.at("includes")==Json::array({parent?prefix:prefix+"/child",parent?".":"child","ordinary"}));
            assert(common.at("defines")==Json::array({"KEEP=1"}));
        }
        material.insert(prefix);material.insert(prefix+"/child");
    }
    assert(ctx.virtual_directories==material && !fs::exists(source/"cx-generated"));
    Json probes=Json::object();
    auto events=materialize_candidate_directories(source,stage,material,{},probes,ctx.virtual_directories);
    assert(events.size()==4);
    for(const auto& event:events) {
        assert(event.at("outcome")=="created-generated");
        assert(fs::is_directory(stage/path(event.at("path").get<string>())));
    }
    assert(probes.empty() && !fs::exists(source/"cx-generated"));
}
