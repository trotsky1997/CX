// SPDX-License-Identifier: Apache-2.0
#include "cmake_frontend.hpp"
#include <cassert>
#include <chrono>
using namespace cx;
using namespace cx::migration;
using namespace cx::migration::cmake;
int main() {
    const auto root=fs::temp_directory_path()/path("cx-compile-shell-order-trace-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    assert(fs::create_directory(root));struct Cleanup{Path root;~Cleanup(){std::error_code e;fs::remove_all(root,e);}} cleanup{root};
    write(root/"main.cpp","int main(){return 0;}\n");
    Options opt;opt.arg="cmake";Context ctx(root,opt);
    Location own{"CMakeLists.txt",5,1},dep{"CMakeLists.txt",9,1};
    const string group="$<IF:$<CONFIG:Debug>,SHELL:-fsigned-char -funsigned-char -fsigned-char,SHELL:-funsigned-char -fsigned-char -funsigned-char>";
    const string inherited="SHELL:-fexceptions -fno-exceptions -fexceptions";
    auto graphs=evaluate_profiles(ctx,{"Debug","Release"},[&](const string& profile){
        cx::migration::cmake::Project project(ctx,profile);auto& sc=project.top;
        sc.put("CMAKE_CXX_STANDARD","23");sc.put("CMAKE_CXX_STANDARD_REQUIRED","ON");
        assert(project.targets(sc,"add_executable",{"probe","main.cpp"},own));
        assert(project.targets(sc,"target_compile_options",{"probe","PRIVATE",group,group},own));
        assert(project.targets(sc,"add_library",{"helper","INTERFACE"},dep));
        assert(project.targets(sc,"target_compile_options",{"helper","INTERFACE",inherited},dep));
        assert(project.targets(sc,"target_link_libraries",{"probe","PRIVATE","helper"},dep));
        return project.lower_graph();
    });
    Json receipt;
    for(const auto& graph:graphs) {
        const auto row=graph.data().at("targets").at(0);
        const auto& common=row.at("config").at("native").at("common");
        const Strings expected=graph.profile=="Debug"?
            Strings{"-fsigned-char","-funsigned-char","-fsigned-char","-fexceptions","-fno-exceptions","-fexceptions"}:
            Strings{"-funsigned-char","-fsigned-char","-funsigned-char","-fexceptions","-fno-exceptions","-fexceptions"};
        Strings flags;
        for(const auto& flag:common.at("flags").get<Strings>())
            if(flag.ends_with("-char") || flag.ends_with("exceptions")) flags.push_back(flag);
        assert(flags==expected);
        std::vector<Json> groups;
        for(const auto& use:row.at("uses")) if(use.contains("compileOption")) groups.push_back(use);
        assert(groups.size()==2);
        assert(groups[0].at("nativeFlags")==Json::array({expected[0],expected[1],expected[2]}) &&
            groups[0].at("origin").at("line")==5);
        assert(groups[1].at("compileOption")==inherited &&
            groups[1].at("nativeFlags")==Json::array({"-fexceptions","-fno-exceptions","-fexceptions"}) &&
            groups[1].at("origin").at("line")==9);
        for(const auto& g:groups) assert(g.at("language")=="CXX" && g.at("scope")=="target");
        record_candidate_origin(receipt,row,graph.profile);
        assert(receipt.at("profiles").at(graph.profile).at("uses")==row.at("uses"));
    }
    assert(!fs::exists(root/"cx-generated"));
}
