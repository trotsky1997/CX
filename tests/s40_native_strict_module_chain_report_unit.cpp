// SPDX-License-Identifier: Apache-2.0
#include "native_strict_module_execution.hpp"
#include <iostream>
using namespace cx;
int main() {
    using U=uint64_t;
    NativeStrictModuleApplication app{{{"/leaf.cppm","/bridge.cppm","/main.cpp"},"app","app",23},
      {{"leaf","leaf.cppm","PUBLIC","/leaf.cppm","leaf",{}},
       {"bridge","bridge.cppm","PUBLIC","/bridge.cppm","bridge",{"leaf"}},
       {"app","main.cpp","","/main.cpp","",{"bridge"}}},Json::object(),true};
    auto row=[](const char* kind,const char* source,const char* module,Strings imports,U records,U bytes,U bindings,U calls,U reuses) {
        return Json{{"kind",kind},{"source",source},{"module",module},{"imports",imports},
        {"interfaceRecords",records},{"interfaceBytes",bytes},{"typedBindings",bindings},{"importedCalls",calls},{"interfaceReuses",reuses}};
    };
    Json proof={{"moduleProgram",{{"scope","native-strict-module-program-v1"},{"chainScope","native-strict-module-chain-v1"},
        {"manifestBytes",U(100)},{"providerUnits",U(2)},{"importerUnits",U(1)},{"interfaceReads",U(2)},
        {"interfaceRecords",U(2)},{"interfaceBytes",U(240)},{"typedBindings",U(2)},{"importedCalls",U(3)},
        {"interfaceReuses",U(2)},{"providerImportEdges",U(1)},{"providerImportedCalls",U(1)},
        {"units",Json::array({row("provider","/leaf.cppm","leaf",{},1,120,0,0,0),
              row("provider","/bridge.cppm","bridge",{"leaf"},1,120,1,1,1),
              row("importer","/main.cpp","",{"bridge"},0,0,1,2,1)})}}},
        {"work",{{"crossUnitEdges",U(3)}}},
        {"functions",Json::array({{{"symbolId",U(0)},{"unitIndex",U(0)}},{{"symbolId",U(1)},{"unitIndex",U(0)}},
            {{"symbolId",U(2)},{"unitIndex",U(1)}},{{"symbolId",U(3)},{"unitIndex",U(2)}}})},
        {"edges",Json::array({{{"caller",U(1)},{"callee",U(0)}},{{"caller",U(2)},{"callee",U(1)}},
            {{"caller",U(3)},{"callee",U(2)}},{{"caller",U(3)},{"callee",U(2)}}})}};
    unsigned checks=0;
    auto check=[&](bool v){if(!v)throw std::runtime_error("chain receipt check "+std::to_string(checks));++checks;};
    check(native_strict_module_report(proof,app,100));
    const auto request=native_strict_module_request(app);
    check(request=="cxc-native-strict-module-program/1\nprovider\tleaf\t/leaf.cppm\nprovider\tbridge\t/bridge.cppm\tleaf\nimporter\t/main.cpp\tbridge\n");
    auto bad=proof;bad["moduleProgram"].erase("chainScope");check(!native_strict_module_report(bad,app,100));
    bad=proof;bad["moduleProgram"]["providerImportEdges"]=U(2);check(!native_strict_module_report(bad,app,100));
    bad=proof;bad["moduleProgram"]["providerImportedCalls"]=U(0);check(!native_strict_module_report(bad,app,100));
    bad=proof;bad["moduleProgram"]["units"][1]["typedBindings"]=U(0);check(!native_strict_module_report(bad,app,100));
    bad=proof;bad["moduleProgram"]["units"][1]["imports"]=Strings{"bridge"};check(!native_strict_module_report(bad,app,100));
    bad=proof;bad["moduleProgram"]["units"][1]["importedCalls"]=U(0);check(!native_strict_module_report(bad,app,100));
    bad=proof;bad["edges"][2]["callee"]=U(1);check(!native_strict_module_report(bad,app,100));
    bad=proof;bad["edges"][1]["caller"]=U(0);bad["edges"][1]["callee"]=U(2);check(!native_strict_module_report(bad,app,100));
    bad=proof;bad["moduleProgram"]["units"][1]["interfaceReuses"]=U(2);check(!native_strict_module_report(bad,app,100));
    check(!native_strict_module_chain_capability(Json{{"capabilities",{{"strictModuleProgramScope","native-strict-module-program-v1"}}}}));
    check(native_strict_module_chain_capability(Json{{"capabilities",{{"strictModuleProgramScope","native-strict-module-program-v1"},
                            {"strictModuleChainScope","native-strict-module-chain-v1"}}}}));
    std::cout<<"STRICT_MODULE_CHAIN_REPORT_UNIT checks="<<checks<<"\n";
}
