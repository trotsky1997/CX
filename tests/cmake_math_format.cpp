// SPDX-License-Identifier: Apache-2.0
#include "cmake_frontend.hpp"
#include <cassert>

using namespace cx::migration;
using namespace cx::migration::cmake;
int main() {
    Scope scope;
    Location at{"CMakeLists.txt", 4, 2};
    auto check = [&](const cx::Strings& args, const char* expected) {
        math_expression(scope, args, at);
        assert(scope.value("n") == expected);
    };
    check({"EXPR", "n", "100 * 0xA"}, "1000");
    check({"EXPR", "n", "100 * 0xA", "OUTPUT_FORMAT", "DECIMAL"}, "1000");
    check({"EXPR", "n", "100 * 0xA", "OUTPUT_FORMAT", "HEXADECIMAL"}, "0x3e8");
    check({"EXPR", "n", "0", "OUTPUT_FORMAT", "HEXADECIMAL"}, "0x0");
    check({"EXPR", "n", "-2", "OUTPUT_FORMAT", "HEXADECIMAL"}, "0xfffffffffffffffe");
    check({"EXPR", "n", "-10 / 3", "OUTPUT_FORMAT", "DECIMAL"}, "-3");
    check({"EXPR", "n", "9223372036854775807", "OUTPUT_FORMAT", "HEXADECIMAL"}, "0x7fffffffffffffff");
    check({"EXPR", "n", "-9223372036854775807 - 1", "OUTPUT_FORMAT", "HEXADECIMAL"}, "0x8000000000000000");
    auto rejects = [&](const cx::Strings& args, const char* code) {
        scope.put("n", "unchanged");
        bool rejected = false;
        try { math_expression(scope, args, at); }
        catch (const cx::internal::Failure& e) {
            assert(e.code == code);
            const auto& diag = e.evidence.at("diagnostics").at(0);
            assert(diag.at("file") == "CMakeLists.txt" && diag.at("line") == 4 && diag.at("column") == 2);
            rejected = true;
        }
        assert(rejected && scope.value("n") == "unchanged");
    };
    rejects({"EXPR", "n", "1", "OUTPUT_FORMAT"}, "migration-syntax");
    rejects({"EXPR", "n", "1", "HEXADECIMAL", "DECIMAL"}, "migration-syntax");
    rejects({"EXPR", "n", "1", "OUTPUT_FORMAT", "OCTAL"}, "migration-syntax");
    rejects({"EXPR", "n", "1.5", "OUTPUT_FORMAT", "DECIMAL"}, "migration-math");
    rejects({"EXPR", "n", "3 / 0", "OUTPUT_FORMAT", "HEXADECIMAL"}, "migration-math");
    rejects({"EXPR", "n", "9223372036854775807 + 1", "OUTPUT_FORMAT", "HEXADECIMAL"}, "migration-math");
}
