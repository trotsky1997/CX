// SPDX-License-Identifier: Apache-2.0
#include "cmake_frontend.hpp"
#include <cassert>
#include <chrono>
using namespace cx;
using namespace cx::migration;
using namespace cx::migration::cmake;
int main() {
    const auto root=fs::temp_directory_path()/path("cx-migration-string-config-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    assert(fs::create_directory(root));
    struct Cleanup{Path root;~Cleanup(){std::error_code e;fs::remove_all(root,e);}} cleanup{root};
    Options opt;opt.arg="cmake";Context ctx(root,opt);Scope sc;sc.dir=root;sc.binary=root/"cx-generated/Debug";
    const Location at{"CMakeLists.txt",8,3};
    sc.put("VALUE","42");sc.put("QUOTE","a\"b");sc.put("ON_FLAG","ON");sc.put("ROOT",u8(root));
    configure_string(ctx,sc,{"CONFIGURE","@VALUE@:${VALUE}:@MISSING@","out"},at);
    assert(sc.value("out")=="42:42:");
    configure_string(ctx,sc,{"CONFIGURE","@QUOTE@:${VALUE}","out","@ONLY","ESCAPE_QUOTES"},at);
    assert(sc.value("out")=="a\\\"b:${VALUE}");
    configure_string(ctx,sc,{"CONFIGURE","#cmakedefine01 ON_FLAG\n@VALUE@","out"},at);
    assert(sc.value("out")=="#define ON_FLAG 1\n42");
    configure_string(ctx,sc,{"CONFIGURE","@ROOT@/include","out"},at);
    assert(sc.value("out")==u8(root/"include"));
    configure_string(ctx,sc,{"CONFIGURE","","out"},at);
    assert(sc.value("out").empty());
    auto reject=[&](const Strings& args) {
        bool rejected=false;
        try {configure_string(ctx,sc,args,at);} catch(const internal::Failure& e) {
            assert(e.code=="migration-syntax");
            const auto& d=e.evidence.at("diagnostics").at(0);
            assert(d.at("file")==at.file && d.at("line")==at.line);
            rejected=true;
        }
        assert(rejected && sc.value("out").empty());
    };
    reject({"CONFIGURE","x"});reject({"CONFIGURE","x",""});
    reject({"CONFIGURE","x","out","NEWLINE_STYLE","LF"});
    assert(ctx.generated.empty() && !fs::exists(root/"cx-generated"));
}
