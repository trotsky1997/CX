// SPDX-License-Identifier: Apache-2.0
#include "editor_cxc_facts.hpp"
#include "editor_tsp_snapshot_query.hpp"
#include <cassert>
using namespace cx;using namespace cx::editor;
int main(){
 const Path file="/tmp/function.cpp";const auto uri=document_file_uri(file);const string text="int function();";
 Session s;s.root=file.parent_path();s.snapshot=7;s.native_tsp=true;s.documents={{uri,{{"version",1},{"text",text}}}};
 Json report={{"format","cxc.editor-facts.v1"},{"unit",u8(file)},{"columnUnit","byte"},
   {"types",Json::array({{{"id",1},{"spelling","function returning int"},{"kind",10},{"typeKindName","function"},{"cv",0},{"refQualifier",0},{"variadic",false}}})},
   {"observations",Json::array({{{"file",u8(file)},{"line",1},{"column",5},{"kind","declaration"},{"declared",1}}})}};
 const Json range={{"start",{{"line",0},{"character",4}}},{"end",{{"line",0},{"character",4}}}};
 const Json params={{"snapshot",7},{"textDocument",{{"uri",uri},{"version",1}}},{"range",range}};
 auto query=[&](const Json& attributes){report["types"][0]["typeAttributes"]=attributes;s.provider_facts=normalize_facts(cxc_type_facts(report,s.documents,7,s.root));
  const auto r=native_snapshot_query(s,params);assert(r.at("status")=="ok");return r.at("declaredType");};
 auto got=query(Json{{"functionCv",3},{"unprototyped",false},{"variadic",false},{"noexceptKind","nonthrowing"}});
 assert(got.at("cv")==0&&got.at("refQualifier")==0&&got.at("typeAttributes")==Json({{"functionCv",3},{"unprototyped",false},{"variadic",false},{"noexceptKind","nonthrowing"}}));
 got=query(Json{{"functionCv",0},{"unprototyped",true}});assert(got.at("typeAttributes").at("functionCv")==0&&got.at("typeAttributes").at("unprototyped")==true);
 got=query(Json{{"functionCv",1.5},{"unprototyped",1},{"variadic",true}});assert(!got.contains("typeAttributes")&&got.at("variadic")==false);
 assert(!query(Json{{"functionCv",-1}}).contains("typeAttributes"));
 assert(!query(Json{{"functionCv",256}}).contains("typeAttributes"));
 report["types"][0].erase("variadic");got=query(Json{{"variadic",true}});assert(got.at("typeAttributes").at("variadic")==true&&!got.contains("variadic"));
 assert(!query(Json::object()).contains("typeAttributes"));
}
