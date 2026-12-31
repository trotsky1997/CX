// SPDX-License-Identifier: Apache-2.0
#include "cmake_frontend.hpp"
#include <iostream>
#include <cassert>
#include <chrono>
using namespace cx;
using namespace cx::migration;
using namespace cx::migration::cmake;
int main() {
    const auto root=fs::temp_directory_path()/path("cx-directory-property-trace-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    assert(fs::create_directory(root));struct Cleanup{Path root;~Cleanup(){std::error_code e;fs::remove_all(root,e);}} cleanup{root};
    assert(fs::create_directory(root/"child"));
    for(auto file:{"main.cpp","debug.cpp","release.cpp"})write(root/"child"/file,"int f(){return 0;}\n");
    Options opt;opt.arg="cmake";Context ctx(root,opt);
    auto graphs=evaluate_profiles(ctx,{"Debug","Release"},[&](const string& profile){
        cx::migration::cmake::Project project(ctx,profile);auto& top=project.top;
        top.put("CMAKE_CXX_STANDARD","23");top.put("CMAKE_CXX_STANDARD_REQUIRED","ON");
        Location parent{"CMakeLists.txt",3,1},at{"child/CMakeLists.txt",4,1},selected{"child/CMakeLists.txt",11,1};
        assert(project.targets(top,"add_compile_definitions",{"PARENT=1"},parent));
        Scope child=top;child.dir=root/"child";child.binary=top.binary/"child";
        const string flag=profile=="Debug"?"DEBUG=1":"RELEASE=1";
        assert(project.targets(child,"add_compile_definitions",{flag},at));
        assert(project.targets(child,"add_executable",{"probe","main.cpp"},at));
        assert(project.targets(child,"target_compile_definitions",{"probe","PRIVATE","LOCAL=1"},at));
        assert(project.variables(child,"get_directory_property",{"defs","COMPILE_DEFINITIONS"},at));
        assert(project.variables(child,"list",{"LENGTH","defs","count"},at));
        assert(project.variables(child,"list",{"GET","defs","1","chosen"},at));
        assert(child.value("count")=="2" && child.value("chosen")==flag);
        const auto source=child.value("chosen")=="DEBUG=1"?"debug.cpp":"release.cpp";
        assert(project.targets(child,"target_sources",{"probe","PRIVATE",source},selected));
        assert(project.variables(top,"get_directory_property",{"defs","COMPILE_DEFINITIONS"},parent));
        assert(top.value("defs")=="PARENT=1");
        return project.lower_graph();
    });
    Json receipt;
    for(const auto& graph:graphs){
        const auto wanted=graph.profile=="Debug"?"child/debug.cpp":"child/release.cpp";
        const auto row=graph.data().at("targets").at(0);
        const auto& native=row.at("config").at("native");
        assert(native.at("sources")==Json::array({"child/main.cpp",wanted}));
        std::cerr << graph.profile << " native definitions " << native.at("common").at("defines").dump() << "\n";
        const auto expected_defines=graph.profile=="Debug"
            ? Json::array({"PARENT=1","DEBUG=1","LOCAL=1"})
            : Json::array({"NDEBUG","PARENT=1","RELEASE=1","LOCAL=1"});
        assert(native.at("common").at("defines")==expected_defines);
        const auto& sources=row.at("sources");
        assert(sources.at(1).at("file")==wanted && sources.at(1).at("origin").at("file")=="child/CMakeLists.txt" && sources.at(1).at("origin").at("line")==11);
        record_candidate_origin(receipt,row,graph.profile);
        assert(receipt.at("profiles").at(graph.profile).at("sources")==sources);
    }
}
