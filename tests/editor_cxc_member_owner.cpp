// SPDX-License-Identifier: Apache-2.0
#include "editor_cxc_facts.hpp"
#include "editor_tsp_snapshot_query.hpp"
#include <cassert>
using namespace cx;using namespace cx::editor;
int main(){
 const Path file="/tmp/member.cpp";const auto uri=document_file_uri(file);const string text="int member;";
 Session s;s.root=file.parent_path();s.snapshot=7;s.native_tsp=true;s.documents={{uri,{{"version",1},{"text",text}}}};
 Json report={{"format","cxc.editor-facts.v1"},{"unit",u8(file)},{"columnUnit","byte"},
   {"types",Json::array({{{"id",1},{"spelling","class Owner"},{"cppSpelling","Owner"},{"kind",1},{"typeKindName","class"}},
     {{"id",2},{"spelling","member pointer to int"},{"kind",8},{"typeKindName","member-pointer"},{"element",3},{"owner",1}},
     {{"id",3},{"spelling","int"},{"kind",0},{"typeKindName","fundamental"}}})},
   {"observations",Json::array({{{"file",u8(file)},{"line",1},{"column",5},{"kind","declaration"},{"declared",2}}})}};
 const Json range={{"start",{{"line",0},{"character",4}}},{"end",{{"line",0},{"character",4}}}};
 const Json params={{"snapshot",7},{"textDocument",{{"uri",uri},{"version",1}}},{"range",range}};
 auto query=[&](const Json& raw){s.provider_facts=normalize_facts(cxc_type_facts(raw,s.documents,7,s.root));
  const auto r=native_snapshot_query(s,params);assert(r.at("status")=="ok");return r.at("declaredType");};
 auto got=query(report);assert(got.at("owner")==1&&got.at("ownerSpelling")=="Owner"&&got.at("element")==3&&got.at("elementSpelling")=="int");
 auto control=report;control["types"][0].erase("cppSpelling");assert(query(control).at("ownerSpelling")=="class Owner");
 for(const Json& id:{Json(0),Json(-1),Json(99),Json(1.0),Json("1")}){
  control=report;control["types"][1]["owner"]=id;got=query(control);
  assert(!got.contains("owner")&&!got.contains("ownerSpelling")&&got.at("element")==3);
 }
 control=report;control["types"][1].erase("owner");assert(!query(control).contains("owner"));
 control=report;control["types"][1]["typeKindName"]="pointer";assert(!query(control).contains("owner"));
 control=report;control["types"][0]["spelling"]="";assert(!query(control).contains("owner"));
}
