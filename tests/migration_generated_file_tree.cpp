// SPDX-License-Identifier: Apache-2.0
#include "migration_ir.hpp"
#include <cassert>
#include <chrono>
using namespace cx;
using namespace cx::migration;
int main() {
    const auto nonce=std::chrono::steady_clock::now().time_since_epoch().count();
    const auto root=fs::temp_directory_path()/path("cx-migration-file-tree-"+std::to_string(nonce));
    assert(fs::create_directory(root));
    struct Cleanup { Path root; ~Cleanup(){std::error_code e; fs::remove_all(root,e);} } cleanup{root};
    Options options; options.arg="cmake";
    Context ctx(root,options);
    const Location at{"CMakeLists.txt",15,2};
    auto rejects = [&](auto action, const string& name) {
        bool rejected=false;
        try { action(); }
        catch(const cx::internal::Failure& e) {
            assert(e.code=="migration-path");
            const auto& d=e.evidence.at("diagnostics").at(0);
            assert(d.at("message")=="configured file path conflicts with another generated file "+name);
            rejected=true;
        }
        assert(rejected);
    };
    ctx.emit("cx-generated/config","one",at);
    ctx.emit("cx-generated/config","one",at);
    ctx.emit("cx-generated/config-more/file","two",at);
    ctx.emit("cx-generated/nested/header","three",at);
    ctx.emit("cx-generated/nested/sibling","four",at);
    assert(ctx.generated.size()==4);
    rejects([&]{ctx.emit("cx-generated/config/header","bad",at);},"cx-generated/config/header");
    rejects([&]{ctx.emit("cx-generated/nested","bad",at);},"cx-generated/nested");
    rejects([&]{ctx.emit("cx-generated//config","bad",at);},"cx-generated//config");
    assert(ctx.generated.size()==4);
    auto eval=[&](const string& profile,bool conflict) {
        Graph graph; graph.profile=profile;
        ctx.emit("cx-generated/config",profile,at);
        ctx.emit("cx-generated/"+profile+(conflict?"/config/header":"/config-other/header"),"text",at);
        return graph;
    };
    (void)evaluate_profiles(ctx,{"Debug","Release"},[&](const string& p){return eval(p,false);});
    assert(ctx.generated.size()==4);
    rejects([&]{(void)evaluate_profiles(ctx,{"Debug","Release"},[&](const string& p){return eval(p,true);});},
            "cx-generated/Debug/config");
}
