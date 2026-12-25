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
    for (const auto& file : Strings{"main.cpp", "src/main.cpp", "cx-generated/Debug/m.cpp",
                                    "source files/a.cpp", ".private/main.cpp", "c\xc3\xa9.cpp"}) {
        target.units = {{"helper.c", origin, {}, true}, {file, unit_at, {}, false}};
        auto native = target.config().at("native");
        assert(native.at("sources") == Json::array({"helper.c",file}));
        auto report = target.data();
        assert(report.at("sources")[1].at("file") == file);
        assert(report.at("sources")[1].at("language") == "CXX");
    }
    for (const auto& file : Strings{"", "/abs/file.cpp", "C:/win/file.cpp", "src/a:b.cpp",
                                    "src\\file.cpp", "./file.cpp", "src/./file.cpp",
                                    "../file.cpp", "src/../file.cpp", "src/", ".",
                                    "src/a\r.cpp", "src/a\n.cpp", string("a\0b.cpp",7)}) {
        target.units = {{"helper.c", origin, {}, true}, {file, unit_at, {}, false}};
        bool rejected = false;
        try { (void)target.config(); }
        catch (const cx::internal::Failure& e) {
            assert(e.code == "migration-path");
            const auto& diag = e.evidence.at("diagnostics").at(0);
            assert(diag.at("file") == "CMakeLists.txt" && diag.at("line") == 24 &&
                   diag.at("column") == 5);
            assert(diag.at("message") == "native translation unit requires a relative file path with forward slashes");
            rejected = true;
        }
        assert(rejected);
    }
}
