// SPDX-License-Identifier: Apache-2.0
#include "cmake_frontend.hpp"
#include <cassert>

using namespace cx::migration;
using namespace cx::migration::cmake;
int main() {
    Scope scope;
    Location at{"CMakeLists.txt", 8, 2};
    const auto check = [&](const char* input, const char* expected) {
        string_make_c_identifier(scope, {"MAKE_C_IDENTIFIER", input, "result"}, at);
        assert(scope.value("result") == expected);
    };
    check("My_Package42", "My_Package42");
    check("3d-tool", "_3d_tool");
    check("0", "_0");
    check("lib.foo/bar", "lib_foo_bar");
    check("foo--bar", "foo__bar");
    check(" 9", "_9");
    check("_name", "_name");
    check("a\n\tb", "a__b");
    check("caf\xc3\xa9", "caf__");
    check("\xe4\xb8\xad", "___");
    check("", "");
    check("class", "class");
    check("a-b", "a_b");
    check("a.b", "a_b");
    auto rejects = [&](const cx::Strings& args) {
        scope.put("result", "kept");
        bool rejected = false;
        try { string_make_c_identifier(scope, args, at); }
        catch (const cx::internal::Failure& e) {
            assert(e.code == "migration-syntax");
            const auto& diag = e.evidence.at("diagnostics").at(0);
            assert(diag.at("file") == "CMakeLists.txt" && diag.at("line") == 8 && diag.at("column") == 2);
            rejected = true;
        }
        assert(rejected && scope.value("result") == "kept");
    };
    rejects({"MAKE_C_IDENTIFIER", "a"});
    rejects({"MAKE_C_IDENTIFIER", "a", "result", "extra"});
}
