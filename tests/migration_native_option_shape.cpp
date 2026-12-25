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
    assert(empty.at("common").empty() && !empty.contains("perFile") && !empty.contains("link"));
    const Strings compile = {"-O0","-O2","-O0","-fPIC"};
    const Strings link = {"-Wl,--start-group","-la","-lb","-la","-Wl,--end-group"};
    target.common.flags = compile;
    target.units[0].options.flags = {"-g","-O1"};
    target.link = link;
    auto n = target.config().at("native");
    assert(n.at("common").at("flags") == Json(compile));
    assert(n.at("perFile").at("main.cpp").at("flags") == Json::array({"-g","-O1"}));
    assert(n.at("link") == Json(link));
    assert(target.data().at("config").at("native") == n);
    auto rejects = [&](const Target& specimen, int line, int column, const char* role, bool report) {
        bool rejected = false;
        try { if (report) (void)specimen.data(); else (void)specimen.config(); }
        catch (const cx::internal::Failure& e) {
            assert(e.code == "migration-option");
            const auto& d = e.evidence.at("diagnostics").at(0);
            assert(d.at("file") == "CMakeLists.txt" && d.at("line") == line &&
                   d.at("column") == column);
            assert(d.at("message") == string("native ") + role + " option must be a nonempty single-line string");
            rejected = true;
        }
        assert(rejected);
    };
    for (const auto& invalid : Strings{"","-g\r","-g\n",string("-g\0x",4)}) {
        auto bad = target;
        bad.common.flags.push_back(invalid);
        rejects(bad,19,3,"compile",false);
        bad = target;
        bad.units[0].options.flags.push_back(invalid);
        rejects(bad,24,5,"compile",true);
        bad = target;
        bad.link.push_back(invalid);
        rejects(bad,19,3,"link",true);
    }
}
