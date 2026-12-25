// SPDX-License-Identifier: Apache-2.0
#include "migration_ir.hpp"
#include <cassert>
using namespace cx;
using namespace cx::migration;
int main() {
    const Location origin{"CMakeLists.txt",19,3};
    const Location unit{"CMakeLists.txt",24,5};
    Target target;
    target.name = "sample"; target.kind = "app"; target.output = "sample";
    target.origin = origin;
    target.units = {{"main.cpp",unit,{},false}};
    auto empty = target.config().at("native");
    assert(empty.at("common").empty() && !empty.contains("perFile"));
    const Strings valid = {"FLAG","EMPTY=","VALUE=one two","NAME=1","NAME=2","NAME=1"};
    target.common.defines = valid;
    target.units[0].options.defines = {"LOCAL=1","LOCAL="};
    auto n = target.config().at("native");
    assert(n.at("common").at("defines") == Json(valid));
    assert(n.at("perFile").at("main.cpp").at("defines") == Json::array({"LOCAL=1","LOCAL="}));
    assert(target.data().at("config").at("native") == n);
    auto rejects = [&](const Target& specimen, int line, int column, bool report) {
        bool rejected = false;
        try { if (report) (void)specimen.data(); else (void)specimen.config(); }
        catch (const cx::internal::Failure& e) {
            assert(e.code == "migration-option");
            const auto& d = e.evidence.at("diagnostics").at(0);
            assert(d.at("file") == "CMakeLists.txt" && d.at("line") == line &&
                   d.at("column") == column);
            assert(d.at("message") == "native compile definition must be a nonempty single-line string");
            rejected = true;
        }
        assert(rejected);
    };
    for (const auto& invalid : Strings{"","VALUE=a\r","VALUE=a\n",string("A=a\0b",5)}) {
        auto bad = target;
        bad.common.defines.push_back(invalid);
        rejects(bad,19,3,false);
        bad = target;
        bad.units[0].options.defines.push_back(invalid);
        rejects(bad,24,5,true);
    }
}
