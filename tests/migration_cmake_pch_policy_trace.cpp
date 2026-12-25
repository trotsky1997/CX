// SPDX-License-Identifier: Apache-2.0
#include "cmake_frontend.hpp"
#include <cassert>
#include <chrono>
using namespace cx;
using namespace cx::migration;
using namespace cx::migration::cmake;
int main() {
    const auto root=fs::temp_directory_path()/path("cx-migration-pch-policy-trace-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    assert(fs::create_directory(root));struct Cleanup{Path root;~Cleanup(){std::error_code e;fs::remove_all(root,e);}} cleanup{root};
    write(root/"with.cpp","int with(){return PRIVATE_VALUE;}\n");write(root/"without.cpp","int without(){return 9;}\n");
    write(root/"main.cpp","int main(){return 0;}\n");write(root/"pch.hpp","#pragma once\n#define PRIVATE_VALUE 7\n");
    Options opt;opt.arg="cmake";Context ctx(root,opt);
    Location own{"CMakeLists.txt",5,1},skip{"CMakeLists.txt",8,1},disabled{"CMakeLists.txt",12,1};
    auto graphs=evaluate_profiles(ctx,{"Debug","Release"},[&](const string& profile){
        cx::migration::cmake::Project project(ctx,profile);auto& sc=project.top;
        sc.put("CMAKE_CXX_STANDARD","23");sc.put("CMAKE_CXX_STANDARD_REQUIRED","ON");
        assert(project.targets(sc,"add_library",{"core","STATIC","with.cpp","without.cpp"},own));
        assert(project.targets(sc,"target_precompile_headers",{"core","PRIVATE","pch.hpp"},own));
        assert(project.targets(sc,"set_source_files_properties",{"without.cpp","PROPERTIES","SKIP_PRECOMPILE_HEADERS","ON"},skip));
        sc.put("CMAKE_DISABLE_PRECOMPILE_HEADERS","ON");
        assert(project.targets(sc,"add_executable",{"probe","main.cpp"},disabled));
        assert(project.targets(sc,"target_precompile_headers",{"probe","PRIVATE","pch.hpp"},disabled));
        assert(project.targets(sc,"target_link_libraries",{"probe","PRIVATE","core"},disabled));
        return project.lower_graph();
    });
    Json core_receipt,probe_receipt;
    for(const auto& graph:graphs) {
        const auto rows=graph.data().at("targets");assert(rows.size()==2);
        const auto& core=rows.at(0);const auto& probe=rows.at(1);
        assert(core.at("name")=="core" && probe.at("name")=="probe");
        const auto& n=core.at("config").at("native");
        assert(n.at("sources")==Json::array({"with.cpp","without.cpp"}));
        assert(n.at("precompile").at("headers")==Json::array({"pch.hpp"}));
        assert(n.at("precompile").at("exclude")==Json::array({"without.cpp"}));
        const auto& uses=core.at("uses");assert(uses.size()==2);
        assert(uses.at(1).at("precompileExcludedSource")=="without.cpp" && uses.at(1).at("origin").at("line")==8);
        assert(core.at("auxiliary")==Json::array({"pch.hpp"}));
        assert(!probe.at("config").at("native").contains("precompile") && probe.at("auxiliary").empty());
        bool found_disabled=false;
        for(const auto& entry:probe.at("uses"))
            if(entry.contains("precompileDisabled")) {
                assert(entry.at("precompileDisabled")==true && entry.at("source")=="target-initial-value" && entry.at("origin").at("line")==12);
                found_disabled=true;
            }
        assert(found_disabled);
        record_candidate_origin(core_receipt,core,graph.profile);
        record_candidate_origin(probe_receipt,probe,graph.profile);
        assert(core_receipt.at("profiles").at(graph.profile).at("uses")==uses);
        assert(probe_receipt.at("profiles").at(graph.profile).at("uses")==probe.at("uses"));
    }
    assert(!fs::exists(root/"cx-generated"));
}
