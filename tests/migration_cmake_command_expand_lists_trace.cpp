// SPDX-License-Identifier: Apache-2.0
#include "cmake_frontend.hpp"
#include <cassert>
#include <chrono>
using namespace cx;
using namespace cx::migration;
using namespace cx::migration::cmake;
int main() {
    const auto root=fs::temp_directory_path()/path("cx-migration-command-list-trace-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    assert(fs::create_directory(root));struct Cleanup{Path root;~Cleanup(){std::error_code e;fs::remove_all(root,e);}} cleanup{root};
    write(root/"main.cpp","int main(){return 0;}\n");write(root/"generator.py","raise RuntimeError('must not execute')\n");
    Options opt;opt.arg="cmake";Context ctx(root,opt);Location at{"CMakeLists.txt",12,2};
    auto graphs=evaluate_profiles(ctx,{"Debug","Release"},[&](const string& profile){
        cx::migration::cmake::Project project(ctx,profile);
        auto &scope=project.top;
        scope.put("CMAKE_CXX_STANDARD","23");scope.put("CMAKE_CXX_STANDARD_REQUIRED","ON");
        const auto generated=u8(scope.binary/"generated.cpp");
        assert(project.custom_command(scope,"add_custom_command",{"OUTPUT",generated,"COMMAND","python3",
            u8(root/"generator.py"),"$<IF:$<CONFIG:Debug>,d1;d2,r1;r2>",
            "space value",generated,"DEPENDS","generator.py","VERBATIM","COMMAND_EXPAND_LISTS"},at));
        assert(project.custom.begin()->second.expand_lists);
        assert(project.targets(scope,"add_executable",{"probe","main.cpp",generated},at));
        return project.lower_graph();
    });
    Json receipt;
    for(const auto& graph:graphs) {
        const auto generated="cx-generated/"+graph.profile+"/generated.cpp";
        const auto row=graph.data().at("targets").at(0);
        const auto& native=row.at("config").at("native");
        assert(native.at("sources")==Json::array({"main.cpp",generated}));
        const auto& actions=native.at("generators").at("actions");
        assert(actions.size()==1);
        const auto& action=actions.at(0);
        assert(action.at("program")=="python3");
        const auto expected=graph.profile=="Debug"?Json::array({"../../generator.py","d1","d2","space value","../../"+generated}):
            Json::array({"../../generator.py","r1","r2","space value","../../"+generated});
        assert(action.at("arguments")==expected);
        assert(action.at("provenance").at("commandExpandLists")==true);
        assert(action.at("outputs")==Json::array({generated}));
        assert(action.at("inputs")==Json::array({"generator.py"}));
        assert(row.at("auxiliary")==Json::array({"generator.py"}));
        record_candidate_origin(receipt,row,graph.profile);
        assert(receipt.at("profiles").at(graph.profile).at("auxiliary")==row.at("auxiliary"));
    }
    assert(!fs::exists(root/"cx-generated"));
}
