// SPDX-License-Identifier: Apache-2.0
#include "cmake_frontend.hpp"
#include <cassert>
#include <chrono>
using namespace cx;
using namespace cx::migration;
using namespace cx::migration::cmake;
int main() {
    const auto root=fs::temp_directory_path()/path("cx-migration-inline-config-trace-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    assert(fs::create_directory(root));
    struct Cleanup{Path root;~Cleanup(){std::error_code e;fs::remove_all(root,e);}} cleanup{root};
    Options opt;opt.arg="cmake";Context ctx(root,opt);Location at{"CMakeLists.txt",12,2};
    auto graphs=evaluate_profiles(ctx,{"Debug","Release"},[&](const string& profile){
        Scope sc;sc.dir=root;sc.binary=root/path("cx-generated/"+profile);
        sc.put("PROFILE_VALUE",profile=="Debug"?"10":"20");
        configure_inline_file(ctx,sc,{"CONFIGURE","OUTPUT","generated/config.hpp","CONTENT",
                           "#define PROFILE_VALUE @PROFILE_VALUE@","NEWLINE_STYLE","LF"},at);
        const auto file="cx-generated/"+profile+"/generated/config.hpp";
        assert(ctx.available(root/path(file),at));
        Target target;target.name="probe";target.kind="app";target.output="probe";target.origin=at;
        target.units={{"main.cpp",at,{},false}};
        target.auxiliary={ctx.file(root,file,at)};
        target.common.includes={ctx.file(root,u8(path(file).parent_path()),at,true)};
        Graph g;g.profile=profile;g.targets.emplace("probe",target);g.roots={"probe"};
        return g;
    });
    assert(ctx.generated.size()==2);
    assert(ctx.generated.at("cx-generated/Debug/generated/config.hpp")=="#define PROFILE_VALUE 10\n");
    assert(ctx.generated.at("cx-generated/Release/generated/config.hpp")=="#define PROFILE_VALUE 20\n");
    Json receipt;
    for(const auto& graph:graphs) {
        const auto prefix="cx-generated/"+graph.profile+"/generated";
        const auto row=graph.data().at("targets").at(0);
        assert(row.at("config").at("native").at("common").at("includes")==Json::array({prefix}));
        assert(row.at("auxiliary")==Json::array({prefix+"/config.hpp"}));
        record_candidate_origin(receipt,row,graph.profile);
        assert(receipt.at("profiles").at(graph.profile).at("auxiliary")==row.at("auxiliary"));
    }
    assert(receipt.at("auxiliary").size()==2 && !fs::exists(root/"cx-generated"));
}
