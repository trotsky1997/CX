// SPDX-License-Identifier: Apache-2.0
#include "cmake_frontend.hpp"
#include <cassert>
#include <chrono>
using namespace cx;
using namespace cx::migration;
using namespace cx::migration::cmake;
int main() {
    const auto root=fs::temp_directory_path()/path("cx-migration-current-inc-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    assert(fs::create_directory(root));
    struct Cleanup{Path root;~Cleanup(){std::error_code e;fs::remove_all(root,e);}} cleanup{root};
    assert(fs::create_directory(root/"child"));
    Options options;options.arg="cmake";Context ctx(root,options);
    Scope top;top.dir=root;top.binary=root/"cx-generated/Debug";
    Scope child=top;child.dir=root/"child";child.binary=top.binary/"child";
    Model a,b,c;a.dir=b.dir=top.dir;a.binary=b.binary=top.binary;c.dir=child.dir;c.binary=child.binary;
    a.at=b.at=c.at={"CMakeLists.txt",3,1};
    std::map<string,Model> models={{"early",a},{"late",b},{"child",c}};
    top.put("CMAKE_INCLUDE_CURRENT_DIR","ON");
    capture_current_include_setting(top,models);
    assert(models.at("early").settings.at("INCLUDE_CURRENT_DIR")=="ON");
    assert(models.at("late").settings.at("INCLUDE_CURRENT_DIR")=="ON");
    assert(!models.at("child").settings.contains("INCLUDE_CURRENT_DIR"));
    child.put("CMAKE_INCLUDE_CURRENT_DIR","OFF");
    capture_current_include_setting(child,models);
    Usage u;u.includes={"ordinary","."};
    apply_current_directory_includes(ctx,models.at("early"),u);
    assert(u.includes==Strings({"cx-generated/Debug",".","ordinary"}));
    Usage disabled; disabled.includes={"ordinary"};
    apply_current_directory_includes(ctx,models.at("child"),disabled);
    assert(disabled.includes==Strings{"ordinary"});
    assert(ctx.virtual_directories==std::set<string>{"cx-generated/Debug"});
    assert(!fs::exists(root/"cx-generated"));
    top.put("CMAKE_INCLUDE_CURRENT_DIR","OFF");
    capture_current_include_setting(top,models);
    assert(models.at("late").settings.at("INCLUDE_CURRENT_DIR")=="OFF");
}
