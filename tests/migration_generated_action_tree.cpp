// SPDX-License-Identifier: Apache-2.0
#include "migration_ir.hpp"
#include <cassert>
#include <chrono>
using namespace cx;
using namespace cx::migration;
int main() {
    const auto nonce=std::chrono::steady_clock::now().time_since_epoch().count();
    const auto root=fs::temp_directory_path()/path("cx-migration-action-tree-"+std::to_string(nonce));
    assert(fs::create_directory(root));
    struct Cleanup { Path root; ~Cleanup(){std::error_code e; fs::remove_all(root,e);} } cleanup{root};
    Options options; options.arg="cmake";
    Context ctx(root,options); const Location at{"CMakeLists.txt",15,2};
    auto declare=[&](const string& name){return ctx.declare_output(root,name,at);};
    auto emit=[&](const string& name){ctx.emit(name,"text",at);};
    auto reject=[&](auto action,const string& message){
        bool rejected=false;
        try { action(); }
        catch(const cx::internal::Failure& e) {
            assert(e.code=="migration-generator");
            assert(e.evidence.at("diagnostics").at(0).at("message")==message);
            rejected=true;
        }
        assert(rejected);
    };
    emit("cx-generated/config/header");
    assert(declare("cx-generated/config/other")=="cx-generated/config/other");
    assert(declare("cx-generated//config/other")=="cx-generated/config/other");
    assert(declare("cx-generated/config-extra")=="cx-generated/config-extra");
    emit("cx-generated/config-extra-sibling");
    assert(ctx.declared_outputs.size()==2 && ctx.generated.size()==2);
    for(const string name:{"cx-generated/config","cx-generated/config/header","cx-generated/config/header/child"})
        reject([&]{(void)declare(name);},"an action output collides with a configured file: "+name);
    for(const string name:{"cx-generated/config/other","cx-generated/config","cx-generated/config/other/child"})
        reject([&]{emit(name);},"a configured file collides with an action output: "+name);
    for(const string name:{"cx-generated/config-extra/child","cx-generated/config"})
        reject([&]{(void)declare(name);}, "an action output "+(name=="cx-generated/config"?
            string("collides with a configured file: "):string("conflicts with another action output path: "))+name);
    assert(declare("cx-generated/output/nested")=="cx-generated/output/nested");
    reject([&]{(void)declare("cx-generated/output");},
        "an action output conflicts with another action output path: cx-generated/output");
    assert(ctx.generated.size()==2 && ctx.declared_outputs.size()==3);
}
