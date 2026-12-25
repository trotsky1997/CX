// SPDX-License-Identifier: Apache-2.0
#include "migration_ir.hpp"
#include <cassert>
using namespace cx;
using namespace cx::migration;
int main() {
    const Location origin{"CMakeLists.txt", 17, 5};
    Target target;
    target.name = "sample";
    target.kind = "app";
    target.origin = origin;
    target.units = {{"main.cpp", origin, {}, false}};
    for (const auto& name : Strings{"a", "0", "_unit", "+probe", "libx-1.2+debug.a",
                                    "UPPER.exe", string(111, 'a')}) {
        target.output = name;
        assert(target.config().at("native").at("output") == name);
        assert(target.data().at("artifacts") == Json::array({name}));
    }
    for (const auto& name : Strings{"", ".", "..", ".hidden", "-switch", "a b",
                                    "a/b", "a\\b", "a:b", "a\r", "a\n", "a\t",
                                    string("a\0b", 3), "caf\xc3\xa9", "a@b",
                                    string(112, 'a')}) {
        target.output = name;
        bool rejected = false;
        try { (void)target.config(); }
        catch (const cx::internal::Failure& e) {
            assert(e.code == "migration-path");
            const auto& diag = e.evidence.at("diagnostics").at(0);
            assert(diag.at("file") == "CMakeLists.txt" && diag.at("line") == 17 &&
                   diag.at("column") == 5 && diag.at("message") == "invalid output file name");
            rejected = true;
        }
        assert(rejected);
    }
}
