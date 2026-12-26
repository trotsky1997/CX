// SPDX-License-Identifier: Apache-2.0
#include "../src/native_module_importer.hpp"
#include <cassert>
int main(){
    using namespace cx;
    auto cap=Json::parse(R"({"backend":"native","moduleImporterScope":"native-module-importer-v1"})");
    assert(native_module_importer_capability(cap));cap.erase("moduleImporterScope");assert(!native_module_importer_capability(cap));
    Plan plan{};plan.roots={"app"};
    Node provider{};provider.id="provider";provider.cfg=Json::parse(R"({"cpp":26,"exports":["m"],"native":{"kind":"static","modules":true,"sources":["m.cppm"],"moduleInterfaces":{"m.cppm":"PUBLIC"}}})");
    Node app{};app.id="app";app.deps={"provider"};app.cfg=Json::parse(R"({"cpp":26,"native":{"kind":"app","modules":true,"sources":["main.cpp"],"output":"consumer"}})");
    plan.nodes={{"provider",provider},{"app",app}};
    Options opt{};opt.command="build";opt.execution_mode="ordinary-module";
    assert(native_module_importer_requested(plan));assert(native_module_importer(plan,opt).provider.name=="m");
    auto reject=[&](Plan p){try{(void)native_module_importer(p,opt);assert(false);}catch(const internal::Failure& e){assert(e.code=="module");}};
    auto bad_plan=plan;bad_plan.nodes.at("app").deps.clear();reject(bad_plan);
    bad_plan=plan;bad_plan.nodes.at("app").cfg["cpp"]=23;reject(bad_plan);
    bad_plan=plan;bad_plan.nodes.at("app").cfg["native"]["sources"].push_back("other.cpp");reject(bad_plan);
    bad_plan=plan;bad_plan.nodes.at("app").cfg["native"]["output"]="../wrong";reject(bad_plan);
    const auto known=Json::parse(R"({"module":"m","bmi":"/out/provider.bmi","bmiBytes":250,"cxxEdition":26,"exportedFunctions":1,"exportRecords":[{"symbol":"answer"}]})");
    auto report=Json::parse(R"({"schema":"cxc.native-module-importer.v1","scope":"native-module-importer-v1","accepted":true,"target":"linux-x64","cxxEdition":26,"source":"/src/main.cpp","object":"/out/importer.o","objectBytes":1024,"importRequests":1,"modulesLoaded":1,"moduleReuses":0,"bmiBytes":250,"bmiRecordsRead":1,"importedFunctions":1,"typedBindings":1,"importedCalls":1,"validatedBmis":true,"validatedObject":true,"bodySafety":"unproved","safety":"ordinary-native","modules":[{"name":"m","bmi":"/out/provider.bmi","cxxEdition":26,"exportedFunctions":1,"bmiBytes":250}],"importedSymbols":["answer"]})");
    auto admit=[&](const Json& r){return native_module_importer_report(r.dump(),known,26,"/src/main.cpp","/out/importer.o",1024);};
    assert(admit(report)==report);
    assert(!native_module_importer_report(report.dump(),known,23,"/src/main.cpp","/out/importer.o",1024));
    assert(!native_module_importer_report(report.dump(),known,26,"/src/main.cpp","/out/importer.o",1023));
    assert(!native_module_importer_report("{\"safety\":\"strict\","+report.dump().substr(1),known,26,"/src/main.cpp","/out/importer.o",1024));
    auto bad=[&](const char* path,auto v){auto copy=report;copy[Json::json_pointer(path)]=v;assert(!admit(copy));};
    bad("/schema","old");bad("/scope","old");bad("/accepted",false);bad("/target","linux-arm64");
    bad("/bodySafety","proved");bad("/safety","strict");bad("/source","/wrong");bad("/object","/wrong");
    bad("/validatedBmis",false);bad("/validatedObject",false);bad("/objectBytes",0);
    bad("/importRequests",0);bad("/modulesLoaded",2);bad("/moduleReuses",1);bad("/bmiBytes",249);
    bad("/bmiRecordsRead",2);bad("/importedFunctions",0);bad("/typedBindings",2);
    bad("/importedCalls",0);bad("/modules/0/name","wrong");bad("/modules/0/bmi","/wrong");
    bad("/modules/0/cxxEdition",23);bad("/modules/0/exportedFunctions",2);bad("/modules/0/bmiBytes",249);
    bad("/importedSymbols/0","unoffered");bad("/importedSymbols",Json::array());bad("/modules/0/bmiBytes",250.0);
    for(const auto& [key,v]:report.items()){auto copy=report;copy.erase(key);assert(!admit(copy));}
    auto repeated=report;repeated["importRequests"]=2;repeated["moduleReuses"]=1;repeated["importedCalls"]=3;assert(admit(repeated));
    repeated["importedSymbols"].push_back("answer");assert(!admit(repeated));
}
