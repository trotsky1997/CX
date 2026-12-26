// SPDX-License-Identifier: Apache-2.0
#include "native_module_batch.hpp"
#include <cassert>
using namespace cx;
int main(){
    auto cap=Json::parse(R"({"backend":"native","moduleBatchScope":"native-module-batch-v1"})");
    assert(native_module_batch_capability(cap));cap.erase("moduleBatchScope");assert(!native_module_batch_capability(cap));
    Plan plan;
    plan.roots={"app"};plan.order={"alpha","beta","app"};
    for(const auto& name:Strings{"alpha","beta"}) {
        Node n;n.id=name;n.alias=name;
        n.cfg={{"cpp",26},{"exports",Strings{name}},{"native",{{"kind","static"},{"modules",true},
            {"sources",Strings{name+".cppm"}},{"moduleInterfaces",{{name+".cppm","PUBLIC"}}}}}};
        plan.nodes[name]=n;
    }
    Node app;app.id="app";app.deps={"alpha","beta"};
    app.cfg=Json::parse(R"({"cpp":26,"native":{"kind":"app","modules":true,"sources":["main.cpp"]}})");
    plan.nodes["app"]=app;
    Options opt;opt.command="build";opt.offline=true;opt.execution_mode="ordinary-module";
    auto model=native_module_batch_application(plan,opt);assert(model.providers.size()==2 && model.providers[0].unit.name=="alpha");
    auto reject=[&](Plan p,Options o){try{(void)native_module_batch_application(p,o);assert(false);}catch(const internal::Failure& e){assert(e.code=="module");}};
    auto wrong=opt;wrong.execution_mode="compile";reject(plan,wrong);
    wrong=opt;wrong.offline=false;reject(plan,wrong);
    auto bad=plan;bad.nodes["beta"].deps={"alpha"};reject(bad,opt);
    bad=plan;bad.nodes["beta"].cfg["exports"]=Strings{"alpha"};reject(bad,opt);
    bad=plan;bad.nodes["app"].deps.pop_back();reject(bad,opt);
    std::vector<NativeBatchProviderPaths> paths{{"alpha","alpha","/src/a.cppm","/out/a.o","/out/a.bmi","/out/a.json","/out/a.jsonl"},
        {"beta","beta","/src/b.cppm","/out/b.o","/out/b.bmi","/out/b.json","/out/b.jsonl"}};
    NativeBatchImporterPaths importer{"/src/main.cpp","/out/i.o","/out/i.json",{"alpha","beta"}};
    auto request=native_module_batch_request(paths,importer);
    assert(request=="cxc-native-module-batch/1\nprovider\talpha\t/src/a.cppm\t/out/a.o\t/out/a.bmi\t/out/a.json\t/out/a.jsonl\nprovider\tbeta\t/src/b.cppm\t/out/b.o\t/out/b.bmi\t/out/b.json\t/out/b.jsonl\nimporter\t/src/main.cpp\t/out/i.o\t/out/i.json\talpha,beta\n");
    try{(void)native_batch_field("bad\tfield");assert(false);}catch(const internal::Failure& e){assert(e.code=="module");}
    auto a=Json::parse(R"({"module":"alpha","bmi":"/out/a.bmi","bmiBytes":120,"cxxEdition":26,"exportedFunctions":1,"objectBytes":832,"exportRecords":[{"symbol":"a"}]})");
    auto b=Json::parse(R"({"module":"beta","bmi":"/out/b.bmi","bmiBytes":150,"cxxEdition":26,"exportedFunctions":1,"objectBytes":968,"exportRecords":[{"symbol":"b"}]})");
    std::vector<Json> providers{a,b};
    auto imported=Json::parse(R"({"schema":"cxc.native-module-importer.v1","scope":"native-module-importer-v1","accepted":true,"target":"linux-x64","cxxEdition":26,"source":"/src/main.cpp","object":"/out/i.o","objectBytes":1000,"importRequests":3,"modulesLoaded":2,"moduleReuses":1,"bmiBytes":270,"bmiRecordsRead":0,"bmiRecordsBound":2,"bmiReads":0,"bmiBytesRead":0,"batchBmiReuses":2,"importedFunctions":2,"typedBindings":2,"importedCalls":2,"validatedBmis":true,"validatedObject":true,"bodySafety":"unproved","safety":"ordinary-native","modules":[{"name":"beta","bmi":"/out/b.bmi","cxxEdition":26,"exportedFunctions":1,"bmiBytes":150},{"name":"alpha","bmi":"/out/a.bmi","cxxEdition":26,"exportedFunctions":1,"bmiBytes":120}],"importedSymbols":["a","b"]})");
    auto admit_import=[&](const Json& report){return native_module_importer_report(report.dump(),providers,26,importer.source,importer.object,1000,true);};
    assert(admit_import(imported)==imported);
    for(const char* key:{"bmiRecordsRead","bmiReads","bmiBytesRead","bmiRecordsBound","batchBmiReuses"}){
        auto wrong=imported;wrong[key]=123;assert(!admit_import(wrong));
        wrong=imported;wrong.erase(key);assert(!admit_import(wrong));
    }
    auto wrong_import=imported;wrong_import["modules"][1]["name"]="beta";assert(!admit_import(wrong_import));
    auto batch=Json::parse(R"({"schema":"cxc.native-module-batch.v1","scope":"native-module-batch-v1","target":"linux-x64","accepted":true,"cxxEdition":26,"safety":"ordinary-native","bodySafety":"unproved","validatedBmis":true,"validatedObjects":true,"providerUnits":2,"importerUnits":1,"unitsCompiled":3,"bmiWrites":2,"bmiWriteRecords":2,"bmiBytesWritten":270,"bmiReads":2,"bmiReadRecords":2,"bmiBytesRead":270,"bmiReuses":2,"importRequests":3,"moduleReuses":1,"typedBindings":2,"importedCalls":2,"objectBytes":2800,"units":[{"kind":"provider","module":"alpha","source":"/src/a.cppm","object":"/out/a.o","bmi":"/out/a.bmi","facts":"/out/a.json","safetyReport":"/out/a.jsonl","objectBytes":832,"bmiBytes":120,"exportedFunctions":1},{"kind":"provider","module":"beta","source":"/src/b.cppm","object":"/out/b.o","bmi":"/out/b.bmi","facts":"/out/b.json","safetyReport":"/out/b.jsonl","objectBytes":968,"bmiBytes":150,"exportedFunctions":1},{"kind":"importer","source":"/src/main.cpp","object":"/out/i.o","facts":"/out/i.json","imports":["alpha","beta"],"objectBytes":1000,"importRequests":3,"bmiReuses":2,"typedBindings":2,"importedCalls":2}]})");
    auto admit=[&](const Json& report){return native_module_batch_report(report.dump(),26,paths,importer,providers,imported);};
    assert(admit(batch)==batch);
    for(const char* key:{"providerUnits","importerUnits","unitsCompiled","bmiWrites","bmiWriteRecords","bmiBytesWritten",
        "bmiReads","bmiReadRecords","bmiBytesRead","bmiReuses","importRequests","moduleReuses","typedBindings","importedCalls","objectBytes"}){
        auto wrong=batch;wrong[key]=9999;assert(!admit(wrong));wrong=batch;wrong.erase(key);assert(!admit(wrong));
    }
    auto mismatch=batch;mismatch["units"][1]["object"]="/out/a.o";assert(!admit(mismatch));
    mismatch=batch;mismatch["units"][2]["imports"]=Strings{"alpha"};assert(!admit(mismatch));
    mismatch=batch;mismatch["units"][0]["safetyReport"]="/out/b.jsonl";assert(!admit(mismatch));
    mismatch=batch;mismatch["safety"]="strict";assert(!admit(mismatch));
}
