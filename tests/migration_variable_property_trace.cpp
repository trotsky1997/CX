// SPDX-License-Identifier: Apache-2.0
#include "cmake_frontend.hpp"
#include <cassert>
#include <chrono>
using namespace cx;
using namespace cx::migration;
using namespace cx::migration::cmake;
int main() {
    const auto root=fs::temp_directory_path()/path("cx-variable-property-trace-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    assert(fs::create_directory(root));struct Cleanup{Path root;~Cleanup(){std::error_code e;fs::remove_all(root,e);}} cleanup{root};
    assert(fs::create_directory(root/"child"));
    for(auto file:{"main.cpp","debug.cpp","release.cpp"})write(root/file,"int f(){return 0;}\n");
    Options opt;opt.arg="cmake";Context ctx(root,opt);
    auto graphs=evaluate_profiles(ctx,{"Debug","Release"},[&](const string& profile){
        cx::migration::cmake::Project project(ctx,profile);auto& top=project.top;
        top.put("CMAKE_CXX_STANDARD","23");top.put("CMAKE_CXX_STANDARD_REQUIRED","ON");
        Scope child=top;child.dir=root/"child";child.binary=top.binary/"child";
        Location at{"CMakeLists.txt",4,1},selected{"CMakeLists.txt",11,1},child_at{"child/CMakeLists.txt",3,1};
        assert(project.variables(child,"set",{"choice","release.cpp","CACHE","STRING","mode"},child_at));
        if(profile=="Debug")assert(project.variables(top,"set",{"choice","debug.cpp"},at));
        else assert(!top.vars.contains("choice"));
        assert(project.variables(top,"get_property",{"present","VARIABLE","PROPERTY","choice","SET"},at));
        assert(top.value("present")=="1");
        assert(project.variables(top,"get_property",{"selected","VARIABLE","PROPERTY","choice"},at));
        assert(top.value("selected")==(profile=="Debug"?"debug.cpp":"release.cpp"));
        assert(project.variables(top,"get_property",{"cached","CACHE","choice","PROPERTY","VALUE"},at));
        assert(top.value("cached")=="release.cpp");
        assert(project.targets(top,"add_executable",{"probe","main.cpp"},at));
        assert(project.targets(top,"target_sources",{"probe","PRIVATE",top.value("selected")},selected));
        return project.lower_graph();
    });
    Json receipt;
    for(const auto& graph:graphs){
        const auto wanted=graph.profile=="Debug"?"debug.cpp":"release.cpp";
        const auto row=graph.data().at("targets").at(0);
        assert(row.at("config").at("native").at("sources")==Json::array({"main.cpp",wanted}));
        const auto& sources=row.at("sources");assert(sources.at(1).at("file")==wanted && sources.at(1).at("origin").at("line")==11);
        record_candidate_origin(receipt,row,graph.profile);
        assert(receipt.at("profiles").at(graph.profile).at("sources")==sources);
    }
}
