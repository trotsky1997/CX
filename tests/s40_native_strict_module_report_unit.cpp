// SPDX-License-Identifier: Apache-2.0
#include "native_strict_module_execution.hpp"
#include <iostream>
using namespace cx;
int main() {
    using U=uint64_t;
    NativeStrictModuleApplication app{{{"/a.cppm","/b.cppm","/main.cpp"},"app","app",23},
       {{"a","a.cppm","PUBLIC","/a.cppm","a",{}},{"b","b.cppm","PUBLIC","/b.cppm","b",{}},
        {"app","main.cpp","","/main.cpp","",{"a","b"}}},Json::object()};
    auto row=[](const char* kind,const char* source,const char* module,Strings imports,U records,U bytes,U bindings,U calls,U reuses) {
        return Json{{"kind",kind},{"source",source},{"module",module},{"imports",imports},
            {"interfaceRecords",records},{"interfaceBytes",bytes},{"typedBindings",bindings},{"importedCalls",calls},{"interfaceReuses",reuses}};
    };
    Json proof={{"moduleProgram",{{"scope","native-strict-module-program-v1"},{"manifestBytes",U(100)},
        {"providerUnits",U(2)},{"importerUnits",U(1)},{"interfaceReads",U(2)},{"interfaceRecords",U(2)},
        {"interfaceBytes",U(240)},{"typedBindings",U(2)},{"importedCalls",U(2)},{"interfaceReuses",U(2)},
        {"units",Json::array({row("provider","/a.cppm","a",{},1,120,0,0,0),row("provider","/b.cppm","b",{},1,120,0,0,0),
              row("importer","/main.cpp","",{"a","b"},0,0,2,2,2)})}}},
        {"work",{{"crossUnitEdges",U(2)}}},
        {"functions",Json::array({{{"symbolId",U(0)},{"unitIndex",U(0)}},{{"symbolId",U(1)},{"unitIndex",U(1)}},{{"symbolId",U(2)},{"unitIndex",U(2)}}})},
        {"edges",Json::array({{{"caller",U(2)},{"callee",U(0)}},{{"caller",U(2)},{"callee",U(1)}}})}};
    unsigned checks=0;
    auto check=[&](bool value){if(!value)throw std::runtime_error("module receipt check "+std::to_string(checks));++checks;};
    check(native_strict_module_report(proof,app,100));
    check(!native_strict_module_report(proof,app,99));
    auto bad=proof;bad["moduleProgram"]["units"][1]["source"]="/other.cppm";check(!native_strict_module_report(bad,app,100));
    bad=proof;bad["moduleProgram"]["units"][2]["imports"]=Strings{"b"};check(!native_strict_module_report(bad,app,100));
    bad=proof;bad["moduleProgram"]["interfaceBytes"]=U(239);check(!native_strict_module_report(bad,app,100));
    bad=proof;bad["moduleProgram"]["typedBindings"]=U(1);check(!native_strict_module_report(bad,app,100));
    bad=proof;bad["moduleProgram"]["importedCalls"]=U(1);check(!native_strict_module_report(bad,app,100));
    bad=proof;bad["moduleProgram"]["interfaceReuses"]=U(1);check(!native_strict_module_report(bad,app,100));
    bad=proof;bad["moduleProgram"]["units"][0]["typedBindings"]=U(1);check(!native_strict_module_report(bad,app,100));
    bad=proof;bad["edges"][0]["caller"]=U(1);check(!native_strict_module_report(bad,app,100));
    bad=proof;bad["edges"][0]["callee"]=U(777);check(!native_strict_module_report(bad,app,100));
    bad=proof;bad["moduleProgram"]["providerUnits"]=2;check(!native_strict_module_report(bad,app,100));
    check(!native_strict_module_capability(Json::object()));
    check(native_strict_module_capability(Json{{"capabilities",{{"strictModuleProgramScope","native-strict-module-program-v1"}}}}));
    std::cout<<"STRICT_MODULE_REPORT_UNIT checks="<<checks<<"\n";
}
