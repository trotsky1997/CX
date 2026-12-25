// SPDX-License-Identifier: Apache-2.0
#include "cmake_frontend.hpp"
#include <cassert>
#include <chrono>
using namespace cx;
using namespace cx::migration;
using namespace cx::migration::cmake;
int main() {
    const auto root=fs::temp_directory_path()/path("cx-migration-private-pch-trace-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    assert(fs::create_directory(root));struct Cleanup{Path root;~Cleanup(){std::error_code e;fs::remove_all(root,e);}} cleanup{root};
    write(root/"pch.hpp","#pragma once\n#define VALUE 7\n");
    write(root/"core.cpp","int core(){return VALUE;}\n");
    write(root/"main.cpp","int core();int main(){return core()==0;}\n");
    Options opt;opt.arg="cmake";Context ctx(root,opt);
    const Location first{"CMakeLists.txt",5,1}, second{"CMakeLists.txt",8,1};
    auto graphs=evaluate_profiles(ctx,{"Debug","Release"},[&](const string& profile){
        cx::migration::cmake::Project project(ctx,profile);auto& sc=project.top;
        sc.put("CMAKE_CXX_STANDARD","23");sc.put("CMAKE_CXX_STANDARD_REQUIRED","ON");
        assert(project.targets(sc,"add_library",{"core","STATIC","core.cpp"},first));
        assert(project.targets(sc,"target_precompile_headers",{"core","PRIVATE","pch.hpp","<vector>"},first));
        assert(project.targets(sc,"target_precompile_headers",{"core","PRIVATE","<cstdint>"},second));
        assert(project.targets(sc,"add_executable",{"probe","main.cpp"},second));
        assert(project.targets(sc,"target_link_libraries",{"probe","PRIVATE","core"},second));
        return project.lower_graph();
    });
    Json receipt_core,receipt_probe;
    for(const auto& graph:graphs) {
        const auto rows=graph.data().at("targets");
        assert(rows.size()==2);
        const auto& core=rows.at(0);
        const auto& probe=rows.at(1);
        assert(core.at("name")=="core" && probe.at("name")=="probe");
        const auto& native=core.at("config").at("native");
        assert(native.at("precompile").at("headers")==Json::array({"pch.hpp","<vector>","<cstdint>"}));
        assert(core.at("auxiliary")==Json::array({"pch.hpp"}));
        const auto& uses=core.at("uses");
        assert(uses.size()==3);
        assert(uses.at(0).at("precompileHeader")=="pch.hpp" && uses.at(0).at("origin").at("line")==5);
        assert(uses.at(2).at("precompileHeader")=="<cstdint>" && uses.at(2).at("origin").at("line")==8);
        assert(!probe.at("config").at("native").contains("precompile"));
        assert(probe.at("auxiliary").empty() && probe.at("dependencies")==Json::array({"core"}));
        record_candidate_origin(receipt_core,core,graph.profile);
        record_candidate_origin(receipt_probe,probe,graph.profile);
        assert(receipt_core.at("profiles").at(graph.profile).at("uses")==uses);
        assert(receipt_core.at("profiles").at(graph.profile).at("auxiliary")==core.at("auxiliary"));
        assert(receipt_probe.at("profiles").at(graph.profile).at("auxiliary").empty());
    }
    assert(!fs::exists(root/"cx-generated") && read(root/"pch.hpp")=="#pragma once\n#define VALUE 7\n");
}
