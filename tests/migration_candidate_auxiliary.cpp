// SPDX-License-Identifier: Apache-2.0
#include "migration_ir.hpp"
#include <cassert>
#include <chrono>
using namespace cx;
using namespace cx::migration;
int main() {
    const auto nonce=std::chrono::steady_clock::now().time_since_epoch().count();
    const auto root=fs::temp_directory_path()/path("cx-migration-candidate-auxiliary-"+std::to_string(nonce));
    assert(fs::create_directory(root));
    struct Cleanup { Path root; ~Cleanup(){std::error_code e; fs::remove_all(root,e);} } cleanup{root};
    Options options; options.arg="cmake";
    Context ctx(root,options);
    const Location at{"CMakeLists.txt",45,1};
    auto eval=[&](const string& profile) {
        Graph graph; graph.profile=profile;
        Target target; target.name="probe"; target.kind="app"; target.output="probe"; target.origin=at;
        target.units={{"main.cpp",at,{},false}};
        target.auxiliary={"common.hpp","cx-generated/config.hpp",
                          profile=="Debug"?"debug-data.txt":"release-data.txt"};
        graph.targets.emplace("probe",target); graph.roots={"probe"};
        ctx.emit("cx-generated/config.hpp",profile,at);
        return graph;
    };
    auto planned=evaluate_profiles(ctx,{"Release","Debug"},eval);
    Json origin;
    for(const auto& graph:planned) {
        const auto row=graph.data().at("targets").at(0);
        record_candidate_origin(origin,row,graph.profile);
        assert(origin.at("profiles").at(graph.profile).at("auxiliary")==row.at("auxiliary"));
        assert(origin.at("profiles").at(graph.profile).at("sources")==row.at("sources"));
    }
    assert(origin.at("auxiliary")==Json::array({"common.hpp","cx-generated/Release/config.hpp","release-data.txt",
                                              "cx-generated/Debug/config.hpp","debug-data.txt"}));
    assert(origin.at("target")=="probe" && origin.at("output")=="probe");
    Json single;
    const auto row=planned[0].data().at("targets").at(0);
    record_candidate_origin(single,row,planned[0].profile);
    assert(single.at("auxiliary")==row.at("auxiliary"));
    assert(single.at("profiles").at("Release").at("auxiliary")==row.at("auxiliary"));
    record_candidate_origin(single,row,"Release");
    assert(single.at("auxiliary")==row.at("auxiliary"));
    for(auto change : {"target","install"}) {
        auto mismatched=row;
        if(string(change)=="target") mismatched["name"]="other";
        else mismatched["install"]=Json::array({"bin"});
        bool rejected=false;
        try {record_candidate_origin(single,mismatched,"Debug");}
        catch(const cx::internal::Failure& e) {
            assert(e.code=="migration-blocked");
            assert(string(e.what()).find("incompatible target or installation metadata")!=string::npos);
            rejected=true;
        }
        assert(rejected);
    }
    assert(!single.at("profiles").contains("Debug"));
}
