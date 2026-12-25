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
    const Json descriptor={{"dependency","fixture:package@1.0.0"}};
    for(const auto& alias : Strings{"a","pkg","aB9_-",string(63,'a')}) {
        auto& t=graph.targets.at("viewer");
        t.imports=Json{{alias,descriptor}}; t.order={alias,alias};
        auto row=graph.data().at("targets")[0];
        assert(row.at("imports").at(alias)==descriptor);
        assert(row.at("linkOrder")==Json(t.order));
    }
    auto rejects=[&](const string& alias,const char* msg) {
        auto bad=graph;
        auto& t=bad.targets.at("viewer");
        t.imports=Json{{alias,descriptor}}; t.order={alias};
        bool rejected=false;
        try { (void)bad.data(); }
        catch(const cx::internal::Failure& e) {
            assert(e.code=="migration-dependency");
            auto& d=e.evidence.at("diagnostics").at(0);
            assert(d.at("file")=="CMakeLists.txt" && d.at("line")==19 &&
                   d.at("column")==3 && d.at("message")==msg);
            rejected=true;
        }
        assert(rejected);
    };
    rejects("","target import requires a nonempty alias and object descriptor");
    for(const auto& alias : Strings{"A","1pkg","_pkg","-pkg","pkg.name","pkg/name","pkg space",
                                    "caf\xc3\xa9",string("a\0b",3),string(64,'a')})
        rejects(alias,"target import alias must be a native dependency identifier");
}
