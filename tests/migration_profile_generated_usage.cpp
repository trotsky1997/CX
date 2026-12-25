// SPDX-License-Identifier: Apache-2.0
#include "migration_ir.hpp"
#include <cassert>
#include <chrono>
using namespace cx;
using namespace cx::migration;
int main() {
    const auto nonce=std::chrono::steady_clock::now().time_since_epoch().count();
    const auto root=fs::temp_directory_path()/path("cx-migration-profile-usage-"+std::to_string(nonce));
    assert(fs::create_directory(root));
    struct Cleanup { Path root; ~Cleanup(){std::error_code e; fs::remove_all(root,e);} } cleanup{root};
    Options options; options.arg="cmake";
    Context ctx(root,options);
    const string gen_dir="cx-generated/gen";
    const string source_dir="cx-generated/static";
    const string prefix_neighbor="cx-generated/generate";
    const string header=gen_dir+"/config.hpp";
    const string ordinary=source_dir+"/ordinary.hpp";
    auto evaluate=[&](const string& profile,bool varying) {
        Graph g; g.profile=profile;
        Target t; t.name="probe"; t.kind="app"; t.output="probe";
        t.origin={"CMakeLists.txt",19,3};
        t.common.includes={"cx-generated",gen_dir,source_dir,prefix_neighbor,"include"};
        t.common.system={source_dir,gen_dir};
        Usage per;
        per.includes={source_dir,gen_dir}; per.system={prefix_neighbor,gen_dir};
        t.units={{"main.cpp",t.origin,per,false}};
        t.auxiliary={header,ordinary};
        t.provenance.push_back({{"fileSet","headers"},
                                {"baseDirectories",Strings{gen_dir,source_dir,prefix_neighbor}},
                                {"files",Strings{header,ordinary}}});
        g.targets.emplace("probe",t); g.roots={"probe"};
        ctx.generated={{header,varying?profile:"same"}};
        return g;
    };
    auto same=evaluate_profiles(ctx,{"Debug","Release"},[&](const string& p){return evaluate(p,false);});
    assert(same[0].targets.at("probe").common.includes==Strings({"cx-generated",gen_dir,source_dir,prefix_neighbor,"include"}));
    assert(ctx.generated.size()==1 && ctx.generated.contains(header));
    auto split=evaluate_profiles(ctx,{"Debug","Release"},[&](const string& p){return evaluate(p,true);});
    for(const auto& g:split) {
        auto prefix="cx-generated/"+g.profile;
        auto generated=prefix+"/gen";
        auto moved=generated+"/config.hpp";
        const auto& t=g.targets.at("probe");
        assert(t.common.includes==Strings({prefix,generated,source_dir,prefix_neighbor,"include"}));
        assert(t.common.system==Strings({source_dir,generated}));
        assert(t.units[0].options.includes==Strings({source_dir,generated}));
        assert(t.units[0].options.system==Strings({prefix_neighbor,generated}));
        assert(t.auxiliary==Strings({moved,ordinary}));
        assert(t.provenance[0].at("baseDirectories")==Json::array({generated,source_dir,prefix_neighbor}));
        assert(t.provenance[0].at("files")==Json::array({moved,ordinary}));
        assert(ctx.generated.at(moved)==g.profile);
    }
    assert(ctx.generated.size()==2);
}
