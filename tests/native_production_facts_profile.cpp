// SPDX-License-Identifier: Apache-2.0
#include "../src/native_production_facts.hpp"
#include <cassert>
int main(){
    using namespace cx;
    auto cap=Json::parse(R"({"backend":"native","typedFactsScope":"native-typed-facts-v1","diagnosticFactsScope":"native-production-diagnostics-v1"})");
    assert(native_production_facts_capability(cap));cap.erase("typedFactsScope");assert(!native_production_facts_capability(cap));
    const auto typed=Json::parse(R"({"schema":"cxc.native-typed-facts.v1","scope":"native-typed-facts-v1","frontend":"CXCfronted","accepted":true,"source":"main.cpp","target":"linux-x64","columnUnit":"byte","cxxEdition":26,"safety":"strict","dependencies":[],"imports":[],"types":[{"id":1,"kind":"fundamental","fundamental":"int","cv":0,"elementTypeId":null,"parameterTypeIds":[]}],"entities":[{"id":1,"kind":"variable","name":"v","typeId":1,"defined":null,"instantiated":null,"primaryEntityId":null,"imported":false,"module":null}],"declarations":[{"file":"main.cpp","line":1,"column":1,"entityId":1,"typeId":1}],"expressions":[{"file":"main.cpp","line":1,"column":10,"expressionKind":1,"valueCategory":"lvalue","typeId":1,"entityId":1,"directCall":false,"conversion":null}],"lowering":{"functions":1,"blocks":1,"instructions":2,"symbols":1},"work":{"walkNodes":4,"typeRequests":3,"typeRows":1,"entityRequests":2,"entityRows":1,"declarations":1,"expressions":1,"conversions":0,"directCalls":0,"templateInstances":0,"importedEntities":0,"dependencies":0}})");
    auto admit=[&](const Json& r){return native_typed_facts(r.dump(),"/src","/src/main.cpp",26,true,{});};
    assert(admit(typed)==typed);
    assert(!native_typed_facts(typed.dump(),"/src","/src/wrong.cpp",26,true,{}));
    assert(!native_typed_facts(typed.dump(),"/src","/src/main.cpp",23,true,{}));
    assert(!native_typed_facts(typed.dump(),"/src","/src/main.cpp",26,false,{}));
    assert(!native_typed_facts("{\"accepted\":false,"+typed.dump().substr(1),"/src","/src/main.cpp",26,true,{}));
    auto bad=[&](const char* path,auto value){auto copy=typed;copy[Json::json_pointer(path)]=value;assert(!admit(copy));};
    bad("/schema","old");bad("/scope","old");bad("/accepted",false);bad("/columnUnit","utf16");
    bad("/types/0/id",0);bad("/types/0/elementTypeId",2);bad("/types/0/cv","0");
    bad("/entities/0/typeId",2);bad("/entities/0/primaryEntityId",2);bad("/entities/0/imported",true);
    bad("/declarations/0/entityId",2);bad("/declarations/0/column",0);
    bad("/expressions/0/typeId",2);bad("/expressions/0/entityId",2);bad("/expressions/0/valueCategory","guess");
    bad("/expressions/0/directCall",true);bad("/work/typeRequests",0);bad("/work/typeRows",2);
    bad("/work/entityRows",2);bad("/work/declarations",2);bad("/work/expressions",2);
    bad("/work/conversions",1);bad("/work/directCalls",1);bad("/work/importedEntities",1);
    bad("/work/templateInstances",1);bad("/work/dependencies",1);bad("/lowering/functions",-1);
    for(const auto& [name,v]:typed.items()){auto copy=typed;copy.erase(name);assert(!admit(copy));}
    auto nullable=typed;nullable["entities"][0]["name"]=nullptr;nullable["types"][0]["parameterTypeIds"]=Json::array({nullptr});
    assert(admit(nullable));
    auto borrowed=typed;borrowed["safety"]="ordinary-native";borrowed["imports"]=Json::array({{{"name","m"},{"bmi","/out/m.bmi"}}});
    borrowed["entities"][0]["imported"]=true;borrowed["entities"][0]["module"]="m";borrowed["work"]["importedEntities"]=1;
    assert(native_typed_facts(borrowed.dump(),"/src","/src/main.cpp",26,false,{{"m","/out/m.bmi"}}));
    assert(!native_typed_facts(borrowed.dump(),"/src","/src/main.cpp",26,false,{{"m","/wrong.bmi"}}));

    const auto diagnostic=Json::parse(R"({"schema":"cxc.native-diagnostic-facts.v1","scope":"native-production-diagnostics-v1","frontend":"CXCfronted","target":"linux-x64","source":"main.cpp","accepted":false,"complete":true,"diagnosticCount":1,"omittedDiagnostics":0,"locationQueries":1,"rangeQueries":1,"diagnostics":[{"severity":"error","stage":"semantic","message":"undeclared name","code":null,"location":{"file":"main.cpp","line":1,"column":19,"columnUnit":"byte","system":false},"range":{"source":"written-token","start":{"file":"main.cpp","line":1,"column":19,"columnUnit":"byte","system":false},"end":{"file":"main.cpp","line":1,"column":23,"columnUnit":"byte","system":false},"endInclusive":true}}]})");
    auto diag=[&](const Json& r){return native_diagnostic_facts(r.dump(),"/src","/src/main.cpp",false);};
    assert(diag(diagnostic)==diagnostic);
    const auto normalized=native_production_diagnostics(diagnostic);
    assert(normalized.size()==1 && !normalized[0].contains("code") && normalized[0]["column"]==19);
    auto strict=diagnostic;
    auto& mapped=strict["diagnostics"][0];
    mapped["stage"]="strict";mapped["code"]="CXN1003";
    mapped["message"]="possibly uninitialized scalar read: value";
    mapped["location"]["line"]=5;mapped["location"]["column"]=12;
    mapped["location"]["system"]=nullptr;mapped["range"]=nullptr;
    strict["rangeQueries"]=0;strict["locationQueries"]=0;
    assert(diag(strict)==strict);
    auto strict_rows=native_production_diagnostics(strict);
    assert(strict_rows[0]["code"]=="CXN1003" && strict_rows[0]["line"]==5 &&
           strict_rows[0]["column"]==12 && !strict_rows[0].contains("range") &&
           !strict_rows[0].contains("system"));
    mapped["location"]["system"]="unknown";assert(!diag(strict));
    mapped["location"].erase("system");assert(!diag(strict));
    auto system=diagnostic;
    auto& sys=system["diagnostics"][0];
    sys["location"]["system"]=true;sys["range"]["start"]["system"]=true;sys["range"]["end"]["system"]=true;
    assert(diag(system)==system);
    auto missing=diagnostic;missing["diagnostics"][0]["location"]=nullptr;missing["diagnostics"][0]["range"]=nullptr;
    assert(diag(missing));assert(!native_production_diagnostics(missing)[0].contains("source"));
    auto diag_bad=[&](const char* path,auto value){auto copy=diagnostic;copy[Json::json_pointer(path)]=value;assert(!diag(copy));};
    diag_bad("/schema","old");diag_bad("/accepted",true);diag_bad("/complete",false);diag_bad("/diagnosticCount",2);
    diag_bad("/rangeQueries",2);diag_bad("/diagnostics/0/location/column",0);
    diag_bad("/diagnostics/0/range/end/column",18);diag_bad("/diagnostics/0/range/endInclusive",false);
    diag_bad("/diagnostics/0/range/end/file","other.cpp");diag_bad("/diagnostics/0/severity","warning");
    auto success=diagnostic;success["accepted"]=true;success["diagnosticCount"]=0;success["diagnostics"]=Json::array();
    assert(native_diagnostic_facts(success.dump(),"/src","/src/main.cpp",true));
    assert(!native_diagnostic_facts(success.dump(),"/src","/src/main.cpp",false));
    auto limited=diagnostic;limited["complete"]=false;limited["omittedDiagnostics"]=1;assert(diag(limited));
    assert(!native_diagnostic_facts(limited.dump(),"/src","/src/main.cpp",true));
}
