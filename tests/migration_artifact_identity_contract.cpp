// SPDX-License-Identifier: Apache-2.0
#include "migration_ir.hpp"
#include <cassert>
using namespace cx;
using namespace cx::migration;
int main() {
    const Location origin{"build.ninja",19,3};
    Target target; target.name="viewer"; target.kind="app"; target.output="viewer";
    target.origin=origin; target.units={{"viewer.cpp",origin,{},false}};
    auto fallback=target.data();
    assert(fallback.at("artifacts")==Json::array({"viewer"}));
    target.artifacts={"bin/viewer","bin/viewer.debug"};
    auto declared=target.data();
    assert(declared.at("artifacts")==Json(target.artifacts));
    assert(declared.at("config").at("native").at("output")=="viewer");
    target.artifacts={"build one/viewer","build two/viewer"};
    assert(target.data().at("artifacts")==Json(target.artifacts));
    auto rejects=[&](Strings values,const char* msg) {
        auto bad=target; bad.artifacts=std::move(values);
        bool rejected=false;
        try { (void)bad.data(); }
        catch(const cx::internal::Failure& e) {
            assert(e.code=="migration-target");
            const auto& d=e.evidence.at("diagnostics").at(0);
            assert(d.at("file")=="build.ninja" && d.at("line")==19 &&
                   d.at("column")==3 && d.at("message")==msg);
            rejected=true;
        }
        assert(rejected);
    };
    const char* invalid="represented artifact requires a nonempty single-line identity";
    for(const auto& value : Strings{"","a\r","a\n",string("a\0b",3)})
        rejects({"bin/viewer",value},invalid);
    rejects({"bin/viewer","bin/viewer.debug","bin/viewer"},"duplicate represented artifact identity bin/viewer");
    assert(target.data().at("artifacts")==Json(target.artifacts));
}
