// SPDX-License-Identifier: Apache-2.0
#include "migration_ir.hpp"
#include <cassert>
using namespace cx;
using namespace cx::migration;
int main() {
    const Location origin{"CMakeLists.txt", 19, 3};
    Target target;
    target.name = "sample";
    target.output = "sample";
    target.origin = origin;
    target.units = {{"main.cpp", origin, {}, false}};
    for (const auto* kind : {"app","static","shared","objects","test"}) {
        target.kind = kind;
        assert(target.config().at("native").at("kind") == kind);
        assert(target.data().at("config").at("native").at("kind") == kind);
    }
    target.kind = "app";
    target.tests = {Test{"smoke",{"--fixture"},2,{"fast"},origin}};
    auto native = target.config().at("native");
    assert(native.at("kind") == "test" && native.at("label") == "smoke");
    assert(native.at("tags") == Json::array({"fast"}));
    assert(target.kind == "app");
    target.tests.clear();
    for (const auto* invalid : {"","interface","import","utility","binary","object","APP"}) {
        target.kind = invalid;
        bool rejected = false;
        try { (void)target.data(); }
        catch (const cx::internal::Failure& e) {
            assert(e.code == "migration-target");
            const auto& d = e.evidence.at("diagnostics").at(0);
            assert(d.at("file") == "CMakeLists.txt" && d.at("line") == 19 &&
                   d.at("column") == 3);
            assert(d.at("message") == string("target kind is not representable as a native build target: ") + invalid);
            rejected = true;
        }
        assert(rejected);
    }
}
