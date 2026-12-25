// SPDX-License-Identifier: Apache-2.0
#include "cmake_frontend.hpp"
#include <cassert>

using namespace cx::migration;
using namespace cx::migration::cmake;
int main() {
    Scope scope;
    Location at{"CMakeLists.txt", 6, 4};
    auto check = [&](const char* name, const char* count, const char* joined) {
        const auto original = scope.value(name);
        list_read(scope, {"LENGTH", name, "size"}, at);
        list_read(scope, {"JOIN", name, "|", "result"}, at);
        assert(scope.value("size") == count && scope.value("result") == joined);
        assert(scope.value(name) == original);
    };
    scope.put("normal", "a;b;c"); check("normal", "3", "a|b|c");
    scope.put("leading", ";;x"); check("leading", "3", "||x");
    scope.put("interior", "a;;b"); check("interior", "3", "a||b");
    scope.put("trailing", "x;;"); check("trailing", "3", "x||");
    scope.put("allEmpty", ";;"); check("allEmpty", "3", "||");
    scope.put("empty", ""); check("empty", "0", "");
    check("missing", "0", "");
    scope.put("escaped", R"(a\;b;c)"); check("escaped", "2", "a;b|c");
    list_read(scope, {"JOIN", "leading", "", "leading"}, at);
    assert(scope.value("leading") == "x");
    scope.put("indexed", ";alpha;;alpha;beta;");
    auto reads = [&](const cx::Strings& args, const char* expected) {
        list_read(scope, args, at);
        assert(scope.value("result") == expected);
        assert(scope.value("indexed") == ";alpha;;alpha;beta;");
    };
    reads({"GET", "indexed", "0", "result"}, "");
    reads({"GET", "indexed", "1", "-2", "result"}, "alpha;beta");
    reads({"GET", "indexed", "-1", "-6", "result"}, ";");
    reads({"GET", "indexed", "2", "1", "-1", "result"}, ";alpha;");
    reads({"GET", "missing", "0", "result"}, "NOTFOUND");
    reads({"FIND", "indexed", "alpha", "result"}, "1");
    reads({"FIND", "indexed", "", "result"}, "0");
    reads({"FIND", "indexed", "beta", "result"}, "4");
    reads({"FIND", "indexed", "absent", "result"}, "-1");
    reads({"FIND", "missing", "", "result"}, "-1");
    reads({"FIND", "empty", "", "result"}, "-1");
    scope.put("alias", ";;x");
    list_read(scope, {"GET", "alias", "0", "2", "alias"}, at);
    assert(scope.value("alias") == ";x");
    auto rejects = [&](const cx::Strings& args, const char* code = "migration-syntax") {
        scope.put("result", "kept");
        bool rejected = false;
        try { list_read(scope, args, at); }
        catch (const cx::internal::Failure& e) {
            assert(e.code == code);
            const auto& diag = e.evidence.at("diagnostics").at(0);
            assert(diag.at("line") == 6 && diag.at("column") == 4);
            rejected = true;
        }
        assert(rejected && scope.value("result") == "kept");
    };
    rejects({"LENGTH", "normal"});
    rejects({"LENGTH", "normal", "result", "extra"});
    rejects({"JOIN", "normal", "|"});
    rejects({"JOIN", "normal", "|", "result", "extra"});
    rejects({"GET", "indexed", "result"});
    rejects({"GET", "indexed", "6", "result"}, "migration-value");
    rejects({"GET", "indexed", "-7", "result"}, "migration-value");
    rejects({"GET", "indexed", "0", "invalid", "result"}, "migration-value");
    rejects({"GET", "empty", "0", "result"}, "migration-value");
    rejects({"FIND", "indexed", "alpha"});
    rejects({"FIND", "indexed", "alpha", "result", "extra"});
}
