// SPDX-License-Identifier: Apache-2.0
#include "cmake_frontend.hpp"
#include <cassert>

using namespace cx::migration;
using namespace cx::migration::cmake;
int main() {
    Scope scope;
    Location at{"CMakeLists.txt", 8, 2};
    auto check = [&](const char* op, const char* a, const char* b, bool expected) {
        string_compare(scope, {"COMPARE", op, a, b, "result"}, at);
        assert(scope.value("result") == (expected ? "1" : "0"));
    };
    check("EQUAL", "core", "core", true);
    check("EQUAL", "Core", "core", false);
    check("NOTEQUAL", "Core", "core", true);
    check("NOTEQUAL", "", "", false);
    check("LESS", "a", "ab", true);
    check("LESS", "ab", "a", false);
    check("GREATER", "ab", "a", true);
    check("GREATER", "a", "ab", false);
    check("LESS_EQUAL", "", "", true);
    check("LESS_EQUAL", "b", "a", false);
    check("GREATER_EQUAL", "z", "z", true);
    check("GREATER_EQUAL", "a", "z", false);
    check("LESS", "10", "2", true);
    check("LESS", "A", "a", true);
    check("GREATER", "x", "", true);
    auto rejects = [&](const cx::Strings& args) {
        scope.put("result", "kept");
        bool rejected = false;
        try { string_compare(scope, args, at); }
        catch (const cx::internal::Failure& e) {
            assert(e.code == "migration-syntax");
            const auto& diag = e.evidence.at("diagnostics").at(0);
            assert(diag.at("file") == "CMakeLists.txt" && diag.at("line") == 8 && diag.at("column") == 2);
            rejected = true;
        }
        assert(rejected && scope.value("result") == "kept");
    };
    rejects({"COMPARE", "EQUAL", "x", "result"});
    rejects({"COMPARE", "EQUAL", "x", "x", "result", "extra"});
    rejects({"COMPARE", "UNKNOWN", "x", "x", "result"});
}
