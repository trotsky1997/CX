// SPDX-License-Identifier: Apache-2.0
#include "cmake_frontend.hpp"
#include <cassert>
#include <chrono>
using namespace cx;
using namespace cx::migration;
using namespace cx::migration::cmake;
int main() {
    const auto root=fs::temp_directory_path()/path("cx-cmake-append-trace-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    assert(fs::create_directory(root));struct Cleanup{Path root;~Cleanup(){std::error_code e;fs::remove_all(root,e);}} cleanup{root};
    write(root/"main.cpp","int main(){return 0;}\n");
    write(root/"first.py","raise RuntimeError('do not execute')\n");
    write(root/"second.py","raise RuntimeError('do not execute')\n");
    Options opt;opt.arg="cmake";Context ctx(root,opt);
    const Location first{"CMakeLists.txt",5,1}, later{"CMakeLists.txt",10,1};
    auto graphs=evaluate_profiles(ctx,{"Debug","Release"},[&](const string& profile){
        cx::migration::cmake::Project project(ctx,profile);auto& sc=project.top;
        sc.put("CMAKE_CXX_STANDARD","23");sc.put("CMAKE_CXX_STANDARD_REQUIRED","ON");
        const auto out=u8(sc.binary/"generated.cpp");
        assert(project.custom_command(sc,"add_custom_command",{"OUTPUT",out,"COMMAND","python3",
            u8(root/"first.py"),"DEPENDS","first.py","VERBATIM","COMMAND_EXPAND_LISTS"},first));
        assert(project.custom_command(sc,"add_custom_command",{"OUTPUT",out,"APPEND","COMMAND","python3",
            u8(root/"second.py"),"$<IF:$<CONFIG:Debug>,d1;d2,r1;r2>",out,"DEPENDS","second.py"},later));
        assert(project.targets(sc,"add_executable",{"probe","main.cpp",out},later));
        return project.lower_graph();
    });
    Json receipt;
    for(const auto& graph:graphs) {
        const auto output="cx-generated/"+graph.profile+"/generated.cpp";
        const auto target=graph.data().at("targets").at(0);
        const auto& native=target.at("config").at("native");
        assert(native.at("sources")==Json::array({"main.cpp",output}));
        const auto& actions=native.at("generators").at("actions");
        assert(actions.size()==2);
        const auto& pre=actions.at(0);
        const auto& final=actions.at(1);
        assert(pre.at("arguments")==Json::array({"../../first.py"}));
        assert(pre.at("outputs").empty() && pre.at("always")==true && pre.at("origin").at("line")==5);
        assert(final.at("dependsOn")==Json::array({pre.at("id")}));
        assert(final.at("origin").at("line")==10 && final.at("outputs")==Json::array({output}));
        const auto values=graph.profile=="Debug"?Json::array({"../../second.py","d1","d2","../../"+output}):
            Json::array({"../../second.py","r1","r2","../../"+output});
        assert(final.at("arguments")==values && final.at("provenance").at("commandExpandLists")==true);
        assert(pre.at("inputs")==Json::array({"first.py","second.py"}) && final.at("inputs")==pre.at("inputs"));
        assert(target.at("auxiliary")==Json::array({"first.py","second.py"}));
        record_candidate_origin(receipt,target,graph.profile);
        assert(receipt.at("profiles").at(graph.profile).at("auxiliary")==target.at("auxiliary"));
    }
    assert(!fs::exists(root/"cx-generated"));
}
