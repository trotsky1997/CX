// SPDX-License-Identifier: Apache-2.0
#include "editor_cxc_facts.hpp"
#include "editor_type_occurrences.hpp"
#include <cassert>
using namespace cx;using namespace cx::editor;
int main(){
 const Path file="/tmp/expected.cpp";const auto uri=document_file_uri(file);const string text="long v = x;";
 Session s;s.root=file.parent_path();s.snapshot=7;s.documents={{uri,{{"version",1},{"text",text}}}};
 Json report={{"format","cxc.editor-facts.v1"},{"unit",u8(file)},{"columnUnit","byte"},
  {"types",Json::array({{{"id",1},{"spelling","int"}},{{"id",2},{"spelling","long"}}})},
  {"observations",Json::array({{{"file",u8(file)},{"line",1},{"column",10},{"kind","expression"},{"computed",1},{"expected",2},{"expectedContext","initializer"}}})}};
 auto install=[&](const Json& raw){s.facts=normalize_facts(cxc_type_facts(raw,s.documents,7,s.root));};
 Json params={{"snapshot",7},{"reportUnit",u8(file)},{"reportTypeId",2},{"role","expected"}};
 auto occurrence=[&](){auto r=native_type_occurrences(s,params);assert(r.at("total")==1);return r.at("occurrences").at(0);};
 for(const char* kind:{"initializer","call-argument","return-value","conversion"}){
   auto control=report;control["observations"][0]["expectedContext"]=kind;install(control);
   assert(occurrence().at("expectedContext")==kind);
 }
 for(const auto& bad:{Json("invented"),Json(4),Json(nullptr)}){
   auto control=report;control["observations"][0]["expectedContext"]=bad;install(control);
   assert(!occurrence().contains("expectedContext"));
 }
 auto control=report;control["observations"][0].erase("expectedContext");install(control);assert(!occurrence().contains("expectedContext"));
 install(report);s.facts["documents"][uri]["types"][0]["cx"]["expectedContext"]="return-value";assert(!occurrence().contains("expectedContext"));
 install(report);params["reportTypeId"]=1;params["role"]="computed";assert(!occurrence().contains("expectedContext"));
 install(report);params["reportTypeId"]=2;params["role"]="expected";s.documents[uri]["text"]="changed";assert(native_type_occurrences(s,params).at("total")==0);
}
