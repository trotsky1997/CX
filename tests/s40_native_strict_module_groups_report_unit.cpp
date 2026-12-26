// SPDX-License-Identifier: Apache-2.0
#include "native_strict_module_execution.hpp"
#include <iostream>
using namespace cx;
int main() {
    using U=uint64_t;
    NativeStrictModuleApplication app{{{"/help.cpp","/provider.cppm","/main.cpp"},"app","app",23},
       {{"pkg","help.cpp","","/help.cpp","",{}},{"pkg","provider.cppm","PUBLIC","/provider.cppm","m",{}},
        {"app","main.cpp","","/main.cpp","",{"m"}}},Json::object(),false,true,1};
    auto row=[](const char* kind,const char* source,const char* pkg,const char* module,Strings imports,
        U records,U bytes,U bindings,U calls,U reuses,U sb,U sc,U sf) {
        return Json{{"kind",kind},{"source",source},{"package",pkg},{"module",module},{"imports",imports},
            {"interfaceRecords",records},{"interfaceBytes",bytes},{"typedBindings",bindings},{"importedCalls",calls},
            {"interfaceReuses",reuses},{"supportBindings",sb},{"supportCalls",sc},{"supportFunctions",sf}};
    };
    Json proof={{"moduleProgram",{{"scope","native-strict-module-program-v1"},{"chainScope","native-strict-module-chain-v1"},
       {"groupScope","native-strict-module-source-groups-v1"},{"manifestBytes",U(100)},
       {"providerUnits",U(1)},{"importerUnits",U(1)},{"supportUnits",U(1)},{"supportBindings",U(1)},{"supportCalls",U(1)},
       {"interfaceReads",U(1)},{"interfaceRecords",U(1)},{"interfaceBytes",U(120)},{"typedBindings",U(1)},
       {"importedCalls",U(2)},{"interfaceReuses",U(1)},{"providerImportEdges",U(0)},{"providerImportedCalls",U(0)},
       {"units",Json::array({row("support","/help.cpp","pkg","",{},0,0,0,0,0,0,0,1),
          row("provider","/provider.cppm","pkg","m",{},1,120,0,0,0,1,1,0),
          row("importer","/main.cpp","app","",{"m"},0,0,1,2,1,0,0,0)})}}},
       {"work",{{"crossUnitEdges",U(3)}}},
       {"functions",Json::array({{{"symbolId",U(0)},{"unitIndex",U(0)},{"result",U(1)},{"parameters",Json::array({U(1)})}},
          {{"symbolId",U(1)},{"unitIndex",U(1)}},{{"symbolId",U(2)},{"unitIndex",U(2)}}})},
       {"edges",Json::array({{{"caller",U(1)},{"callee",U(0)}},{{"caller",U(2)},{"callee",U(1)}},
          {{"caller",U(2)},{"callee",U(1)}}})}};
    unsigned checks=0;
    auto check=[&](bool ok){if(!ok)throw std::runtime_error("source group report check "+std::to_string(checks));++checks;};
    check(native_strict_module_report(proof,app,100));
    check(native_strict_module_request(app)=="cxc-native-strict-module-program/2\nsupport\tpkg\t/help.cpp\nprovider\tpkg\tm\t/provider.cppm\t-\nimporter\tapp\t/main.cpp\tm\n");
    auto bad=proof;bad["moduleProgram"].erase("groupScope");check(!native_strict_module_report(bad,app,100));
    bad=proof;bad["moduleProgram"]["units"][0]["package"]="other";check(!native_strict_module_report(bad,app,100));
    bad=proof;bad["moduleProgram"]["units"][0]["supportFunctions"]=U(2);check(!native_strict_module_report(bad,app,100));
    bad=proof;bad["moduleProgram"]["supportBindings"]=U(2);check(!native_strict_module_report(bad,app,100));
    bad=proof;bad["moduleProgram"]["supportCalls"]=U(0);check(!native_strict_module_report(bad,app,100));
    bad=proof;bad["edges"][1]["callee"]=U(0);check(!native_strict_module_report(bad,app,100));
    auto wrong=app;wrong.units[0].package="other";bad=proof;bad["moduleProgram"]["units"][0]["package"]="other";
    check(!native_strict_module_report(bad,wrong,100));
    bad=proof;bad["functions"][0]["parameters"]=Json::array({U(5)});check(!native_strict_module_report(bad,app,100));
    bad=proof;bad["moduleProgram"]["units"][0]["interfaceRecords"]=U(1);check(!native_strict_module_report(bad,app,100));
    bad=proof;bad["edges"][0]["callee"]=U(1);check(!native_strict_module_report(bad,app,100));
    Json sdk={{"capabilities",{{"strictModuleProgramScope","native-strict-module-program-v1"},
        {"strictModuleChainScope","native-strict-module-chain-v1"},{"strictModuleGroupsScope","native-strict-module-source-groups-v1"}}}};
    check(native_strict_module_groups_capability(sdk));sdk["capabilities"].erase("strictModuleGroupsScope");
    check(!native_strict_module_groups_capability(sdk));
    std::cout<<"STRICT_MODULE_GROUPS_REPORT_UNIT checks="<<checks<<"\n";
}
