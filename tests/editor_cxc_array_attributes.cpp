// SPDX-License-Identifier: Apache-2.0
#include "editor_cxc_facts.hpp"
#include "editor_tsp_snapshot_query.hpp"
#include <cassert>
using namespace cx;using namespace cx::editor;
int main(){
 const Path file="/tmp/array.cpp";const auto uri=document_file_uri(file);const string text="int array[3];";
 Session s;s.root=file.parent_path();s.snapshot=7;s.native_tsp=true;s.documents={{uri,{{"version",1},{"text",text}}}};
 Json report={{"format","cxc.editor-facts.v1"},{"unit",u8(file)},{"columnUnit","byte"},
   {"types",Json::array({{{"id",1},{"spelling","int[3]"},{"kind",9},{"typeKindName","array"}}})},
   {"observations",Json::array({{{"file",u8(file)},{"line",1},{"column",5},{"kind","declaration"},{"declared",1}}})}};
 const Json range={{"start",{{"line",0},{"character",4}}},{"end",{{"line",0},{"character",4}}}};
 const Json params={{"snapshot",7},{"textDocument",{{"uri",uri},{"version",1}}},{"range",range}};
 auto query=[&](const Json& attributes){report["types"][0]["typeAttributes"]=attributes;s.provider_facts=normalize_facts(cxc_type_facts(report,s.documents,7,s.root));
  const auto r=native_snapshot_query(s,params);assert(r.at("status")=="ok");return r.at("declaredType");};
 for(auto [kind,bound]:{std::pair{"known",3},std::pair{"zero",0}}){
 auto got=query(Json{{"arrayBoundKind",kind},{"arrayBound",bound},{"variablyModified",false},{"runtimeSized",false}});
 assert(got.at("typeAttributes").at("arrayBoundKind")==kind&&got.at("typeAttributes").at("arrayBound")==bound);
 }
 for(const char* state:{"unknown","dependent","runtime","star"}){
 auto a=query(Json{{"arrayBoundKind",state}}).at("typeAttributes");assert(a.at("arrayBoundKind")==state&&!a.contains("arrayBound"));
 }
 for(const auto& bad: {Json{{"arrayBoundKind","known"}},Json{{"arrayBoundKind","known"},{"arrayBound",0}},Json{{"arrayBoundKind","zero"},{"arrayBound",2}},Json{{"arrayBoundKind","unknown"},{"arrayBound",0}},Json{{"arrayBoundKind","known"},{"arrayBound",1.5}},Json{{"arrayBoundKind","known"},{"arrayBound",-3}}})
  assert(!query(bad).contains("typeAttributes"));
 auto got=query(Json{{"arrayBoundKind","unknown"},{"runtimeSized",true},{"variablyModified",false}});
 assert(got.at("typeAttributes").at("runtimeSized")==true&&got.at("typeAttributes").at("variablyModified")==false);
 assert(!query(Json{{"runtimeSized",1}}).contains("typeAttributes"));
}
