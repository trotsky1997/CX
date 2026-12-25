// SPDX-License-Identifier: Apache-2.0
#include "cmake_frontend.hpp"
#include <cassert>
using namespace cx;
using namespace cx::migration;
using namespace cx::migration::cmake;
int main() {
    Target t; t.common.includes={"base","shared"};
    t.common.system={"system"}; t.common.defines={"COMMON=1"}; t.common.flags={"-g"};
    Usage a,b;
    a.includes={"special","shared","raw-post"}; a.flags={"-Wall"};
    b.includes={"raw-other"};
    t.units={{"a.cpp",{},a,false},{"b.cpp",{},b,false},{"c.cpp",{},{},false}};
    auto unchanged=t;
    prioritize_source_includes(unchanged,{{"a.cpp",{}}});
    assert(unchanged.common==t.common && unchanged.units[0].options==a);
    prioritize_source_includes(t,{{"a.cpp",{"special","shared"}}});
    assert(t.common.includes.empty());
    assert(t.common.system==Strings{"system"} && t.common.defines==Strings{"COMMON=1"} && t.common.flags==Strings{"-g"});
    assert(t.units[0].options.includes==Strings({"special","shared","base","raw-post"}));
    assert(t.units[0].options.flags==Strings{"-Wall"});
    assert(t.units[1].options.includes==Strings({"base","shared","raw-other"}));
    assert(t.units[2].options.includes==Strings({"base","shared"}));
    Target mixed;
    Usage c,cpp;
    c.includes={"c-base","c-priority","c-post"}; cpp.includes={"cpp-base"};
    mixed.units={{"only.c",{},c,true},{"only.cpp",{},cpp,false}};
    prioritize_source_includes(mixed,{{"only.c",{"c-priority"}}});
    assert(mixed.units[0].options.includes==Strings({"c-priority","c-base","c-post"}));
    assert(mixed.units[1].options.includes==cpp.includes);
}
