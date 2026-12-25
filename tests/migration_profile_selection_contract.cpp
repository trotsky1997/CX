// SPDX-License-Identifier: Apache-2.0
#include "migration_ir.hpp"
#include <cassert>
#include <chrono>
using namespace cx;
using namespace cx::migration;
int main() {
    // Own a distinct fixture directory; profile projection does not write generated files.
    const auto nonce=std::chrono::steady_clock::now().time_since_epoch().count();
    const auto root=fs::temp_directory_path()/path("cx-migration-profile-contract-"+std::to_string(nonce));
    assert(fs::create_directory(root));
    struct Cleanup { Path root; ~Cleanup(){std::error_code e; fs::remove_all(root,e);} } cleanup{root};
    Options options; options.arg="cmake";
    Context ctx(root,options);
    auto eval=[&](const string& profile,bool varying) {
        Graph g; g.profile=profile;
        Target t; t.name="probe"; t.kind="app"; t.output="probe";
        t.origin={"CMakeLists.txt",19,3};
        t.units={{"cx-generated/config.cpp",t.origin,{},false}};
        t.common.includes={"cx-generated"};
        t.auxiliary={"cx-generated/config.hpp"};
        g.targets.emplace("probe",t); g.roots={"probe"};
        ctx.generated={{"cx-generated/config.cpp","fixture"},
                       {"cx-generated/config.hpp", varying?profile:"same"}};
        return g;
    };
    for(const auto* p : {"Debug","Release","MinSizeRel","RelWithDebInfo","ReleaseDbg"}) {
        auto row=evaluate_profiles(ctx,{p},[&](const string& mode){return eval(mode,false);});
        assert(row.size()==1 && row[0].profile==p && ctx.generated.contains("cx-generated/config.cpp"));
    }
    auto same=evaluate_profiles(ctx,{"Debug","Release"},[&](const string& mode){return eval(mode,false);});
    assert(same[0].targets.at("probe").units[0].file=="cx-generated/config.cpp");
    assert(ctx.generated.size()==2 && ctx.generated.at("cx-generated/config.hpp")=="same");
    auto distinct=evaluate_profiles(ctx,{"Release","Debug"},[&](const string& mode){return eval(mode,true);});
    assert(distinct[0].profile=="Release" && distinct[1].profile=="Debug" && ctx.generated.size()==4);
    for(const auto& row:distinct) {
        const string dir="cx-generated/"+row.profile;
        const auto& t=row.targets.at("probe");
        assert(t.units[0].file==dir+"/config.cpp" && t.common.includes==Strings{dir});
        assert(t.auxiliary==Strings{dir+"/config.hpp"});
        assert(ctx.generated.at(dir+"/config.hpp")==row.profile);
    }
    auto rejects=[&](Strings profiles,const char* msg,bool mismatch) {
        size_t calls=0; bool rejected=false;
        try { (void)evaluate_profiles(ctx,profiles,[&](const string& mode){
            ++calls; return eval(mismatch?"Other":mode,false);
        }); }
        catch (const cx::internal::Failure& e) {
            assert(e.code=="migration-matrix");
            const auto& d=e.evidence.at("diagnostics").at(0);
            assert(d.at("file")=="CMakeLists.txt" && d.at("message")==msg);
            rejected=true;
        }
        assert(rejected && calls==(mismatch?1:0));
    };
    rejects({},"select one migration configuration or a Debug and Release pair",false);
    rejects({"Debug","Release","MinSizeRel"},"select one migration configuration or a Debug and Release pair",false);
    rejects({"Debug","Debug"},"two migration configurations must be Debug and Release",false);
    rejects({"Debug","MinSizeRel"},"two migration configurations must be Debug and Release",false);
    rejects({""},"unsupported represented migration configuration",false);
    rejects({"../outside"},"unsupported represented migration configuration",false);
    rejects({"Debug"},"represented migration graph does not match the selected configuration",true);
}
