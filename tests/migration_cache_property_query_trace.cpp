// SPDX-License-Identifier: Apache-2.0
#include "cmake_frontend.hpp"
#include <cassert>
#include <chrono>
using namespace cx;
using namespace cx::migration;
using namespace cx::migration::cmake;
int main() {
    const auto root=fs::temp_directory_path()/path("cx-cache-property-trace-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    assert(fs::create_directory(root));struct Cleanup{Path root;~Cleanup(){std::error_code e;fs::remove_all(root,e);}} cleanup{root};
    for(auto file:{"main.cpp","debug.cpp","release.cpp"})write(root/file,"int f(){return 0;}\n");
    Options opt;opt.arg="cmake";Context ctx(root,opt);
    auto graphs=evaluate_profiles(ctx,{"Debug","Release"},[&](const string& profile){
        cx::migration::cmake::Project project(ctx,profile);auto& sc=project.top;
        sc.put("CMAKE_CXX_STANDARD","23");sc.put("CMAKE_CXX_STANDARD_REQUIRED","ON");
        Location at{"CMakeLists.txt",4,1},selected{"CMakeLists.txt",11,1};
        assert(project.variables(sc,"set",{"MODE",profile=="Debug"?"debug":"release","CACHE","STRING","document","FORCE"},at));
        assert(project.variables(sc,"set",{"MODE","shadow"},at));
        assert(project.variables(sc,"get_property",{"choice","CACHE","MODE","PROPERTY","VALUE"},at));
        assert(project.variables(sc,"get_property",{"present","CACHE","MODE","PROPERTY","VALUE","SET"},at));
        assert(sc.value("MODE")=="shadow" && sc.value("present")=="1" && sc.value("choice")== (profile=="Debug"?"debug":"release"));
        assert(project.targets(sc,"add_executable",{"probe","main.cpp",sc.value("choice")+".cpp"},selected));
        return project.lower_graph();
    });
    Json receipt;
    for(const auto& graph:graphs){
        const auto wanted=graph.profile=="Debug"?"debug.cpp":"release.cpp";
        const auto row=graph.data().at("targets").at(0);
        assert(row.at("config").at("native").at("sources")==Json::array({"main.cpp",wanted}));
        const auto& sources=row.at("sources");
        assert(sources.at(1).at("file")==wanted && sources.at(1).at("origin").at("line")==11);
        record_candidate_origin(receipt,row,graph.profile);
        assert(receipt.at("profiles").at(graph.profile).at("sources")==sources);
    }
}
