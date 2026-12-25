// SPDX-License-Identifier: Apache-2.0
#include "migration_ir.hpp"
#include <cassert>
#include <chrono>
using namespace cx;
using namespace cx::migration;
int main() {
    const auto nonce=std::chrono::steady_clock::now().time_since_epoch().count();
    const auto root=fs::temp_directory_path()/path("cx-migration-profile-include-base-"+std::to_string(nonce));
    assert(fs::create_directory(root));
    struct Cleanup { Path root; ~Cleanup(){std::error_code e; fs::remove_all(root,e);} } cleanup{root};
    Options options; options.arg="cmake";
    Context ctx(root,options);
    const Location loc{"CMakeLists.txt",45,1};
    auto eval=[&](const string& profile,bool mixed) {
        Graph graph; graph.profile=profile;
        const auto isolated="cx-generated/"+profile;
        Target target; target.name="probe"; target.kind="app"; target.output="probe"; target.origin=loc;
        target.common.includes={"before","cx-generated",isolated,"after"};
        target.common.system={"cx-generated","cx-generated-neighbor"};
        Usage per;
        per.includes={"cx-generated","ordinary",isolated};
        per.system={"before","cx-generated"};
        target.units={{"main.cpp",loc,per,false}};
        graph.targets.emplace("probe",target); graph.roots={"probe"};
        ctx.emit(isolated+"/already.hpp",profile,loc);
        if(mixed) ctx.emit("cx-generated/generic.hpp",profile,loc);
        return graph;
    };
    auto fixed=evaluate_profiles(ctx,{"Debug","Release"},[&](const string& p){return eval(p,false);});
    for(const auto& graph:fixed) {
        auto isolated="cx-generated/"+graph.profile;
        const auto& t=graph.targets.at("probe");
        assert(t.common.includes==Strings({"before","cx-generated",isolated,"after"}));
        assert(t.common.system==Strings({"cx-generated","cx-generated-neighbor"}));
        assert(t.units[0].options.includes==Strings({"cx-generated","ordinary",isolated}));
        assert(t.units[0].options.system==Strings({"before","cx-generated"}));
        assert(ctx.generated.at(isolated+"/already.hpp")==graph.profile);
    }
    auto mixed=evaluate_profiles(ctx,{"Release","Debug"},[&](const string& p){return eval(p,true);});
    for(const auto& graph:mixed) {
        auto isolated="cx-generated/"+graph.profile;
        const auto& t=graph.targets.at("probe");
        assert(t.common.includes==Strings({"before","cx-generated",isolated,"after"}));
        assert(t.common.system==Strings({"cx-generated",isolated,"cx-generated-neighbor"}));
        assert(t.units[0].options.includes==Strings({"cx-generated",isolated,"ordinary"}));
        assert(t.units[0].options.system==Strings({"before","cx-generated",isolated}));
        assert(ctx.generated.at(isolated+"/already.hpp")==graph.profile);
        assert(ctx.generated.at(isolated+"/generic.hpp")==graph.profile);
    }
}
