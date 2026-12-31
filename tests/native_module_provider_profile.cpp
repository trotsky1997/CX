// SPDX-License-Identifier: Apache-2.0
#include "../src/native_module_provider.hpp"
#include <cassert>

int main(){
    using namespace cx;
    auto cap=Json::parse(R"({"backend":"native","moduleProviderScope":"native-module-provider-v1"})");
    assert(native_module_provider_capability(cap));cap.erase("moduleProviderScope");
    assert(!native_module_provider_capability(cap));
    Plan plan{};plan.roots={"provider"};
    Node node{};node.id="provider";node.alias="provider";
    node.cfg=Json::parse(R"({"cpp":26,"exports":["provider"],"native":{"kind":"static","modules":true,"sources":["provider.cppm"],"moduleInterfaces":{"provider.cppm":"PUBLIC"}}})");
    plan.nodes.emplace("provider",node);
    Options opt{};opt.command="build";
    assert(native_module_provider_requested(plan));assert(native_module_provider(plan,opt).name=="provider");
    auto refuse=[&](const Plan& p,const Options& o){
        try{(void)native_module_provider(p,o);assert(false);}catch(const internal::Failure& e){assert(e.code=="module");}
    };
    auto run=opt;run.command="run";refuse(plan,run);
    auto wrong=plan;wrong.nodes.at("provider").cfg["native"]["moduleInterfaces"]["provider.cppm"]="PRIVATE";refuse(wrong,opt);
    wrong=plan;wrong.nodes.at("provider").cfg["native"]["sources"].push_back("client.cpp");refuse(wrong,opt);
    wrong=plan;wrong.nodes.at("provider").deps={"dependency"};refuse(wrong,opt);
    const Path source("/source/provider.cppm"),object("/out/provider.o"),bmi("/out/provider.bmi");
    auto report=Json::parse(R"({"schema":"cxc.native-module-provider.v1","scope":"native-module-provider-v1","accepted":true,"module":"provider","target":"linux-x64","cxxEdition":26,"source":"/source/provider.cppm","object":"/out/provider.o","bmi":"/out/provider.bmi","objectBytes":1024,"bmiBytes":128,"exportedFunctions":1,"privateFunctions":1,"typedDeclarations":2,"validatedBmi":true,"validatedObject":true,"exportRecords":[{"name":"answer","symbol":"answer","returnType":"int","parameterTypes":[],"file":"/source/provider.cppm","line":3,"column":24,"linkage":"C","attachment":"global-module","noexcept":true}]})");
    auto admit=[&](const Json& value){return native_module_provider_report(value.dump(),"provider",26,source,object,bmi,1024,128);};
    assert(admit(report)==report);
    assert(!native_module_provider_report(report.dump(),"wrong",26,source,object,bmi,1024,128));
    assert(!native_module_provider_report(report.dump(),"provider",23,source,object,bmi,1024,128));
    assert(!native_module_provider_report(report.dump(),"provider",26,source,object,bmi,1025,128));
    assert(!native_module_provider_report(report.dump(),"provider",26,source,object,bmi,1024,129));
    assert(!native_module_provider_report("", "provider",26,source,object,bmi,1024,128));
    assert(!native_module_provider_report("{\"module\":\"wrong\","+report.dump().substr(1),"provider",26,source,object,bmi,1024,128));
    auto bad=[&](const char* path,auto value){auto copy=report;copy[Json::json_pointer(path)]=value;assert(!admit(copy));};
    bad("/module",42);bad("/module",nullptr);bad("/module",Json::array({"provider"}));
    bad("/module",string("provider\0other",14));
    bad("/schema","old");bad("/scope","old");bad("/accepted",false);bad("/target","linux-arm64");
    bad("/source","/wrong");bad("/object","/wrong");bad("/bmi","/wrong");bad("/validatedBmi",false);bad("/validatedObject",false);
    bad("/objectBytes",0);bad("/bmiBytes",-1);bad("/exportedFunctions",0);bad("/typedDeclarations",1);bad("/privateFunctions",2);
    bad("/exportRecords",Json::array());bad("/exportRecords/0/name","");bad("/exportRecords/0/symbol","");
    bad("/exportRecords/0/linkage","C++");bad("/exportRecords/0/attachment","named-module");bad("/exportRecords/0/noexcept",1);
    bad("/exportRecords/0/file","/wrong");bad("/exportRecords/0/line",0);bad("/exportRecords/0/column",false);
    bad("/exportRecords/0/returnType","");bad("/exportRecords/0/parameterTypes",false);
    for(const auto& [key,value]:report.items()){auto copy=report;copy.erase(key);assert(!admit(copy));}
    auto duplicate=report;duplicate["exportedFunctions"]=2;duplicate["typedDeclarations"]=3;
    duplicate["exportRecords"].push_back(duplicate["exportRecords"][0]);assert(!admit(duplicate));
}
