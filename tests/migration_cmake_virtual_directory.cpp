// SPDX-License-Identifier: Apache-2.0
#include "migration_ir.hpp"
#include <cassert>
#include <chrono>
using namespace cx;
using namespace cx::migration;
int main() {
    auto root=fs::temp_directory_path()/path("cx-migration-virtual-dir-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    assert(fs::create_directory(root));
    struct Cleanup{Path root;~Cleanup(){std::error_code e;fs::remove_all(root,e);}} cleanup{root};
    Options opt; opt.arg="cmake"; Context ctx(root,opt); Location at{"CMakeLists.txt",8,1};
    const auto rel="cx-generated/Debug/empty/nested";
    assert(!ctx.available(root/path(rel),at,true));
    ctx.make_directory(root/path(rel),at);
    ctx.make_directory(root/path(rel),at);
    assert(ctx.virtual_directories==std::set<string>{rel});
    assert(ctx.available(root/path(rel),at,true));
    assert(ctx.available(root/path("cx-generated/Debug/empty"),at,true));
    assert(!ctx.available(root/path(rel),at,false));
    assert(ctx.file(root,rel,at,true)==rel);
    assert(!fs::exists(root/"cx-generated"));
    ctx.emit("cx-generated/Debug/empty/nested/config.hpp","body",at);
    auto reject=[&](auto action,const string& code) {
        bool rejected=false;
        try {action();} catch(const internal::Failure& e){assert(e.code==code);rejected=true;}
        assert(rejected);
    };
    reject([&]{ctx.emit("cx-generated/Debug/empty","bad",at);},"migration-path");
    reject([&]{ctx.make_directory(root/"cx-generated/Debug/empty/nested/config.hpp/sub",at);},"migration-path");
    reject([&]{(void)ctx.declare_output(root,"cx-generated/Debug/empty/nested",at);},"migration-generator");
    reject([&]{ctx.make_directory(root/"not-generated",at);},"migration-side-effect");
    assert(ctx.declare_output(root,"cx-generated/Debug/empty/nested/future.cpp",at)=="cx-generated/Debug/empty/nested/future.cpp");
    reject([&]{ctx.make_directory(root/"cx-generated/Debug/empty/nested/future.cpp/sub",at);},"migration-path");

}
