// SPDX-License-Identifier: Apache-2.0
#include "cmake_frontend.hpp"
#include <cassert>
#include <chrono>
using namespace cx;
using namespace cx::migration;
using namespace cx::migration::cmake;
int main() {
    const auto root=fs::temp_directory_path()/path("cx-migration-list-regex-trace-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    assert(fs::create_directory(root));struct Cleanup{Path root;~Cleanup(){std::error_code e;fs::remove_all(root,e);}} cleanup{root};
    for(const auto& name: {"src/main.cpp","shared.cpp","src/debug.cpp","src/release.cpp"}) {
        auto file=root/path(name);fs::create_directories(file.parent_path());write(file,"// local source\n");
    }
    Options opt;opt.arg="cmake";Context ctx(root,opt);Location at{"CMakeLists.txt",12,2};
    auto graphs=evaluate_profiles(ctx,{"Debug","Release"},[&](const string& profile){
        Scope sc;sc.dir=root;sc.binary=root/path("cx-generated/"+profile);
        sc.put("FILES",profile=="Debug"?"MAIN.CPP;shared.cpp;DEBUG.CPP":"MAIN.CPP;shared.cpp;RELEASE.CPP");
        list_transform(sc,{"TRANSFORM","FILES","TOLOWER","REGEX","[.]CPP$","OUTPUT_VARIABLE","SOURCES"},at,ctx);
        list_transform(sc,{"TRANSFORM","SOURCES","PREPEND","src/","REGEX","^(main|debug|release)[.]cpp$"},at,ctx);
        assert(sc.value("FILES").starts_with("MAIN.CPP;shared.cpp;"));
        Target target;target.name="probe";target.kind="app";target.output="probe";target.origin=at;
        for(const auto& file:list(sc.value("SOURCES"))) target.units.push_back({ctx.file(root,file,at),at,{},false});
        Graph g;g.profile=profile;g.targets.emplace("probe",target);g.roots={"probe"};return g;
    });
    Json receipt;
    for(const auto& graph:graphs) {
        const auto row=graph.data().at("targets").at(0);
        const auto expected=Json::array({"src/main.cpp","shared.cpp",graph.profile=="Debug"?"src/debug.cpp":"src/release.cpp"});
        assert(row.at("config").at("native").at("sources")==expected);
        record_candidate_origin(receipt,row,graph.profile);
        const auto& records=receipt.at("profiles").at(graph.profile).at("sources");
        assert(records.size()==3);
        for(size_t i=0;i<records.size();++i) assert(records.at(i).at("file")==expected.at(i));
    }
    assert(ctx.generated.empty() && !fs::exists(root/"cx-generated"));
}
