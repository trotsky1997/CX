// SPDX-License-Identifier: Apache-2.0
#include "../src/native_link_profile.hpp"
#include "../src/native_executable_link_gate.hpp"
#include <cassert>
int main(){
    using namespace cx;
    assert(native_executable_link_gate("app",false,true));
    assert(native_executable_link_gate("test",false,true));
    assert(!native_executable_link_gate("static",false,true));
    assert(!native_executable_link_gate("shared",false,true));
    assert(!native_executable_link_gate("objects",false,true));
    assert(!native_executable_link_gate("bench",false,true));
    assert(!native_executable_link_gate("test",true,true));
    assert(!native_executable_link_gate("test",false,false));
    assert(!native_executable_link_gate("app",true,true));
    assert(!native_executable_link_gate("app",false,false));
    auto capability=Json::parse(R"({"backend":"native","linkProofScope":"native-link-scope-v1"})");
    assert(native_link_capability(capability));
    capability.erase("linkProofScope");assert(!native_link_capability(capability));
    capability["linkProofScope"]="native-link-scope-v1";capability["backend"]="gcc";
    assert(!native_link_capability(capability));
    auto report=Json::parse(R"({"schema":"cxc.native-link-facts.v1","requested":"cpu","symbols":{"cpu":0,"gpu":0},"archives":{"cpu":0,"gpu":0,"selectedMembers":0},"relocations":{"cpu":0,"gpu":0,"pc64Cpu":0,"pc64Gpu":0,"fallbackSections":0},"sectionBatches":[],"proof":{"scope":"native-link-scope-v1","target":"linux-x86_64","linker":"cxclinker","accepted":true,"validatedInputs":true,"validatedImage":true,"objects":2,"archiveInputs":0,"archiveMembersDecoded":0,"archiveMembersSelected":0,"inputSectionsChecked":5,"inputSymbolsChecked":4,"inputRelocationsChecked":2,"sections":3,"symbols":5,"relocations":2,"entryAddress":4194304,"textBytes":42,"rodataBytes":0,"dataBytes":0,"bssBytes":0,"executableBytes":4096,"runtimeScope":"native-runtime-scope-v1","runtimeMemberRequests":3,"runtimeMemberHits":1,"runtimeMembersBuilt":2,"runtimeCoreObjects":1,"runtimeSupportObjects":1,"runtimeEhMembers":0,"runtimeRttiMembers":0,"runtimeTlsFileBytes":0,"runtimeTlsMemoryBytes":0,"runtimeTlsBlockBytes":0,"runtimeTlsRelocations":0,"runtimeTlsStartup":false,"sdkScope":"native-sdk-installed-v1","sdkRoot":"/sdk","sdkSysroot":"/sdk/sysroot","sdkRuntimeArchive":"/sdk/sysroot/usr/lib/libcxrt-minimal.a","sdkRuntimeMembersDecoded":2,"sdkRuntimeMembersSelected":0}})");
    auto sdk=Json::parse(R"({"root":"/sdk","sysroot":"/sdk/sysroot","components":{"libraries":{"path":"/sdk/sysroot/usr/lib/libcxrt-minimal.a"}},"work":{"archiveMembers":2}})");
    auto admit=[&](const Json& value){return native_link_report(value.dump(),4096,sdk);};
    assert(admit(report));
    assert(!native_link_report("",4096,sdk));assert(!native_link_report("{",4096,sdk));
    assert(!native_link_report(string(native_link_report_limit+1,'x'),4096,sdk));
    assert(!native_link_report(report.dump(),0,sdk));assert(!native_link_report(report.dump(),4095,sdk));
    assert(!native_link_report("{\"schema\":false,"+report.dump().substr(1),4096,sdk));
    auto path_bad=[&](const char* path,auto value){
        auto copy=report;copy[Json::json_pointer(path)]=value;assert(!admit(copy));
    };
    path_bad("/proof/sdkScope","native-sdk-layout-v1");
    path_bad("/proof/sdkRoot","/wrong");path_bad("/proof/sdkSysroot","/usr");
    path_bad("/proof/sdkRuntimeArchive","/usr/lib/libc.a");
    path_bad("/proof/sdkRuntimeMembersDecoded",-1);path_bad("/proof/sdkRuntimeMembersDecoded",1);path_bad("/proof/sdkRuntimeMembersSelected",3);
    path_bad("/proof/sdkRuntimeMembersSelected",false);
    path_bad("/schema","cxc.native-link-facts.v0");path_bad("/requested","auto");
    path_bad("/proof/scope","old");path_bad("/proof/target","arm64");
    path_bad("/proof/linker","ld");path_bad("/proof/accepted",false);
    path_bad("/proof/validatedInputs",false);path_bad("/proof/validatedImage",false);
    path_bad("/proof/validatedInputs",1);
    path_bad("/proof/objects",0);path_bad("/proof/sections",0);
    path_bad("/proof/symbols",0);path_bad("/proof/textBytes",0);path_bad("/proof/entryAddress",0);
    path_bad("/proof/archiveMembersSelected",1);path_bad("/proof/executableBytes",4095);
    path_bad("/proof/runtimeScope","native-link-scope-v1");
    path_bad("/proof/runtimeMemberRequests",0);path_bad("/proof/runtimeMemberHits",4);
    path_bad("/proof/runtimeMembersBuilt",1);path_bad("/proof/runtimeCoreObjects",2);
    path_bad("/proof/runtimeSupportObjects",3);
    path_bad("/proof/runtimeEhMembers",-1);path_bad("/proof/runtimeRttiMembers","0");
    path_bad("/proof/runtimeTlsStartup",1);path_bad("/proof/runtimeTlsStartup",true);
    path_bad("/proof/runtimeTlsFileBytes",1);path_bad("/proof/runtimeTlsMemoryBytes",1);
    path_bad("/proof/runtimeTlsBlockBytes",1);path_bad("/proof/runtimeTlsRelocations",1);
    path_bad("/proof/relocations",-1);path_bad("/proof/inputSectionsChecked","5");
    path_bad("/symbols/gpu",1);path_bad("/archives/gpu",1);
    path_bad("/relocations/gpu",1);path_bad("/relocations/pc64Gpu",1);
    path_bad("/relocations/fallbackSections",1);path_bad("/relocations/cpu",false);
    auto absent=report;absent.erase("proof");assert(!admit(absent));
    for(const auto& [name,value]:report.at("proof").items()){
        auto copy=report;copy["proof"].erase(name);assert(!admit(copy));
    }
    auto archive=report;
    archive["proof"]["archiveInputs"]=1;archive["proof"]["archiveMembersDecoded"]=2;
    archive["proof"]["archiveMembersSelected"]=1;assert(admit(archive));
    auto tls=report;auto& proof=tls["proof"];
    proof["runtimeTlsStartup"]=true;proof["runtimeTlsFileBytes"]=8;
    proof["runtimeTlsMemoryBytes"]=16;proof["runtimeTlsBlockBytes"]=32;
    proof["runtimeTlsRelocations"]=1;assert(admit(tls));
    proof["runtimeTlsBlockBytes"]=8;assert(!admit(tls));
    proof["runtimeTlsBlockBytes"]=32;proof["runtimeTlsFileBytes"]=17;assert(!admit(tls));
}
