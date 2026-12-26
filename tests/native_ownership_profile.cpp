// SPDX-License-Identifier: Apache-2.0
#include "../src/native_ownership_profile.hpp"
#include <cassert>

int main(){
    using namespace cx;
    auto cap=Json::parse(R"({"backend":"native","ownershipSummaryScope":"native-interprocedural-ownership-v1"})");
    assert(native_ownership_capability(cap));cap.erase("ownershipSummaryScope");assert(!native_ownership_capability(cap));
    Plan plan{};plan.roots={"app"};Node app{};app.id="app";
    app.cfg=Json::parse(R"({"cpp":26,"native":{"kind":"app","modules":false,"sources":["provider.cpp","main.cpp"],"output":"consumer"}})");
    plan.nodes={{"app",app}};
    Options opt{};opt.command="build";opt.execution_mode="strict-program";
    assert(native_strict_program(plan,opt).sources==Strings({"provider.cpp","main.cpp"}));
    const auto reject=[&](Plan p,Options o){try{(void)native_strict_program(p,o);assert(false);}catch(const internal::Failure& e){assert(e.code=="ownership");}};
    auto badPlan=plan;badPlan.nodes.at("app").deps={"external"};reject(badPlan,opt);
    badPlan=plan;badPlan.nodes.at("app").cfg["native"]["sources"]={"provider.cpp"};reject(badPlan,opt);
    badPlan=plan;badPlan.nodes.at("app").cfg["native"]["sources"]={"provider.cpp","provider.cpp"};reject(badPlan,opt);
    badPlan=plan;badPlan.nodes.at("app").cfg["native"]["modules"]=true;reject(badPlan,opt);
    badPlan=plan;badPlan.nodes.at("app").cfg["native"]["flags"]={"--ownership-facts=arbitrary"};reject(badPlan,opt);
    badPlan=plan;badPlan.nodes.at("app").cfg["native"]["output"]="combined.o";reject(badPlan,opt);
    auto badOpt=opt;badOpt.typed_facts=true;reject(plan,badOpt);

    const Strings sources={"/src/provider.cpp","/src/main.cpp"};
    const auto safety=Json::parse(R"({"policy":{"cxxEdition":26},"summary":{"accepted":true,"objectBytes":1024,"functions":2,"sourceFunctionsChecked":2,"constantOnlyFunctions":0}})");
    const auto report=Json::parse(R"({"schema":"cxc.native-ownership-facts.v1","scope":"native-interprocedural-ownership-v1","accepted":true,"target":"linux-x64","cxxEdition":26,"sources":["/src/provider.cpp","/src/main.cpp"],"object":"/out/combined.o","objectBytes":1024,"bodySafety":"proved-closed-source","work":{"translationUnits":2,"functions":2,"edges":1,"crossUnitEdges":1,"summaryBuilds":2,"summaryReuses":1,"borrowParameterChecks":1,"borrowArgumentChecks":1,"borrowForwardChecks":0,"borrowReadChecks":1},"functions":[{"symbolId":0,"unitIndex":0,"name":"read_answer","result":1,"parameters":[5],"noexcept":true},{"symbolId":1,"unitIndex":1,"name":"main","result":1,"parameters":[],"noexcept":false}],"edges":[{"caller":1,"callee":0}]})");
    auto admit=[&](const Json& r){return native_ownership_report(r.dump(),sources,26,"/out/combined.o",1024,safety);};
    assert(admit(report)==report);
    assert(!native_ownership_report("",sources,26,"/out/combined.o",1024,safety));
    assert(!native_ownership_report(report.dump(),sources,23,"/out/combined.o",1024,safety));
    assert(!native_ownership_report(report.dump(),sources,26,"/out/combined.o",1023,safety));
    assert(!native_ownership_report("{\"accepted\":false,"+report.dump().substr(1),sources,26,"/out/combined.o",1024,safety));
    auto bad=[&](const char* key,auto value){auto r=report;r[Json::json_pointer(key)]=value;assert(!admit(r));};
    bad("/schema","old");bad("/scope","old");bad("/accepted",false);bad("/target","linux-arm64");
    bad("/sources/0","/src/main.cpp");bad("/object","/old/combined.o");bad("/bodySafety","ordinary");
    bad("/work/translationUnits",1);bad("/work/summaryBuilds",0);bad("/work/summaryReuses",0);
    bad("/work/crossUnitEdges",0);bad("/work/borrowReadChecks",-1);bad("/work/edges",2);
    bad("/functions/1/symbolId",0);bad("/functions/0/unitIndex",2);bad("/functions/0/result",5);
    bad("/functions/0/parameters/0",4);bad("/functions/0/noexcept",0);
    bad("/edges/0/caller",0);bad("/edges/0/callee",7);
    for(const auto& [key,value]:report.items()){auto r=report;r.erase(key);assert(!admit(r));}
    auto cycle=report;cycle["edges"].push_back({{"caller",0},{"callee",0}});cycle["work"]["edges"]=2;cycle["work"]["summaryReuses"]=2;assert(!admit(cycle));
    auto unsafe=safety;unsafe["summary"]["accepted"]=false;assert(!native_ownership_report(report.dump(),sources,26,"/out/combined.o",1024,unsafe));
    auto repeated=report;repeated["edges"].push_back(repeated["edges"][0]);repeated["work"]["edges"]=2;repeated["work"]["summaryReuses"]=2;repeated["work"]["crossUnitEdges"]=2;assert(admit(repeated));
}
