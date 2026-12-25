// SPDX-License-Identifier: Apache-2.0
#include "cmake_frontend.hpp"
#include <cassert>

using namespace cx::migration;
using namespace cx::migration::cmake;
int main() {
    cx::Options opt; opt.arg = "cmake";
    Context ctx(cx::fs::current_path(), opt);
    Scope scope;
    Location at{"CMakeLists.txt", 10, 2};
    auto check = [&](const cx::Strings& args, const char* expected) {
        string_join(scope, args, at, ctx);
        assert(scope.value("result") == expected);
    };
    check({"JOIN", "|", "result", "a", "b"}, "a|b");
    check({"JOIN", "|", "result", "", "b"}, "|b");
    check({"JOIN", "|", "result", "", "", "b", ""}, "||b|");
    check({"JOIN", "|", "result", "", "", ""}, "||");
    check({"JOIN", "|", "result"}, "");
    check({"JOIN", "|", "result", ""}, "");
    check({"JOIN", "|", "result", "one"}, "one");
    check({"JOIN", "", "result", "", "a", "", "b"}, "ab");
    check({"JOIN", "::", "result", "one;two", "three"}, "one;two::three");
    check({"JOIN", "-", "result", "\xe4\xb8\xad", "\xc3\xa9"}, "\xe4\xb8\xad-\xc3\xa9");
    const cx::string large_glue(4 * 1024 * 1024, 'x');
    string_join(scope, {"JOIN", large_glue, "result", "", "", ""}, at, ctx);
    assert(scope.vars.at("result").size() == 8 * 1024 * 1024);
    assert(scope.vars.at("result").starts_with(large_glue) && scope.vars.at("result").ends_with(large_glue));
    auto rejects = [&](const cx::Strings& args, const char* code) {
        scope.put("result", "kept");
        bool rejected = false;
        try { string_join(scope, args, at, ctx); }
        catch (const cx::internal::Failure& e) {
            assert(e.code == code);
            const auto& diag = e.evidence.at("diagnostics").at(0);
            assert(diag.at("file") == "CMakeLists.txt" && diag.at("line") == 10 && diag.at("column") == 2);
            rejected = true;
        }
        assert(rejected && scope.value("result") == "kept");
    };
    rejects({"JOIN", "glue"}, "migration-syntax");
    rejects({"JOIN", large_glue, "result", "", "", "x"}, "migration-limit");
}
