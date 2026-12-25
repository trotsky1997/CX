// SPDX-License-Identifier: Apache-2.0
#include "migration_ir.hpp"
#include <cassert>
using namespace cx;
using namespace cx::migration;
int main() {
    const Location origin{"CMakeLists.txt",19,3};
    Target target; target.name="viewer"; target.kind="app"; target.output="viewer";
    target.origin=origin; target.units={{"viewer.cpp",origin,{},false}};
    Graph graph; graph.targets.emplace("viewer",target);
    Json descriptor={{"dependency","fixture:package@1.0.0"}};
    auto check=[&](const Json& spec) {
        auto& t=graph.targets.at("viewer");
        t.imports=Json{{"external",spec}}; t.order={"external","external"};
        auto row=graph.data().at("targets")[0];
        assert(row.at("imports").at("external")==spec);
        assert(row.at("linkOrder")==Json(t.order));
    };
    check(descriptor);
    descriptor["adapter"]=Json::object();
    check(descriptor);
    descriptor["adapter"]={{"includes",Json::array({"include","headers"})},
                           {"sources",Json::array({"src/impl.cpp"})},
                           {"defines",Json::array({"VALUE=4"})}};
    check(descriptor);
    for (const auto& malformed: {Json(nullptr),Json::array(),Json("headers"),Json(1),Json(true)}) {
        auto bad=graph;
        bad.targets.at("viewer").imports["external"]["adapter"]=malformed;
        bool rejected=false;
        try { (void)bad.data(); }
        catch (const cx::internal::Failure& e) {
            assert(e.code=="migration-dependency");
            const auto& d=e.evidence.at("diagnostics").at(0);
            assert(d.at("file")=="CMakeLists.txt" && d.at("line")==19 && d.at("column")==3);
            assert(d.at("message")=="target import adapter must be an object when specified");
            rejected=true;
        }
        assert(rejected && graph.targets.at("viewer").imports.at("external")==descriptor);
    }
}
