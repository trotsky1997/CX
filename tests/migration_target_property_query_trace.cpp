// SPDX-License-Identifier: Apache-2.0
#include "cmake_frontend.hpp"
#include <cassert>
#include <chrono>
using namespace cx;
using namespace cx::migration;
using namespace cx::migration::cmake;
int main() {
    const auto root=fs::temp_directory_path()/path("cx-target-property-query-trace-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    assert(fs::create_directory(root));struct Cleanup{Path root;~Cleanup(){std::error_code e;fs::remove_all(root,e);}} cleanup{root};
    for(auto file:{"main.cpp","debug.cpp","release.cpp"})write(root/file,"int f(){return 0;}\n");
    Options opt;opt.arg="cmake";Context ctx(root,opt);
    auto graphs=evaluate_profiles(ctx,{"Debug","Release"},[&](const string& profile){
        cx::migration::cmake::Project project(ctx,profile);auto& sc=project.top;
        sc.put("CMAKE_CXX_STANDARD","23");sc.put("CMAKE_CXX_STANDARD_REQUIRED","ON");
        Location at{"CMakeLists.txt",3,1},query{"CMakeLists.txt",8,1},selected{"CMakeLists.txt",11,1};
        assert(project.targets(sc,"add_executable",{"probe","main.cpp"},at));
        if(profile=="Debug")assert(project.targets(sc,"set_target_properties",{"probe","PROPERTIES","COMPILE_DEFINITIONS",""},at));
        assert(project.targets(sc,"get_property",{"has_definitions","TARGET","probe","PROPERTY","COMPILE_DEFINITIONS","SET"},query));
        assert(project.targets(sc,"get_property",{"definitions","TARGET","probe","PROPERTY","COMPILE_DEFINITIONS"},query));
        const bool present=truth(sc.value("has_definitions"));
        assert(present==(profile=="Debug") && sc.vars.contains("definitions")==present);
        assert(project.targets(sc,"target_sources",{"probe","PRIVATE",present?"debug.cpp":"release.cpp"},selected));
        return project.lower_graph();
    });
    Json receipt;
    for(const auto& graph:graphs){
        const auto wanted=graph.profile=="Debug"?"debug.cpp":"release.cpp";
        const auto row=graph.data().at("targets").at(0);
        const auto& sources=row.at("sources");
        assert(row.at("config").at("native").at("sources")==Json::array({"main.cpp",wanted}));
        assert(sources.at(1).at("file")==wanted && sources.at(1).at("origin").at("line")==11);
        record_candidate_origin(receipt,row,graph.profile);
        assert(receipt.at("profiles").at(graph.profile).at("sources")==sources);
    }
}
