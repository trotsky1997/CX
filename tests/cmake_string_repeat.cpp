// SPDX-License-Identifier: Apache-2.0
#include "cmake_frontend.hpp"
#include <cassert>
#include <cstdio>

using namespace cx::migration;
using namespace cx::migration::cmake;
int main() {
    cx::Options options; options.arg = "cmake";
    std::fprintf(stderr, "construct context\n");
    Context context(cx::fs::current_path(), options);
    Scope scope;
    Location at{"CMakeLists.txt", 7, 3};
    const auto check = [&](const char* value, const char* count, const char* expected) {
        std::fprintf(stderr, "ordinary input count %s\n", count);
        string_repeat(scope, {"REPEAT", value, count, "result"}, at, context);
        assert(scope.value("result") == expected);
    };
    check("ab", "3", "ababab");
    check("abcd", "1", "abcd");
    check("abcd", "0", "");
    check("", "2147483647", "");
    check("\xe4\xb8\xad", "2", "\xe4\xb8\xad\xe4\xb8\xad");
    check("a\nb", "2", "a\nba\nb");
    std::fprintf(stderr, "exact output boundary\n");
    const cx::string chunk(1024, 'x');
    string_repeat(scope, {"REPEAT", chunk, "8192", "result"}, at, context);
    std::fprintf(stderr, "exact boundary complete\n");
    assert(scope.vars.at("result").size() == 8 * 1024 * 1024);
    assert(scope.vars.at("result").starts_with(chunk) && scope.vars.at("result").ends_with(chunk));
    auto rejects = [&](const cx::Strings& args, const char* code) {
        std::fprintf(stderr, "typed rejection %s\n", code);
        scope.put("result", "kept");
        bool rejected = false;
        try { string_repeat(scope, args, at, context); }
        catch (const cx::internal::Failure& e) {
            assert(e.code == code);
            const auto& diag = e.evidence.at("diagnostics").at(0);
            assert(diag.at("file") == "CMakeLists.txt" && diag.at("line") == 7 && diag.at("column") == 3);
            rejected = true;
        }
        assert(rejected && scope.value("result") == "kept");
    };
    rejects({"REPEAT", "abc", "result"}, "migration-syntax");
    rejects({"REPEAT", "abc", "1", "result", "extra"}, "migration-syntax");
    rejects({"REPEAT", "abc", "-1", "result"}, "migration-value");
    rejects({"REPEAT", "abc", "not-a-number", "result"}, "migration-value");
    rejects({"REPEAT", "abc", "2147483648", "result"}, "migration-value");
    rejects({"REPEAT", chunk, "8193", "result"}, "migration-limit");
    rejects({"REPEAT", "abc", "2147483647", "result"}, "migration-limit");
}
