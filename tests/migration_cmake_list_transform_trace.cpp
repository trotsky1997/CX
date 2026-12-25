// SPDX-License-Identifier: Apache-2.0
#include "cmake_frontend.hpp"
#include <cassert>
#include <chrono>
using namespace cx;
using namespace cx::migration;
using namespace cx::migration::cmake;
int main() {
    const auto root=fs::temp_directory_path()/path("cx-migration-list-transform-trace-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    assert(fs::create_directory(root));
    struct Cleanup{Path root;~Cleanup(){std::error_code e;fs::remove_all(root,e);}} cleanup{root};
    fs::create_directory(root/"src");
    for(const auto& name: {"main.cpp","debug.cpp","release.cpp"}) write(root/"src"/name,"// local source\n");
    Options opt;opt.arg="cmake";Context ctx(root,opt);Location at{"CMakeLists.txt",12,2};
    auto graphs=evaluate_profiles(ctx,{"Debug","Release"},[&](const string& profile){
        Scope sc;sc.dir=root;sc.binary=root/path("cx-generated/"+profile);
        sc.put("FILES",profile=="Debug"?" MAIN.CPP ; DEBUG.CPP ":" MAIN.CPP ; RELEASE.CPP ");
        list_transform(sc,{"TRANSFORM","FILES","STRIP","OUTPUT_VARIABLE","SOURCES"},at,ctx);
        list_transform(sc,{"TRANSFORM","SOURCES","TOLOWER"},at,ctx);
        list_transform(sc,{"TRANSFORM","SOURCES","PREPEND","src/"},at,ctx);
        assert(sc.value("FILES").starts_with(" MAIN.CPP "));
        Target target;target.name="probe";target.kind="app";target.output="probe";target.origin=at;
        for(const auto& file:list(sc.value("SOURCES"))) target.units.push_back({ctx.file(root,file,at),at,{},false});
        Graph g;g.profile=profile;g.targets.emplace("probe",target);g.roots={"probe"};
        return g;
    });
    Json receipt;
    for(const auto& graph:graphs) {
        auto row=graph.data().at("targets").at(0);
        auto wanted=Json::array({"src/main.cpp",graph.profile=="Debug"?"src/debug.cpp":"src/release.cpp"});
        assert(row.at("config").at("native").at("sources")==wanted);
        record_candidate_origin(receipt,row,graph.profile);
        const auto& sources=receipt.at("profiles").at(graph.profile).at("sources");
        assert(sources.size()==2 && sources.at(0).at("file")==wanted.at(0) && sources.at(1).at("file")==wanted.at(1));
    }
    assert(ctx.generated.empty() && !fs::exists(root/"cx-generated"));
}
