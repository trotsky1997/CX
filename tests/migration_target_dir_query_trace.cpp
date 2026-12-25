// SPDX-License-Identifier: Apache-2.0
#include "cmake_frontend.hpp"
#include <cassert>
#include <chrono>
using namespace cx;
using namespace cx::migration;
using namespace cx::migration::cmake;
int main() {
    const auto root=fs::temp_directory_path()/path("cx-target-dir-query-trace-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    assert(fs::create_directory(root));struct Cleanup{Path root;~Cleanup(){std::error_code e;fs::remove_all(root,e);}} cleanup{root};
    assert(fs::create_directory(root/"child"));
    write(root/"child/base.cpp","int base(){return 1;}\n");
    write(root/"child/extra.cpp","int extra(){return 2;}\n");
    Options opt;opt.arg="cmake";Context ctx(root,opt);
    auto graphs=evaluate_profiles(ctx,{"Debug","Release"},[&](const string& profile){
        cx::migration::cmake::Project project(ctx,profile);auto& top=project.top;
        top.put("CMAKE_CXX_STANDARD","23");top.put("CMAKE_CXX_STANDARD_REQUIRED","ON");
        Scope child=top;child.dir=root/"child";child.binary=top.binary/"custom-output";
        Location at{"child/CMakeLists.txt",3,1},query{"CMakeLists.txt",7,1},added{"CMakeLists.txt",10,1};
        assert(project.targets(child,"add_library",{"core","STATIC","base.cpp"},at));
        assert(project.targets(top,"add_library",{"core_alias","ALIAS","core"},query));
        assert(project.targets(top,"get_target_property",{"source","core_alias","SOURCE_DIR"},query));
        assert(project.targets(top,"get_target_property",{"binary","core","BINARY_DIR"},query));
        const auto generated=top.value("binary")+"/generated.cpp";
        const auto text=profile=="Debug"?"int generated(){return 10;}\n":"int generated(){return 20;}\n";
        assert(project.files(top,"file",{"WRITE",generated,text},query));
        assert(project.targets(top,"target_sources",{"core","PRIVATE",top.value("source")+"/extra.cpp",generated},added));
        return project.lower_graph();
    });
    Json receipt;
    for(const auto& graph:graphs){
        const auto generated="cx-generated/"+graph.profile+"/custom-output/generated.cpp";
        const auto row=graph.data().at("targets").at(0);
        assert(row.at("name")=="core");
        assert(row.at("config").at("native").at("sources")==Json::array({"child/base.cpp","child/extra.cpp",generated}));
        const auto& sources=row.at("sources");
        assert(sources.at(0).at("origin").at("file")=="child/CMakeLists.txt");
        assert(sources.at(1).at("origin").at("line")==10 && sources.at(1).at("file")=="child/extra.cpp");
        assert(sources.at(2).at("origin").at("line")==10 && sources.at(2).at("file")==generated);
        assert(ctx.generated.at(generated)==(graph.profile=="Debug"?"int generated(){return 10;}\n":"int generated(){return 20;}\n"));
        record_candidate_origin(receipt,row,graph.profile);
        assert(receipt.at("profiles").at(graph.profile).at("sources")==sources);
    }
    assert(!fs::exists(root/"cx-generated"));
}
