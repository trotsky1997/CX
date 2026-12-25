// SPDX-License-Identifier: Apache-2.0
#include "editor_tsp_snapshot_query.hpp"
#include "editor_cxtsp.hpp"
#include <cassert>
using namespace cx;using namespace cx::editor;
int main(){
 const string uri="file:///project/main.cpp";
 const Json range={{"start",{{"line",0},{"character",0}}},{"end",{{"line",0},{"character",1}}}};
 auto type=[](int id,const char* spelling){
    return Json{{"kind","cx.native-type/1"},{"provider","cxc"},{"origin","cxc.editor-facts.v1"},
      {"spelling",spelling},{"reportTypeId",id},{"reportUnit","source.cpp"}};
 };
 const auto a=type(1,"int"),b=type(2,"int"),c=type(3,"double");
 const Json params={{"textDocument",{{"uri",uri},{"version",3}}},{"snapshot",9},{"range",range}};
 Session s;s.snapshot=9;s.documents[uri]={{"text","x"},{"version",3},{"languageId","cpp"}};
 Json doc={{"version",3},{"sourceText","x"},{"types",Json::array({{{"range",range},{"declared",a},{"computed",c}},
                                {{"range",range},{"declared",b}},{{"range",range},{"declared",a}}})}};
 s.provider_facts={{"format","cx-editor-facts/1"},{"snapshot",9},{"documents",{{uri,doc}}}};
 s.facts=s.provider_facts;
 for(bool native:{false,true}){
    s.native_tsp=native;
    auto result=native?cxtsp_snapshot_query(s,params):native_snapshot_query(s,params);
    assert(result.at("status")=="typeAmbiguous" && result.at("ambiguousTypes")==Json::array({"declaredType"}));
    assert(result.at("declaredType").is_null() && result.at("computedType")==c && result.at("expectedType").is_null());
 }
 doc["types"]=Json::array({{{"range",range},{"declared",a}},{{"range",range},{"declared",a}}});
 s.provider_facts["documents"][uri]=doc;s.facts=s.provider_facts;
 assert(cxtsp_snapshot_query(s,params).at("status")=="ok");
 assert(cxtsp_snapshot_query(s,params).at("declaredType")==a);

 // Full producer-shaped leaf descriptors: agreement is not graph identity.
 auto leaf=[](int id,int kind,int cv=0,int target=0){
   return Json{{"kind","cx.native-type/1"},{"provider","cxc"},{"origin","cxc.editor-facts.v1"},
      {"spelling","int"},{"cppSpelling","int"},{"typeKind",0},{"typeKindName","fundamental"},
      {"reportTypeId",id},{"reportUnit","source.cpp"},{"cv",cv},{"refQualifier",0},
      {"element",0},{"elementSpelling",nullptr},{"parameters",Json::array()},{"parameterSpellings",Json::array()},
      {"variadic",false},{"typeAttributes",{{"fundamentalKind",kind},{"target",target}}}};
 };
 auto first=leaf(1,2), second=leaf(2,2);
 auto bind=[&](const Json& types){
   doc["types"]=Json::array();
   for(const auto& item:types)doc["types"].push_back({{"range",range},{"declared",item}});
   s.provider_facts["documents"][uri]=doc;s.facts=s.provider_facts;
 };
 bind(Json::array({first,second}));
 auto agree=cxtsp_snapshot_query(s,params);
 assert(agree.at("status")=="ok");
 const auto descriptor=agree.at("declaredType");
 assert(descriptor.at("identityScope")=="fundamental-descriptor-agreement"&&!descriptor.contains("reportTypeId")&&!descriptor.contains("reportUnit"));
 assert(descriptor.at("reportIdentities")==Json::array({{{"reportUnit","source.cpp"},{"reportTypeId",1}},{{"reportUnit","source.cpp"},{"reportTypeId",2}}}));
 bind(Json::array({second,first,second}));
 assert(cxtsp_snapshot_query(s,params).at("declaredType")==descriptor);
 for(auto changed:{leaf(2,3),leaf(2,2,1),leaf(2,2,0,1)}){
   bind(Json::array({first,changed}));
   assert(cxtsp_snapshot_query(s,params).at("status")=="typeAmbiguous");
 }
 auto incomplete=second;incomplete.erase("cppSpelling");
 auto foreign=second;foreign["reportUnit"]="another.cpp";
 auto pointer=second;pointer["typeKind"]=5;pointer["typeKindName"]="pointer";
 for(const auto& changed:{incomplete,foreign,pointer}){
   bind(Json::array({first,changed}));
   assert(cxtsp_snapshot_query(s,params).at("status")=="typeAmbiguous");
 }
 bind(Json::array({first,second,leaf(3,3)}));
 assert(cxtsp_snapshot_query(s,params).at("status")=="typeAmbiguous");
 bind(Json::array({a,a}));
 doc["types"].push_back({{"range",range},{"declared",b}});
 doc["sourceText"]="old";s.provider_facts["documents"][uri]=doc;s.facts=s.provider_facts;
 assert(cxtsp_snapshot_query(s,params).at("status")=="staleSnapshot");
}
