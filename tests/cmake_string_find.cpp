// SPDX-License-Identifier: Apache-2.0
#include "cmake_frontend.hpp"
#include <cassert>

using namespace cx::migration;
using namespace cx::migration::cmake;
int main() {
    Scope scope;
    Location at{"CMakeLists.txt", 11, 4};
    auto check = [&](const cx::Strings& args, const char* expected) {
        string_find(scope, args, at);
        assert(scope.value("result") == expected);
    };
    check({"FIND", "abracadabra", "abra", "result"}, "0");
    check({"FIND", "abracadabra", "abra", "result", "REVERSE"}, "7");
    check({"FIND", "banana", "ana", "result"}, "1");
    check({"FIND", "banana", "ana", "result", "REVERSE"}, "3");
    check({"FIND", "abc", "z", "result"}, "-1");
    check({"FIND", "abc", "z", "result", "REVERSE"}, "-1");
    check({"FIND", "abc", "", "result"}, "0");
    check({"FIND", "abc", "", "result", "REVERSE"}, "3");
    check({"FIND", "", "", "result", "REVERSE"}, "0");
    check({"FIND", "\xe4\xb8\xad" "a", "a", "result"}, "3");
    check({"FIND", "abc", "ABC", "result"}, "-1");
    auto rejects = [&](const cx::Strings& args) {
        scope.put("result", "kept");
        scope.put("REVERSE", "also kept");
        bool rejected = false;
        try { string_find(scope, args, at); }
        catch (const cx::internal::Failure& e) {
            assert(e.code == "migration-syntax");
            const auto& diag = e.evidence.at("diagnostics").at(0);
            assert(diag.at("file") == "CMakeLists.txt" && diag.at("line") == 11 && diag.at("column") == 4);
            rejected = true;
        }
        assert(rejected && scope.value("result") == "kept" && scope.value("REVERSE") == "also kept");
    };
    rejects({"FIND", "abc", "a"});
    rejects({"FIND", "abc", "a", "result", "UNKNOWN"});
    rejects({"FIND", "abc", "a", "result", "REVERSE", "extra"});
    rejects({"FIND", "abc", "a", "REVERSE"});
    rejects({"FIND", "abc", "a", "REVERSE", "REVERSE"});
}
