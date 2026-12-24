// SPDX-License-Identifier: Apache-2.0
#include "cps_offline_package_usage.hpp"
#include <cassert>
using namespace cx;
using namespace cx::cps;
int main() {
    Temp arena; const auto root=fs::absolute(arena.dir).lexically_normal();
    fs::create_directories(root/"lib/cps/A"); fs::create_directories(root/"lib/cps/B");
    const auto a=root/"lib/cps/A/A.cps",b=root/"lib/cps/B/B.cps";
    write(a,Json{{"cps_version","0.15"},{"name","A"},{"version","1.0"},{"cps_path","@prefix@/lib/cps/A"},
        {"requires",{{"B",{{"version","1.0"}}}}},{"default_components",Strings{"Headers"}},
        {"components",{{"Headers",{{"type","interface"},{"requires",Strings{"B:Headers"}},{"includes",Strings{"@prefix@/include/A"}}}}}}}.dump());
    write(b,Json{{"cps_version","0.15"},{"name","B"},{"version","1.0"},{"cps_path","@prefix@/lib/cps/B"},
        {"default_components",Strings{"Headers"}},
        {"components",{{"Headers",{{"type","interface"},{"includes",Strings{"@prefix@/include/B"}}}}}}}.dump());
    auto missing=offline_package_usage({a},{"A:Headers"}); assert(!missing);
    auto result=offline_package_usage({a,b},{"A:Headers"}); assert(result && result->selected.size()==2);
    assert(std::find(result->usage.includes.begin(),result->usage.includes.end(),u8(root/"include/B"))!=result->usage.includes.end());
    assert(!offline_package_usage({path("relative.cps")},{"A:Headers"}));
    assert(!offline_package_usage({a,b},{}));
}
