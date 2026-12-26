// SPDX-License-Identifier: Apache-2.0
#include "../src/native_sdk_discovery.hpp"
#include <cassert>

int main() {
    using namespace cx;
    auto cap=Json::parse(R"({"backend":"native","sdkDiscoverySchema":"cxc.native-sdk-discovery.v1","sdkAssemblyScope":"native-sdk-components-v1"})");
    assert(native_sdk_capability(cap));
    auto old=cap;old.erase("sdkDiscoverySchema");assert(!native_sdk_capability(old));
    cap["backend"]="gcc";assert(!native_sdk_capability(cap));
    assert(!native_sdk_prefix(Path("relative/bin/cxc")));
    assert(!native_sdk_prefix(Path("/sdk/driver/cxc")));
    assert(!native_sdk_prefix(Path("/sdk/bin/../bin/cxc")));

    const Path prefix("/prefix"), driver("/prefix/bin/cxc");
    auto report=Json::parse(R"({"schema":"cxc.native-sdk-discovery.v1","scope":"native-sdk-layout-v1","accepted":true,"backend":"native","frontend":"CXCfronted","profile":"native-minimal","assemblyScope":"native-sdk-components-v1","installedComponents":["core"],"selectedComponents":["core"],"version":"0.1.0","host":"linux","target":"linux-x64","triple":"x86_64-pc-linux-gnu","abi":"x86-64-sysv-itanium","objectFormat":"elf64","pointerBytes":8,"longBytes":8,"driverIdentity":"same-file","root":"/prefix","manifest":"/prefix/share/cxc/sdk.json","driver":"/prefix/bin/cxc","sysroot":"/prefix/sysroot","components":{"driver":{"available":true,"kind":"file","path":"/prefix/bin/cxc"},"frontend":{"available":true,"kind":"in-process","path":"/prefix/bin/cxc"},"linker":{"available":true,"kind":"in-process","path":"/prefix/bin/cxc"},"runtime":{"available":true,"kind":"in-process","path":"/prefix/bin/cxc"},"sysroot":{"available":true,"kind":"directory","path":"/prefix/sysroot"},"headers":{"available":true,"kind":"directory","path":"/prefix/sysroot/usr/include"},"libraries":{"available":true,"kind":"archive","path":"/prefix/sysroot/usr/lib/libcxrt-minimal.a"}},"capabilities":{"nativeCompile":true,"sdkAssemblyScope":"native-sdk-components-v1","strictScope":"native-runtime-scope-v1","strictRuleScope":"native-language-rules-v1","linkProofScope":"native-link-scope-v1","runtimeModel":"course-initial-thread","staticTls":true,"moduleProviderScope":"native-module-provider-v1","moduleImporterScope":"native-module-importer-v1","moduleBatchScope":"native-module-batch-v1","tuDependencyScope":"native-tu-dependencies-v1","typedFactsScope":"native-typed-facts-v1","diagnosticFactsScope":"native-production-diagnostics-v1","ownershipSummaryScope":"native-interprocedural-ownership-v1"},"work":{"manifestBytes":250,"pathProbes":5,"driverBytes":64,"headerFiles":8,"archiveBytes":4000,"archiveMembers":2,"moduleBmiBytes":0,"moduleObjectBytes":0,"moduleRecords":0}})");
    auto admit=[&](const Json& value){return native_sdk_report(value.dump(),prefix,driver,"0.1.0");};
    assert(admit(report)==report);
    assert(!native_sdk_report(report.dump(),prefix,"/unrelated/bin/cxc","0.1.0"));
    assert(!native_sdk_report(report.dump(),prefix,driver,"0.2.0"));
    assert(!native_sdk_report("",prefix,driver,"0.1.0"));
    assert(!native_sdk_report("{",prefix,driver,"0.1.0"));
    assert(!native_sdk_report(string(1024*1024+1,'x'),prefix,driver,"0.1.0"));
    assert(!native_sdk_report("{\"target\":\"wrong\","+report.dump().substr(1),prefix,driver,"0.1.0"));
    auto bad=[&](const char* path,auto value){
        auto copy=report;copy[Json::json_pointer(path)]=value;assert(!admit(copy));
    };
    bad("/schema","invalid");bad("/scope","legacy");bad("/accepted",false);
    bad("/backend","gcc");bad("/frontend","cc1plus");bad("/profile","full");
    bad("/version","0.0.0");bad("/host","windows");bad("/target","linux-arm64");
    bad("/triple","aarch64-linux-gnu");bad("/abi","unknown");bad("/objectFormat","coff");
    bad("/pointerBytes",4);bad("/longBytes","8");bad("/driverIdentity","different");
    bad("/root","/unrelated");bad("/manifest","/unrelated/sdk.json");
    bad("/driver","/usr/bin/g++");bad("/sysroot","/usr");bad("/components/frontend/path","/usr/bin/cc1plus");
    bad("/components/linker/kind","file");bad("/components/runtime/available",false);
    bad("/components/headers/available",false);bad("/components/headers/kind","deferred");bad("/components/libraries/path","/usr/lib");
    bad("/components/sysroot/path","/unrelated");bad("/capabilities/nativeCompile",false);
    bad("/capabilities/strictScope","full");bad("/capabilities/strictRuleScope","legacy");
    auto oldRules=report;oldRules["capabilities"].erase("strictRuleScope");assert(!admit(oldRules));bad("/capabilities/linkProofScope","legacy");
    bad("/capabilities/runtimeModel","posix");bad("/capabilities/staticTls",false);bad("/capabilities/moduleProviderScope","legacy");bad("/capabilities/moduleImporterScope","legacy");bad("/capabilities/moduleBatchScope","legacy");bad("/capabilities/tuDependencyScope","legacy");bad("/capabilities/typedFactsScope","legacy");bad("/capabilities/diagnosticFactsScope","legacy");bad("/capabilities/ownershipSummaryScope","legacy");
    auto noOwnership=report;noOwnership["capabilities"].erase("ownershipSummaryScope");assert(!admit(noOwnership));
    bad("/work/manifestBytes",0);bad("/work/pathProbes",-1);bad("/work/driverBytes","64");
    bad("/assemblyScope","old");bad("/capabilities/sdkAssemblyScope","old");bad("/selectedComponents",Strings{"modules"});bad("/work/moduleBmiBytes",1);bad("/work/headerFiles",7);bad("/work/archiveMembers",1);bad("/work/archiveBytes",0);
    assert(native_sdk_sysroot_argument(report)=="--sysroot=/prefix/sysroot");
    for(const auto& [key,value]:report.items()){
        auto copy=report;copy.erase(key);assert(!admit(copy));
    }
    for(const auto& [key,value]:report["components"].items()){
        auto copy=report;copy["components"].erase(key);assert(!admit(copy));
    }

    assert(!native_sdk_select_modules({}));
    assert(!native_sdk_select_modules({"core"}));
    assert(native_sdk_select_modules({"modules"}));
    assert(native_sdk_select_modules({"core","modules"}));
    for(auto selection:std::vector<Strings>{{"core","core"},{"bogus"}}) {
        try{(void)native_sdk_select_modules(selection);assert(false);}catch(const internal::Failure& e){assert(e.code=="sdk");}
    }
    auto modular=report;modular["profile"]="native-modular";modular["installedComponents"]=Strings{"core","modules"};
    assert(admit(modular)==modular);
    assert(!native_sdk_report(modular.dump(),prefix,driver,"0.1.0",true));
    modular["selectedComponents"]=Strings{"core","modules"};
    modular["components"]["modules"]=Json::parse(R"({"available":true,"kind":"native-bmi-object","module":"cx.sdk","bmi":"/prefix/sysroot/usr/lib/cxc/modules/cx.sdk.bmi","obj":"/prefix/sysroot/usr/lib/cxc/modules/cx.sdk.obj","cxxEdition":23,"exportedFunctions":2,"bmiBytes":256,"objectBytes":2048,"exportRecords":[{"name":"cx_sdk_min","symbol":"cx_sdk_min","returnType":"i32","parameterTypes":["i32","i32"],"linkage":"C","attachment":"global-module","noexcept":true,"file":"/src/cx.sdk.cppm","line":2,"column":12},{"name":"cx_sdk_max","symbol":"cx_sdk_max","returnType":"i32","parameterTypes":["i32","i32"],"linkage":"C","attachment":"global-module","noexcept":true,"file":"/src/cx.sdk.cppm","line":3,"column":12}]})");
    modular["work"]["moduleBmiBytes"]=256u;modular["work"]["moduleObjectBytes"]=2048u;modular["work"]["moduleRecords"]=2u;
    auto selected=[&](const Json& value){return native_sdk_report(value.dump(),prefix,driver,"0.1.0",true);};
    assert(selected(modular)==modular);assert(!admit(modular));
    for(auto [key,value]:std::vector<std::pair<string,Json>>{{"kind","file"},{"module","wrong"},{"bmi","/foreign/m.bmi"},
        {"obj","/foreign/m.obj"},{"cxxEdition",26},{"exportedFunctions",1},{"bmiBytes",0},{"objectBytes",0}}){
        auto copy=modular;copy["components"]["modules"][key]=value;assert(!selected(copy));
    }
    auto wrong=modular;wrong["components"]["modules"]["exportRecords"][0]["returnType"]="u32";assert(!selected(wrong));
    wrong=modular;wrong["components"]["modules"]["exportRecords"][0]["symbol"]="cx_sdk_max";assert(!selected(wrong));
    wrong=modular;wrong["work"]["moduleBmiBytes"]=257u;assert(!selected(wrong));
    wrong=modular;wrong["installedComponents"]=Strings{"core"};assert(!selected(wrong));
}
