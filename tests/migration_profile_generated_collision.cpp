// SPDX-License-Identifier: Apache-2.0
#include "migration_ir.hpp"
#include <cassert>
#include <chrono>
using namespace cx;
using namespace cx::migration;
int main() {
    const auto nonce=std::chrono::steady_clock::now().time_since_epoch().count();
    const auto root=fs::temp_directory_path()/path("cx-migration-profile-collision-"+std::to_string(nonce));
    assert(fs::create_directory(root));
    struct Cleanup { Path root; ~Cleanup(){std::error_code e; fs::remove_all(root,e);} } cleanup{root};
    Options options; options.arg="cmake";
    Context ctx(root,options);
    auto eval=[&](const string& profile,int mode) {
        Graph g; g.profile=profile;
        Target t; t.name="probe"; t.kind="app"; t.output="probe";
        t.origin={"CMakeLists.txt",19,3}; t.units={{"main.cpp",t.origin,{},false}};
        t.common.includes={"cx-generated"};
        t.auxiliary={"cx-generated/config.hpp"};
        g.targets.emplace("probe",t); g.roots={"probe"};
        ctx.generated={{"cx-generated/config.hpp",profile}};
        if(mode==1) { // A distinct pre-isolated path does not collide.
            ctx.generated["cx-generated/"+profile+"/extra.hpp"]="extra";
        } else if(mode==2 && profile=="Debug") {
            ctx.generated["cx-generated/Debug/config.hpp"]="other content";
        } else if(mode==3 && profile=="Release") {
            ctx.generated["cx-generated/Release/config.hpp"]=profile; // even equal contents are distinct paths.
        } else if(mode==4) { // Identical across profiles: no relocation, independent original identities.
            ctx.generated["cx-generated/config.hpp"]="same";
            ctx.generated["cx-generated/Debug/config.hpp"]="separate";
        }
        return g;
    };
    auto ordinary=evaluate_profiles(ctx,{"Debug","Release"},[&](const string& p){return eval(p,0);});
    assert(ctx.generated.size()==2 && ctx.generated.at("cx-generated/Debug/config.hpp")=="Debug");
    assert(ordinary[1].targets.at("probe").auxiliary==Strings{"cx-generated/Release/config.hpp"});
    auto extra=evaluate_profiles(ctx,{"Release","Debug"},[&](const string& p){return eval(p,1);});
    assert(ctx.generated.size()==4 && ctx.generated.at("cx-generated/Debug/extra.hpp")=="extra");
    assert(extra[0].profile=="Release");
    auto shared=evaluate_profiles(ctx,{"Debug","Release"},[&](const string& p){return eval(p,4);});
    assert(ctx.generated.size()==2 && ctx.generated.at("cx-generated/config.hpp")=="same");
    assert(shared[0].targets.at("probe").auxiliary==Strings{"cx-generated/config.hpp"});
    auto rejects=[&](int choice,const char* expected) {
        bool rejected=false;
        try { (void)evaluate_profiles(ctx,{"Debug","Release"},[&](const string& p){return eval(p,choice);}); }
        catch(const cx::internal::Failure& e) {
            assert(e.code=="migration-path");
            const auto& d=e.evidence.at("diagnostics").at(0);
            assert(d.at("file")=="CMakeLists.txt" && d.at("message")==expected);
            rejected=true;
        }
        assert(rejected);
    };
    rejects(2,"profile output collides with another generated path cx-generated/Debug/config.hpp");
    rejects(3,"profile output collides with another generated path cx-generated/Release/config.hpp");
}
