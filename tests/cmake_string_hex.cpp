// SPDX-License-Identifier: Apache-2.0
#include "cmake_frontend.hpp"
#include <cassert>

using namespace cx::migration;
using namespace cx::migration::cmake;
int main() {
    cx::Options opt; opt.arg = "cmake";
    Context ctx(cx::fs::current_path(), opt);
    Scope scope;
    Location at{"CMakeLists.txt", 5, 2};
    auto check = [&](const char* input, const char* expected) {
        string_hex(scope, {"HEX", input, "result"}, at, ctx);
        assert(scope.value("result") == expected);
    };
    check("ABC", "414243");
    check("a \n\t", "61200a09");
    check("\xe4\xb8\xad", "e4b8ad");
    check("\xc3\xa9", "c3a9");
    check("0xF;", "3078463b");
    check("", "");
    constexpr size_t maximum_input = 4 * 1024 * 1024;
    const cx::string input(maximum_input, 'z');
    string_hex(scope, {"HEX", input, "result"}, at, ctx);
    const auto& result = scope.vars.at("result");
    assert(result.size() == maximum_input * 2);
    assert(result.starts_with("7a7a7a") && result.ends_with("7a7a7a"));
    auto rejects = [&](const cx::Strings& args, const char* code) {
        scope.put("result", "kept");
        bool rejected = false;
        try { string_hex(scope, args, at, ctx); }
        catch (const cx::internal::Failure& e) {
            assert(e.code == code);
            const auto& diag = e.evidence.at("diagnostics").at(0);
            assert(diag.at("file") == "CMakeLists.txt" && diag.at("line") == 5 && diag.at("column") == 2);
            rejected = true;
        }
        assert(rejected && scope.value("result") == "kept");
    };
    rejects({"HEX", "input"}, "migration-syntax");
    rejects({"HEX", "input", "result", "extra"}, "migration-syntax");
    rejects({"HEX", input + "z", "result"}, "migration-limit");
}
