// SPDX-License-Identifier: Apache-2.0
#include "editor_cxc_facts.hpp"
#include "editor_tsp_snapshot_query.hpp"
#include <cassert>
using namespace cx;using namespace cx::editor;
int main(){
 const Path file="/tmp/vector.cpp";const auto uri=document_file_uri(file);const string text="int vector;";
 Session s;s.root=file.parent_path();s.snapshot=7;s.native_tsp=true;s.documents={{uri,{{"version",1},{"text",text}}}};
 Json report={{"format","cxc.editor-facts.v1"},{"unit",u8(file)},{"columnUnit","byte"},
   {"types",Json::array({{{"id",1},{"spelling","vector of int"},{"kind",16},{"typeKindName","vector"}}})},
   {"observations",Json::array({{{"file",u8(file)},{"line",1},{"column",5},{"kind","declaration"},{"declared",1}}})}};
 const Json range={{"start",{{"line",0},{"character",4}}},{"end",{{"line",0},{"character",4}}}};
 const Json params={{"snapshot",7},{"textDocument",{{"uri",uri},{"version",1}}},{"range",range}};
 auto query=[&](const Json& attributes){report["types"][0]["typeAttributes"]=attributes;s.provider_facts=normalize_facts(cxc_type_facts(report,s.documents,7,s.root));
  const auto r=native_snapshot_query(s,params);assert(r.at("status")=="ok");return r.at("declaredType");};
 auto got=query(Json{{"vectorBoundKind","known"},{"vectorBound",4},{"extendedVector",false}});
 assert(got.at("typeAttributes")==Json({{"vectorBoundKind","known"},{"vectorBound",4},{"extendedVector",false}}));
 for(const char* state:{"unknown","dependent"}){
 auto attr=query(Json{{"vectorBoundKind",state},{"extendedVector",true}}).at("typeAttributes");
 assert(attr.at("vectorBoundKind")==state&&!attr.contains("vectorBound")&&attr.at("extendedVector")==true);
 }
 for(const auto& bad:{Json{{"vectorBoundKind","known"}},Json{{"vectorBoundKind","known"},{"vectorBound",0}},Json{{"vectorBoundKind","known"},{"vectorBound",-3}},Json{{"vectorBoundKind","known"},{"vectorBound",1.5}},Json{{"vectorBoundKind","unknown"},{"vectorBound",9}},Json{{"vectorBound",9}},Json{{"extendedVector",1}}})
  assert(!query(bad).contains("typeAttributes"));
 got=query(Json{{"vectorBoundKind","unknown"},{"vectorBound",7},{"extendedVector",false}});
 assert(got.at("typeAttributes")==Json({{"extendedVector",false}}));
 report["types"][0]["typeKindName"]="fundamental";assert(!query(Json{{"vectorBoundKind","known"},{"vectorBound",3}}).contains("typeAttributes"));
}
