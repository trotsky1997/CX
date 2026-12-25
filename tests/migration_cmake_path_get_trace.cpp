// SPDX-License-Identifier: Apache-2.0
#include "cmake_frontend.hpp"
#include <cassert>
#include <chrono>
using namespace cx;
using namespace cx::migration;
using namespace cx::migration::cmake;
int main() {
    const auto root=fs::temp_directory_path()/path("cx-cmake-path-get-trace-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    assert(fs::create_directory(root));struct Cleanup{Path root;~Cleanup(){std::error_code e;fs::remove_all(root,e);}} cleanup{root};
    assert(fs::create_directory(root/"src"));
    write(root/"main.cpp","int main(){return 0;}\n");
    write(root/"src/debug.cpp","int v(){return 10;}\n");write(root/"src/release.cpp","int v(){return 20;}\n");
    Options opt;opt.arg="cmake";Context ctx(root,opt);
    auto graphs=evaluate_profiles(ctx,{"Debug","Release"},[&](const string& profile){
        cx::migration::cmake::Project project(ctx,profile);auto& sc=project.top;
        sc.put("CMAKE_CXX_STANDARD","23");sc.put("CMAKE_CXX_STANDARD_REQUIRED","ON");
        Location at{"CMakeLists.txt",3,1},selected{"CMakeLists.txt",10,1};
        sc.put("descriptor",profile=="Debug"?"src/debug.recipe.json":"src/release.recipe.json");
        assert(project.variables(sc,"cmake_path",{"GET","descriptor","EXTENSION","full"},at));
        assert(project.variables(sc,"cmake_path",{"GET","descriptor","EXTENSION","LAST_ONLY","last"},at));
        assert(sc.value("full")==".recipe.json" && sc.value("last")==".json");
        assert(project.variables(sc,"cmake_path",{"GET","descriptor","STEM","stem"},at));
        assert(project.variables(sc,"cmake_path",{"GET","descriptor","PARENT_PATH","dir"},at));
        assert(project.variables(sc,"cmake_path",{"APPEND","dir",sc.value("stem")+".cpp","OUTPUT_VARIABLE","source"},at));
        assert(project.targets(sc,"add_executable",{"probe","main.cpp",sc.value("source")},selected));
        return project.lower_graph();
    });
    Json receipt;
    for(const auto& graph:graphs){
        const auto wanted=graph.profile=="Debug"?"src/debug.cpp":"src/release.cpp";
        const auto row=graph.data().at("targets").at(0);
        assert(row.at("config").at("native").at("sources")==Json::array({"main.cpp",wanted}));
        const auto& sources=row.at("sources");assert(sources.at(1).at("file")==wanted && sources.at(1).at("origin").at("line")==10);
        record_candidate_origin(receipt,row,graph.profile);
        assert(receipt.at("profiles").at(graph.profile).at("sources")==sources);
    }
    assert(!fs::exists(root/"src/debug.recipe.json") && !fs::exists(root/"src/release.recipe.json") && ctx.generated.empty());
}
