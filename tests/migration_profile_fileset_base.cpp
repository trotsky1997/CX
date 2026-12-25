// SPDX-License-Identifier: Apache-2.0
#include "migration_ir.hpp"
#include <cassert>
#include <chrono>
using namespace cx;
using namespace cx::migration;
int main() {
    const auto nonce=std::chrono::steady_clock::now().time_since_epoch().count();
    const auto root=fs::temp_directory_path()/path("cx-migration-profile-fileset-"+std::to_string(nonce));
    assert(fs::create_directory(root));
    struct Cleanup { Path root; ~Cleanup(){std::error_code e; fs::remove_all(root,e);} } cleanup{root};
    Options options; options.arg="cmake";
    Context ctx(root,options);
    const Location at{"CMakeLists.txt",32,1};
    const string base="cx-generated/headers", configured=base+"/config.hpp", ordinary=base+"/common.hpp";
    const string unrelated=base+"-neighbor/header.hpp", isolated="cx-generated/Debug/already.hpp";
    auto eval=[&](const string& profile,bool differing) {
        Graph graph; graph.profile=profile;
        Target target; target.name="probe"; target.kind="app"; target.output="probe"; target.origin=at;
        auto set=[&](const string& id,const Strings& dirs,const Strings& members) {
            target.provenance.push_back({{"fileSet",id},{"baseDirectories",dirs},{"files",members}});
        };
        set("mixed",{base,"cx-generated/headers-neighbor"},{configured,ordinary,unrelated});
        set("ordinary",{base},{ordinary});
        set("generated",{base},{configured});
        set("empty",{base},{});
        if(profile=="Debug") set("already",{"cx-generated/Debug"},{isolated});
        graph.targets.emplace("probe",target); graph.roots={"probe"};
        ctx.emit(configured,differing?profile:"same",at);
        if(profile=="Debug" && differing) ctx.emit(isolated,"already",at);
        return graph;
    };
    auto shared=evaluate_profiles(ctx,{"Debug","Release"},[&](const string& p){return eval(p,false);});
    for(const auto& graph:shared) {
        const auto& prov=graph.targets.at("probe").provenance;
        assert(prov.at(0).at("baseDirectories")==Json::array({base,"cx-generated/headers-neighbor"}));
        assert(prov.at(0).at("files")==Json::array({configured,ordinary,unrelated}));
    }
    auto split=evaluate_profiles(ctx,{"Debug","Release"},[&](const string& p){return eval(p,true);});
    for(const auto& graph:split) {
        const auto& prov=graph.targets.at("probe").provenance;
        const auto moved="cx-generated/"+graph.profile+"/headers";
        assert(prov.at(0).at("baseDirectories")==Json::array({base,moved,"cx-generated/headers-neighbor"}));
        assert(prov.at(0).at("files")==Json::array({moved+"/config.hpp",ordinary,unrelated}));
        assert(prov.at(1).at("baseDirectories")==Json::array({base}));
        assert(prov.at(1).at("files")==Json::array({ordinary}));
        assert(prov.at(2).at("baseDirectories")==Json::array({moved}));
        assert(prov.at(2).at("files")==Json::array({moved+"/config.hpp"}));
        assert(prov.at(3).at("baseDirectories")==Json::array({base}));
        assert(prov.at(3).at("files").empty());
        if(graph.profile=="Debug") {
            assert(prov.at(4).at("baseDirectories")==Json::array({"cx-generated/Debug"}));
            assert(prov.at(4).at("files")==Json::array({isolated}));
        }
    }
}
