// SPDX-License-Identifier: Apache-2.0
#include "migration_ir.hpp"
#include <cassert>
using namespace cx;
using namespace cx::migration;
int main() {
    Usage base;
    base.defines = {"VALUE=1","OTHER=4","VALUE=2","FLAG","EMPTY="};
    base.flags = {"-O0"};
    base.includes = {"src"};
    base.system = {"vendor"};
    Usage overlay;
    overlay.defines = {"VALUE=1","OTHER=4","FLAG","EMPTY=","FLAG=0","FLAG","NEW=2","NEW=2",""};
    overlay.flags = {"-O2","-O0"};
    overlay.includes = {"src","include"};
    overlay.system = {"vendor","system"};
    const auto incoming = overlay;
    base.append(overlay);
    const Strings expected = {"VALUE=1","OTHER=4","VALUE=2","FLAG","EMPTY=",
                              "VALUE=1","FLAG=0","FLAG","NEW=2"};
    assert(base.defines == expected);
    assert(base.flags == Strings({"-O0","-O2","-O0"}));
    assert(base.includes == Strings({"src","include"}));
    assert(base.system == Strings({"vendor","system"}));
    assert(overlay == incoming);
    Usage fresh;
    fresh.append(Usage{{},{"X=1","X=2","X=1","X=1","Y=","Y"}, {},{}});
    assert(fresh.defines == Strings({"X=1","X=2","X=1","Y=","Y"}));
    Usage same;
    same.defines = {"A=1","AB=2"};
    same.append(Usage{{},{"A=1","AB=2","A=2","AB=2","A=1"}, {},{}});
    assert(same.defines == Strings({"A=1","AB=2","A=2","A=1"}));
    Target target;
    target.name = "sample"; target.kind = "app"; target.output = "sample";
    target.origin = {"CMakeLists.txt",19,3};
    target.common = base;
    target.units = {{"main.cpp",target.origin,fresh,false}};
    const auto n = target.config().at("native");
    assert(n.at("common").at("defines") == Json(expected));
    assert(n.at("perFile").at("main.cpp").at("defines") == Json(fresh.defines));
    assert(n.at("common").at("flags") == Json(base.flags));
    assert(n.at("common").at("systemIncludes") == Json(base.system));
    assert(target.data().at("config").at("native") == n);
}
