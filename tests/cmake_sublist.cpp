// SPDX-License-Identifier: Apache-2.0
#include "cmake_frontend.hpp"
#include <cassert>

using namespace cx::migration;
using namespace cx::migration::cmake;
int main() {
    Scope scope;
    Location at{"CMakeLists.txt", 12, 3};
    scope.put("sources", "first.cpp;second.cpp;third.cpp;fourth.cpp");
    const auto select = [&](const char* begin, const char* length, const char* expected){
        list_sublist(scope, {"SUBLIST", "sources", begin, length, "selected"}, at);
        assert(scope.value("selected") == expected);
        assert(scope.value("sources") == "first.cpp;second.cpp;third.cpp;fourth.cpp");
    };
    select("1", "2", "second.cpp;third.cpp");
    select("1", "-1", "second.cpp;third.cpp;fourth.cpp");
    select("3", "2147483647", "fourth.cpp");
    select("2", "0", "");
    select("0", "4", scope.value("sources").c_str());
    scope.put("emptyItems", "a;;b;");
    list_sublist(scope, {"SUBLIST", "emptyItems", "1", "2", "selected"}, at);
    assert(scope.value("selected") == ";b");
    list_sublist(scope, {"SUBLIST", "emptyItems", "2", "-1", "emptyItems"}, at);
    assert(scope.value("emptyItems") == "b;");
    scope.put("leadingEmpties", ";;x;");
    list_sublist(scope, {"SUBLIST", "leadingEmpties", "0", "3", "selected"}, at);
    assert(scope.value("selected") == ";;x");
    scope.put("empty", "");
    for (const auto* key : {"empty", "missing"}) {
        scope.put("selected", "stale");
        list_sublist(scope, {"SUBLIST", key, "0", "-1", "selected"}, at);
        assert(scope.vars.contains("selected") && scope.value("selected").empty());
    }
    auto rejects = [&](const cx::Strings& args, const char* code) {
        scope.put("selected", "unchanged");
        bool rejected = false;
        try { list_sublist(scope, args, at); }
        catch (const cx::internal::Failure& e) {
            assert(e.code == code);
            const auto& diag = e.evidence.at("diagnostics").at(0);
            assert(diag.at("line") == 12 && diag.at("column") == 3);
            rejected = true;
        }
        assert(rejected && scope.value("selected") == "unchanged");
    };
    rejects({"SUBLIST","sources","4","0","selected"}, "migration-value");
    rejects({"SUBLIST","sources","-1","1","selected"}, "migration-value");
    rejects({"SUBLIST","sources","1","-2","selected"}, "migration-value");
    rejects({"SUBLIST","sources","x","1","selected"}, "migration-value");
    rejects({"SUBLIST","sources","1","2147483648","selected"}, "migration-value");
    rejects({"SUBLIST","sources","1","selected"}, "migration-syntax");
}
