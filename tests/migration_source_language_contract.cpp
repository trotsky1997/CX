// SPDX-License-Identifier: Apache-2.0
#include "migration_ir.hpp"
#include <cassert>
using namespace cx;
using namespace cx::migration;
int main() {
    const Location origin{"CMakeLists.txt", 19, 3};
    const Location unit_at{"CMakeLists.txt", 24, 5};
    Target target;
    target.name = "sample";
    target.kind = "app";
    target.output = "sample";
    target.origin = origin;
    const Unit cpp{"main.cpp", origin, {}, false};
    const Unit c{"helper.c", unit_at, {}, true};
    const Unit c_as_cpp{"helper.c", unit_at, {}, false};
    const Unit capital_c{"legacy.C", unit_at, {}, false};

    target.units = {cpp, capital_c};
    auto ordinary = target.config().at("native");
    assert(!ordinary.contains("cxxForC"));
    assert(target.data().at("sources")[1].at("language") == "CXX");
    target.units = {c};
    target.c = 23;
    auto c_only = target.config().at("native");
    assert(c_only.at("cStandard") == 23 && !c_only.contains("cxxForC"));
    assert(target.data().at("sources")[0].at("language") == "C");
    target.units = {cpp,c};
    assert(target.config().at("native").at("sources") == Json::array({"main.cpp","helper.c"}));
    target.units = {cpp,c_as_cpp};
    target.cpp_for_c = true;
    auto overridden = target.config().at("native");
    assert(overridden.at("cxxForC") == true && !overridden.contains("cStandard"));
    assert(target.data().at("sources")[1].at("language") == "CXX");

    auto rejects = [&](const Target& specimen, const char* file, bool report) {
        bool rejected = false;
        try {
            if (report) (void)specimen.data();
            else (void)specimen.config();
        }
        catch (const cx::internal::Failure& e) {
            assert(e.code == "migration-language");
            const auto& d = e.evidence.at("diagnostics").at(0);
            assert(d.at("file") == "CMakeLists.txt" && d.at("line") == 24 && d.at("column") == 5);
            assert(d.at("message") == string("translation unit language cannot be represented by native source mode: ") + file);
            rejected = true;
        }
        assert(rejected);
    };
    auto bad = target;
    bad.cpp_for_c = false;
    rejects(bad, "helper.c", false);
    bad = target;
    bad.units = {cpp,c};
    rejects(bad, "helper.c", true);
    bad = target;
    bad.units = {cpp,c_as_cpp,Unit{"native.c",unit_at,{},true}};
    rejects(bad, "native.c", false);
    bad = target;
    bad.cpp_for_c = false;
    bad.units = {cpp,Unit{"wrong.cpp",unit_at,{},true}};
    rejects(bad, "wrong.cpp", false);
    bad.units = {cpp,Unit{"legacy.C",unit_at,{},true}};
    rejects(bad, "legacy.C", true);
}
