// SPDX-License-Identifier: Apache-2.0
#include "editor_cxc_facts.hpp"
#include "editor_tsp_snapshot_query.hpp"
#include <cassert>
using namespace cx;using namespace cx::editor;
int main(){
 const Path file="/tmp/scalar.cpp";const auto uri=document_file_uri(file);const string text="int scalar;";
 Session s;s.root=file.parent_path();s.snapshot=7;s.native_tsp=true;s.documents={{uri,{{"version",1},{"text",text}}}};
 Json report={{"format","cxc.editor-facts.v1"},{"unit",u8(file)},{"columnUnit","byte"},
   {"types",Json::array({{{"id",1},{"spelling","int"},{"kind",0},{"typeKindName","fundamental"}}})},
   {"observations",Json::array({{{"file",u8(file)},{"line",1},{"column",5},{"kind","declaration"},{"declared",1}}})}};
 const Json range={{"start",{{"line",0},{"character",4}}},{"end",{{"line",0},{"character",4}}}};
 const Json params={{"snapshot",7},{"textDocument",{{"uri",uri},{"version",1}}},{"range",range}};
 auto query=[&](const Json& attributes){report["types"][0]["typeAttributes"]=attributes;s.provider_facts=normalize_facts(cxc_type_facts(report,s.documents,7,s.root));
  const auto r=native_snapshot_query(s,params);assert(r.at("status")=="ok");return r.at("declaredType");};
 auto got=query(Json{{"fundamentalKind",0},{"target",0}});
 assert(got.at("typeAttributes")==Json({{"fundamentalKind",0},{"target",0}}));
 got=query(Json{{"fundamentalKind",2}});assert(got.at("typeAttributes")==Json({{"fundamentalKind",2}}));
 got=query(Json{{"target",3},{"fundamentalKind",-1}});assert(got.at("typeAttributes")==Json({{"target",3}}));
 for(const auto& bad:{Json{{"fundamentalKind",256}},Json{{"fundamentalKind",2.5}},Json{{"target",16}},Json{{"target",false}},Json{{"target","0"}}})
  assert(!query(bad).contains("typeAttributes"));
 report["types"][0]["typeKindName"]="pointer";assert(!query(Json{{"fundamentalKind",2},{"target",0}}).contains("typeAttributes"));
}
