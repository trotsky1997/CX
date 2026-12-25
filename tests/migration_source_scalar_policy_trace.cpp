// SPDX-License-Identifier: Apache-2.0
#include "cmake_frontend.hpp"
#include <cassert>
#include <chrono>
using namespace cx;
using namespace cx::migration;
using namespace cx::migration::cmake;
int main() {
    const auto root=fs::temp_directory_path()/path("cx-source-scalar-trace-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    assert(fs::create_directory(root));struct Cleanup{Path root;~Cleanup(){std::error_code e;fs::remove_all(root,e);}} cleanup{root};
    write(root/"main.cpp","int main(){return 0;}\n");write(root/"helper.c","int helper(){return 1;}\n");
    write(root/"skip.cpp","not C++\n");write(root/"again.cpp","int again(){return 2;}\n");
    Options opt;opt.arg="cmake";Context ctx(root,opt);
    auto graphs=evaluate_profiles(ctx,{"Debug","Release"},[&](const string& profile){
        cx::migration::cmake::Project project(ctx,profile);auto& sc=project.top;
        sc.put("CMAKE_CXX_STANDARD","23");sc.put("CMAKE_CXX_STANDARD_REQUIRED","ON");
        Location at{"CMakeLists.txt",3,1},language{"CMakeLists.txt",5,1},skip{"CMakeLists.txt",6,1},again{"CMakeLists.txt",9,1};
        assert(project.targets(sc,"add_executable",{"probe","main.cpp","helper.c","skip.cpp","again.cpp"},at));
        assert(project.targets(sc,"set_property",{"SOURCE","helper.c","PROPERTY","LANGUAGE","CXX"},language));
        assert(project.targets(sc,"set_property",{"SOURCE","skip.cpp","again.cpp","PROPERTY","HEADER_FILE_ONLY","ON"},skip));
        assert(project.targets(sc,"set_property",{"SOURCE","again.cpp","PROPERTY","HEADER_FILE_ONLY","OFF"},again));
        return project.lower_graph();
    });
    Json receipt;
    for(const auto& graph:graphs){
        const auto row=graph.data().at("targets").at(0);
        const auto& native=row.at("config").at("native");
        assert(native.at("sources")==Json::array({"main.cpp","helper.c","again.cpp"}));
        assert(native.at("cxxForC")==true && !native.contains("cStandard"));
        assert(row.at("sources").at(1).at("language")=="CXX");
        const auto& uses=row.at("uses");
        assert(uses.size()==3);
        assert(uses.at(0).at("sourceLanguage")=="helper.c" && uses.at(0).at("language")=="CXX" && uses.at(0).at("origin").at("line")==5);
        assert(uses.at(1).at("sourceHeaderOnly")=="skip.cpp" && uses.at(1).at("enabled")==true && uses.at(1).at("origin").at("line")==6);
        assert(uses.at(2).at("sourceHeaderOnly")=="again.cpp" && uses.at(2).at("enabled")==false && uses.at(2).at("origin").at("line")==9);
        record_candidate_origin(receipt,row,graph.profile);
        assert(receipt.at("profiles").at(graph.profile).at("uses")==uses);
    }
}
