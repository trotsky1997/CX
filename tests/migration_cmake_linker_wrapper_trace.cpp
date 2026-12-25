// SPDX-License-Identifier: Apache-2.0
#include "cmake_frontend.hpp"
#include <cassert>
#include <chrono>
using namespace cx;
using namespace cx::migration;
using namespace cx::migration::cmake;
int main() {
    const auto root=fs::temp_directory_path()/path("cx-migration-linker-wrapper-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    assert(fs::create_directory(root));struct Cleanup{Path root;~Cleanup(){std::error_code e;fs::remove_all(root,e);}} cleanup{root};
    write(root/"main.cpp","int main(){return 0;}\n");
    Options opt;opt.arg="cmake";Context ctx(root,opt);
    const Location own{"CMakeLists.txt",5,1}, dep{"CMakeLists.txt",9,1};
    const string group="LINKER:SHELL:--as-needed --no-as-needed --as-needed";
    auto graphs=evaluate_profiles(ctx,{"Debug","Release"},[&](const string& profile){
        cx::migration::cmake::Project project(ctx,profile);auto& sc=project.top;
        sc.put("CMAKE_CXX_STANDARD","23");sc.put("CMAKE_CXX_STANDARD_REQUIRED","ON");
        assert(project.targets(sc,"add_executable",{"probe","main.cpp"},own));
        assert(project.targets(sc,"target_link_options",{"probe","PRIVATE",group,group,
            "$<IF:$<CONFIG:Debug>,LINKER:SHELL:-z relro,LINKER:SHELL:-z now>"},own));
        assert(project.targets(sc,"add_library",{"helper","INTERFACE"},dep));
        assert(project.targets(sc,"target_link_options",{"helper","INTERFACE","LINKER:--gc-sections"},dep));
        assert(project.targets(sc,"target_link_libraries",{"probe","PRIVATE","helper"},dep));
        return project.lower_graph();
    });
    Json receipt;
    for(const auto& graph:graphs) {
        const auto row=graph.data().at("targets").at(0);
        const auto& native=row.at("config").at("native");
        const string mode=graph.profile=="Debug"?"relro":"now";
        assert(native.at("link")==Json::array({"-Wl,--as-needed","-Wl,--no-as-needed","-Wl,--as-needed","-Wl,-z,"+mode,"-Wl,--gc-sections"}));
        const auto& uses=row.at("uses");
        std::vector<Json> wrappers;
        for(const auto& use:uses) if(use.contains("linkOption")) wrappers.push_back(use);
        assert(wrappers.size()==3);
        assert(wrappers[0].at("linkOption")==group && wrappers[0].at("origin").at("line")==5);
        assert(wrappers[0].at("nativeOptions").size()==3);
        assert(wrappers[1].at("nativeOptions")==Json::array({"-Wl,-z,"+mode}));
        assert(wrappers[2].at("nativeOptions")==Json::array({"-Wl,--gc-sections"}) && wrappers[2].at("origin").at("line")==9);
        record_candidate_origin(receipt,row,graph.profile);
        assert(receipt.at("profiles").at(graph.profile).at("uses")==uses);
    }
    assert(!fs::exists(root/"cx-generated"));
}
