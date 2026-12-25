// SPDX-License-Identifier: Apache-2.0
#include "cmake_frontend.hpp"
#include <cassert>
#include <chrono>
using namespace cx;
using namespace cx::migration;
using namespace cx::migration::cmake;
int main() {
    const auto root=fs::temp_directory_path()/path("cx-buildsystem-targets-trace-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    assert(fs::create_directory(root));struct Cleanup{Path root;~Cleanup(){std::error_code e;fs::remove_all(root,e);}} cleanup{root};
    assert(fs::create_directory(root/"child"));
    for(auto file:{"main.cpp","debug.cpp","release.cpp"})write(root/file,"int f(){return 0;}\n");
    Options opt;opt.arg="cmake";Context ctx(root,opt);
    auto graphs=evaluate_profiles(ctx,{"Debug","Release"},[&](const string& profile){
        cx::migration::cmake::Project project(ctx,profile);auto& top=project.top;
        top.put("CMAKE_CXX_STANDARD","23");top.put("CMAKE_CXX_STANDARD_REQUIRED","ON");
        Scope child=top;child.dir=root/"child";child.binary=top.binary/"child";
        Location at{"CMakeLists.txt",4,1},selected{"CMakeLists.txt",11,1},child_at{"child/CMakeLists.txt",3,1};
        assert(project.targets(top,"add_library",{"zeta","INTERFACE"},at));
        auto& declaring=profile=="Debug"?top:child;
        assert(project.custom_command(declaring,"add_custom_target",{"ready"},profile=="Debug"?at:child_at));
        assert(project.targets(top,"add_executable",{"probe","main.cpp"},at));
        assert(project.targets(top,"add_library",{"alias","ALIAS","zeta"},at));
        assert(project.variables(top,"get_property",{"names","DIRECTORY","PROPERTY","BUILDSYSTEM_TARGETS"},at));
        assert(top.value("names")== (profile=="Debug"?"zeta;ready;probe":"zeta;probe"));
        assert(project.variables(child,"get_directory_property",{"names","BUILDSYSTEM_TARGETS"},child_at));
        assert(child.value("names")== (profile=="Debug"?"":"ready"));
        assert(project.variables(top,"list",{"LENGTH","names","count"},at));
        assert(project.targets(top,"target_sources",{"probe","PRIVATE",top.value("count")=="3"?"debug.cpp":"release.cpp"},selected));
        return project.lower_graph();
    });
    Json receipt;
    for(const auto& graph:graphs){
        const auto wanted=graph.profile=="Debug"?"debug.cpp":"release.cpp";
        const auto rows=graph.data().at("targets");
        const auto item=std::find_if(rows.begin(),rows.end(),[](const Json& row){return row.at("name")=="probe";});
        assert(item!=rows.end());const auto& row=*item;
        assert(row.at("config").at("native").at("sources")==Json::array({"main.cpp",wanted}));
        const auto& sources=row.at("sources");assert(sources.at(1).at("file")==wanted && sources.at(1).at("origin").at("line")==11);
        record_candidate_origin(receipt,row,graph.profile);
        assert(receipt.at("profiles").at(graph.profile).at("sources")==sources);
    }
}
