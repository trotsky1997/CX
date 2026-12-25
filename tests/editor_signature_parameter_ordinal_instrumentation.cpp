// SPDX-License-Identifier: Apache-2.0
#include "editor_cxc_facts.hpp"
#include "editor_signature_from_facts.hpp"
#include <fstream>
#include <iostream>
#include <sstream>
#include <stdexcept>
using namespace cx;using namespace cx::editor;
int main(int argc,char** argv){
 if(argc!=3)throw std::runtime_error("expected source and actual CXC report");
 const Path source=path(argv[1]);const auto uri=document_file_uri(source);
 std::ifstream file(source,std::ios::binary);std::ostringstream buffer;buffer<<file.rdbuf();const string text=buffer.str();
 std::ifstream input(argv[2]);Json report;input>>report;
 const auto at=text.rfind("transform");
 const Json documents={{uri,{{"version",3},{"text",text}}}};
 auto doc=normalize_facts(cxc_type_facts(report,documents,8,source.parent_path()))["documents"][uri];
 Json observation, row;
 for(const auto& observed:report.at("observations"))
   if(observed.contains("callContext")){observation=observed;break;}
 if(observation.is_null())throw std::runtime_error("actual native call context absent");
 for(const auto& type:doc.at("types"))
   if(type.contains("cx") && type.at("cx").contains("callContext")){
     const auto& range=type.at("range");
     if(position_offset(text,range.at("start"))==at){row=type;break;}
   }
 if(row.is_null())throw std::runtime_error("actual selected call row absent");
 const auto call=row.at("cx").at("callContext");
 const auto params=call.at("parameters");
 if(params.size()!=2 || params[0]["position"]!=0 || params[1]["position"]!=1)
   throw std::runtime_error("actual native explicit parameter positions absent");
 auto spell=[](const Json& type){return type.value("cppSpelling",type.at("spelling").get<string>());};
 auto label=[&](const Json& param){
   auto result=spell(param.at("type"));
   if(param.contains("name")&&!param.at("name").get<string>().empty())result+=" "+param.at("name").get<string>();
   return result;
 };
 const string left=label(params[0]),right=label(params[1]),expected=spell(call.at("returnType"))+" transform("+left+", "+right+")";
 if(left==right)throw std::runtime_error("native parameters not distinguishable");
 const auto actual=signature_from_facts(doc,text,at,"transform",1);
 bool found=false;
 for(const auto& signature:actual.at("signatures"))if(signature.at("label")==expected&&
    signature.at("documentation")=="CXC selected direct call")found=true;
 if(!found)throw std::runtime_error("actual full native context not projected");
 // Explicit test-local controls, not rewritten native CXC output.
 row.erase("declared");row.erase("computed");
 Json isolated={{"types",Json::array({row})}};
 auto& parameters=isolated["types"][0]["cx"]["callContext"]["parameters"];
 for(const string state:{"actual_order","reordered","duplicate","gap","mixed","legacy","rebound"}){
    parameters=params;
    if(state=="reordered")std::swap(parameters[0],parameters[1]);
    if(state=="duplicate")parameters[1]["position"]=0;
    if(state=="gap")parameters[1]["position"]=2;
    if(state=="mixed")parameters[1].erase("position");
    if(state=="legacy")for(auto& parameter:parameters)parameter.erase("position");
    const auto result=signature_from_facts(isolated,text,at,"transform",1);
    const bool valid=state=="actual_order"||state=="reordered"||state=="legacy"||state=="rebound";
    if(valid? (result.is_null() || result.at("signatures").at(0).at("label")!=expected ||
       result.at("activeParameter")!=1 || result.at("signatures").at(0).at("parameters").at(1).at("label")!=right):!result.is_null())
       throw std::runtime_error("explicit parameter ordinal projection mismatch");
    std::cout<<Json{{"state",state},{"nativeObservation",observation},{"parameters",parameters},{"result",result}}.dump()<<'\n';
 }
 // Verify that malformed raw positional rows do not become a truncated
 // complete arity when they cross the actual CXC adapter.
 auto invalid_report=report;
 for(auto& observed:invalid_report["observations"])
   if(observed.contains("callContext"))observed["callContext"]["parameters"].at(1)["position"]=1.0;
 auto invalid_doc=normalize_facts(cxc_type_facts(invalid_report,documents,8,source.parent_path()))["documents"][uri];
 bool saw_incomplete=false;
 for(const auto& entry:invalid_doc["types"])
   if(entry.contains("cx")&&entry.at("cx").contains("callContext")&&
       entry.at("cx").at("callContext").at("arityKnown")==false)saw_incomplete=true;
 if(!saw_incomplete)throw std::runtime_error("adapter falsely marked truncated arity known");
 std::cout<<Json{{"state","malformed_raw_position"},{"incompleteObservedArity",saw_incomplete}}.dump()<<'\n';
}
