// SPDX-License-Identifier: Apache-2.0
#include "cmake_frontend.hpp"
#include <cassert>
#include <chrono>
using namespace cx;
using namespace cx::migration;
using namespace cx::migration::cmake;
int main() {
    const auto root=fs::temp_directory_path()/path("cx-cmake-path-trace-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    assert(fs::create_directory(root));struct Cleanup{Path root;~Cleanup(){std::error_code e;fs::remove_all(root,e);}} cleanup{root};
    assert(fs::create_directory(root/"src"));
    write(root/"main.cpp","int main(){return 0;}\n");
    write(root/"src/debug.cpp","int v(){return 10;}\n");
    write(root/"src/release.cpp","int v(){return 20;}\n");
    Options opt;opt.arg="cmake";Context ctx(root,opt);
    auto graphs=evaluate_profiles(ctx,{"Debug","Release"},[&](const string& profile){
        cx::migration::cmake::Project project(ctx,profile);auto& sc=project.top;
        sc.put("CMAKE_CXX_STANDARD","23");sc.put("CMAKE_CXX_STANDARD_REQUIRED","ON");
        Location at{"CMakeLists.txt",3,1},selected{"CMakeLists.txt",9,1};
        sc.put("base","src");
        assert(project.variables(sc,"cmake_path",{"APPEND","base","unmaterialized","..",profile=="Debug"?"debug.cpp":"release.cpp","OUTPUT_VARIABLE","joined"},at));
        assert(project.variables(sc,"cmake_path",{"NORMAL_PATH","joined"},at));
        assert(sc.value("base")=="src");
        assert(project.targets(sc,"add_executable",{"probe","main.cpp",sc.value("joined")},selected));
        return project.lower_graph();
    });
    Json receipt;
    for(const auto& graph:graphs){
        const auto wanted=graph.profile=="Debug"?"src/debug.cpp":"src/release.cpp";
        const auto row=graph.data().at("targets").at(0);
        assert(row.at("config").at("native").at("sources")==Json::array({"main.cpp",wanted}));
        const auto& sources=row.at("sources");
        assert(sources.at(1).at("file")==wanted && sources.at(1).at("origin").at("line")==9);
        record_candidate_origin(receipt,row,graph.profile);
        assert(receipt.at("profiles").at(graph.profile).at("sources")==sources);
    }
    assert(!fs::exists(root/"src/unmaterialized") && !fs::exists(root/"cx-generated"));
}
