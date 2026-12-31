// SPDX-License-Identifier: Apache-2.0
#include "native_module_batch.hpp"
#include "native_incremental_execution.hpp"
#include <cassert>
using namespace cx;
int main() {
    const auto initial=Json::parse(R"({"module":"m","target":"linux-x64","cxxEdition":26,"privateFunctions":1,"bmi":"/old/m.bmi","exportRecords":[{"name":"f","symbol":"f","returnType":"i32","parameterTypes":["i32"],"linkage":"C","attachment":"global-module","noexcept":true,"file":"/src/m.cppm","line":4,"column":12}]})");
    auto private_edit=initial;
    private_edit["privateFunctions"]=5;private_edit["bmi"]="/new/m.bmi";
    private_edit["exportRecords"][0]["line"]=12;private_edit["exportRecords"][0]["file"]="/new/m.cppm";
    assert(native_module_public_interface(initial)==native_module_public_interface(private_edit));
    auto public_edit=private_edit;public_edit["exportRecords"][0]["returnType"]="u32";
    assert(native_module_public_interface(initial)!=native_module_public_interface(public_edit));
    public_edit=private_edit;public_edit["exportRecords"][0]["noexcept"]=false;
    assert(native_module_public_interface(initial)!=native_module_public_interface(public_edit));
    public_edit=private_edit;public_edit["exportRecords"][0]["parameterTypes"]=Json::array();
    assert(native_module_public_interface(initial)!=native_module_public_interface(public_edit));
    NativeIncrementalDeps dep;
    dep.report=Json::parse(R"({"object":"/out/.pending-x/a.o","objectBytes":832,"safety":"ordinary-native"})");
    assert(native_incremental_tu_binding(dep,"/out/.pending-x/a.o",832,"ordinary-native"));
    assert(native_incremental_tu_binding(dep,"/out/x/a.o",832,"ordinary-native"));
    assert(!native_incremental_tu_binding(dep,"/out/y/a.o",832,"ordinary-native"));
    assert(!native_incremental_tu_binding(dep,"/out/x/b.o",832,"ordinary-native"));
    assert(!native_incremental_tu_binding(dep,"/out/x/a.o",833,"ordinary-native"));
    assert(!native_incremental_tu_binding(dep,"/out/x/a.o",832,"strict"));
    for (const auto& value:Json::array({nullptr, false, 1, Json::array({"ordinary-native"}),
                                       string("ordinary-native\0other", 21)})) {
        dep.report["safety"]=value;
        assert(!native_incremental_tu_binding(dep,"/out/x/a.o",832,"ordinary-native"));
    }
    dep.report.erase("safety");
    assert(!native_incremental_tu_binding(dep,"/out/x/a.o",832,"ordinary-native"));
    const auto work=native_incremental_work("ordinary-module",1,3,0,true,1,true);
    assert(work["compilerActions"]==1 && work["compiledUnits"]==3 && work["batchActions"]==1 && work["linkActions"]==1);
    const auto hit=native_incremental_work("ordinary-module",0,0,3,false,0,true);
    assert(hit["compilerActions"]==0 && hit["compiledUnits"]==0 && hit["reusedUnits"]==3 && hit["linkActions"]==0 && hit["reusedLink"]==true);
}
