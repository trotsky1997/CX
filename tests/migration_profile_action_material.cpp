// SPDX-License-Identifier: Apache-2.0
#include "migration_ir.hpp"
#include <cassert>
#include <chrono>
using namespace cx;
using namespace cx::migration;
int main() {
    const auto nonce=std::chrono::steady_clock::now().time_since_epoch().count();
    const auto root=fs::temp_directory_path()/path("cx-migration-profile-action-material-"+std::to_string(nonce));
    assert(fs::create_directory(root));
    struct Cleanup { Path root; ~Cleanup(){std::error_code e; fs::remove_all(root,e);} } cleanup{root};
    Options options; options.arg="cmake";
    Context ctx(root,options);
    const Location origin{"CMakeLists.txt",71,4};
    auto evaluate=[&](const string& profile,int mode) {
        Graph graph; graph.profile=profile;
        Target target; target.name="probe"; target.output="probe"; target.kind="app";
        target.origin=origin;
        GeneratorAction action;
        action.id="action-"+profile; action.program="generator";
        action.origin=origin;
        const auto rootdir="cx-generated/"+profile;
        if(mode==4) {
            ctx.emit("cx-generated/shared/config", "same", origin);
            action.inputs={"cx-generated/shared/config"};
        } else {
            ctx.emit("cx-generated/config/header", profile, origin);
        }
        action.outputs={rootdir+"/result"};
        if(mode==1 && profile=="Release") action.outputs={"cx-generated/Debug/config/header"};
        if(mode==2 && profile=="Debug") action.outputs={"cx-generated/Release/config"};
        if(mode==3 && profile=="Debug") action.depfile="cx-generated/Release/config/header/deps";
        for(const auto& out:action.outputs) (void)ctx.declare_output(root,out,origin);
        if(!action.depfile.empty()) (void)ctx.declare_output(root,action.depfile,origin);
        graph.generators.push_back(action); target.generators.push_back(action);
        graph.targets.emplace("probe",target); graph.roots={"probe"};
        return graph;
    };
    auto valid=evaluate_profiles(ctx,{"Debug","Release"},[&](const string& p){return evaluate(p,0);});
    assert(ctx.generated.size()==2 && ctx.generated.at("cx-generated/Debug/config/header")=="Debug");
    for(const auto& g:valid) {
        assert(g.generators.at(0).outputs==Strings{"cx-generated/"+g.profile+"/result"});
        assert(g.targets.at("probe").generators.at(0).outputs==g.generators.at(0).outputs);
    }
    auto shared=evaluate_profiles(ctx,{"Debug","Release"},[&](const string& p){return evaluate(p,4);});
    assert(ctx.generated.size()==1);
    assert(shared[1].generators.at(0).inputs==Strings{"cx-generated/shared/config"});
    auto reject=[&](int mode,const string& config,const string& out,const Strings& profiles){
        bool rejected=false;
        try {(void)evaluate_profiles(ctx,profiles,[&](const string& p){return evaluate(p,mode);});}
        catch(const cx::internal::Failure& e) {
            assert(e.code=="migration-generator");
            const auto& d=e.evidence.at("diagnostics").at(0);
            assert(d.at("file")==origin.file && d.at("line")==71);
            assert(d.at("message")=="configured material conflicts with a "+config+" action output: "+out);
            rejected=true;
        }
        assert(rejected);
    };
    reject(1,"Release","cx-generated/Debug/config/header",{"Debug","Release"});
    reject(2,"Debug","cx-generated/Release/config",{"Release","Debug"});
    reject(3,"Debug","cx-generated/Release/config/header/deps",{"Debug","Release"});
    // The same declaration is valid when its other configuration's material
    // is not among the selected candidate's output tree.
    auto single=evaluate_profiles(ctx,{"Release"},[&](const string& p){return evaluate(p,1);});
    assert(ctx.generated.size()==1 && single[0].generators[0].outputs==Strings{"cx-generated/Debug/config/header"});
}
