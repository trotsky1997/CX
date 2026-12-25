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
    const Strings dirs = {".","include","vendor/headers","generated/Debug","source files","caf\xc3\xa9"};
    target.common.includes = dirs;
    target.common.system = {".","vendor"};
    target.units[0].options.includes = {"src"};
    target.units[0].options.system = dirs;
    auto n = target.config().at("native");
    assert(n.at("common").at("includes") == Json(dirs));
    assert(n.at("common").at("systemIncludes") == Json::array({".","vendor"}));
    assert(n.at("perFile").at("main.cpp").at("includes") == Json::array({"src"}));
    assert(n.at("perFile").at("main.cpp").at("systemIncludes") == Json(dirs));
    assert(target.data().at("config").at("native") == n);
    auto rejects = [&](const Target& specimen, int line, int column, bool report) {
        bool rejected = false;
        try { if (report) (void)specimen.data(); else (void)specimen.config(); }
        catch (const cx::internal::Failure& e) {
            assert(e.code == "migration-path");
            const auto& d = e.evidence.at("diagnostics").at(0);
            assert(d.at("file") == "CMakeLists.txt" && d.at("line") == line &&
                   d.at("column") == column);
            assert(d.at("message") == "native include directory requires a relative path with forward slashes or '.'");
            rejected = true;
        }
        assert(rejected);
    };
    for (const auto& invalid : Strings{"","/abs","C:/win","a:b","a\\b","./include",
                                       "a/../b","a/./b","include/","a\r","a\n",string("a\0b",3)}) {
        auto bad = target;
        bad.common.includes.push_back(invalid);
        rejects(bad,19,3,false);
        bad = target;
        bad.units[0].options.system.push_back(invalid);
        rejects(bad,24,5,true);
    }
}
