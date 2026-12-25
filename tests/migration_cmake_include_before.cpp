// SPDX-License-Identifier: Apache-2.0
#include "cmake_frontend.hpp"
#include <cassert>
using namespace cx;
using namespace cx::migration;
using namespace cx::migration::cmake;
int main() {
    Scope scope; scope.dir=path("fixture");
    std::map<string, Model> models;
    const Location at{"CMakeLists.txt",5,1};
    auto add=[&](const Strings& args){apply_directory_includes(scope,models,args,at);};
    auto values=[&](const string& key) {
        Strings result; for(const auto& p:scope.defaults.get(key)) result.push_back(p.value); return result;
    };
    add({"one","two"}); add({"three"});
    assert(values("INCLUDE_DIRECTORIES")==Strings({"one","two","three"}));
    scope.put("CMAKE_INCLUDE_DIRECTORIES_BEFORE","ON");
    add({"four","five"}); add({"AFTER","six"});
    assert(values("INCLUDE_DIRECTORIES")==Strings({"four","five","one","two","three","six"}));
    scope.put("CMAKE_INCLUDE_DIRECTORIES_BEFORE","OFF");
    add({"seven"}); add({"BEFORE","eight","nine"});
    assert(values("INCLUDE_DIRECTORIES")==Strings({"eight","nine","four","five","one","two","three","six","seven"}));
    add({"SYSTEM","system-one"});
    scope.put("CMAKE_INCLUDE_DIRECTORIES_BEFORE","TRUE");
    add({"SYSTEM","system-two","system-three"}); add({"AFTER","SYSTEM","system-four"});
    assert(values("SYSTEM_INCLUDE_DIRECTORIES")==Strings({"system-two","system-three","system-one","system-four"}));
}
