// SPDX-License-Identifier: Apache-2.0
#include "cmake_frontend.hpp"
#include <cassert>
#include <chrono>
using namespace cx;
using namespace cx::migration;
using namespace cx::migration::cmake;
int main() {
    const auto root=fs::temp_directory_path()/path("cx-migration-list-sort-trace-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    assert(fs::create_directory(root));
    struct Cleanup{Path root;~Cleanup(){std::error_code e;fs::remove_all(root,e);}} cleanup{root};
    for(const auto& name: {"z/Alpha.cpp","a/beta.cpp","m/Gamma.cpp"}) {
        auto file=root/path(name);fs::create_directories(file.parent_path());write(file,"// local source\n");
    }
    Options opt;opt.arg="cmake";Context ctx(root,opt);Location at{"CMakeLists.txt",12,2};
    auto graphs=evaluate_profiles(ctx,{"Debug","Release"},[&](const string& profile){
        Scope sc;sc.dir=root;sc.binary=root/path("cx-generated/"+profile);
        sc.put("FILES","z/Alpha.cpp;a/beta.cpp;m/Gamma.cpp");
        list_sort(sc,{"SORT","FILES","COMPARE","FILE_BASENAME","CASE","INSENSITIVE",
                      "ORDER",profile=="Debug"?"ASCENDING":"DESCENDING"},at,ctx);
        Target target;target.name="probe";target.kind="app";target.output="probe";target.origin=at;
        for(const auto& file:list(sc.value("FILES"))) target.units.push_back({ctx.file(root,file,at),at,{},false});
        Graph g;g.profile=profile;g.targets.emplace("probe",target);g.roots={"probe"};return g;
    });
    Json receipt;
    for(const auto& graph:graphs) {
        const auto row=graph.data().at("targets").at(0);
        const auto expected=graph.profile=="Debug"?Json::array({"z/Alpha.cpp","a/beta.cpp","m/Gamma.cpp"}):
            Json::array({"m/Gamma.cpp","a/beta.cpp","z/Alpha.cpp"});
        assert(row.at("config").at("native").at("sources")==expected);
        record_candidate_origin(receipt,row,graph.profile);
        const auto& records=receipt.at("profiles").at(graph.profile).at("sources");
        assert(records.size()==3);
        for(size_t i=0;i<records.size();++i) assert(records.at(i).at("file")==expected.at(i));
    }
    assert(ctx.generated.empty() && !fs::exists(root/"cx-generated"));
}
