// SPDX-License-Identifier: Apache-2.0
#include "editor_cxtsp.hpp"
#include <cassert>
using namespace cx;using namespace cx::editor;
int main(){
 const string original="file:///project/main.cpp2", generated="file:///project/main.cpp";
 const string a="item: int = 1;", b="int item=1;";
 auto range=[](int begin,int end){return Json{{"start",{{"line",0},{"character",begin}}},{"end",{{"line",0},{"character",end}}}};};
 const auto target=range(0,4),physical=range(4,8);
 auto type=[](const char* name,int id){return Json{{"kind","cx.native-type/1"},{"provider","cxc"},{"origin","cxc.editor-facts.v1"},
    {"spelling",name},{"reportUnit","main.cpp"},{"reportTypeId",id}};};
 const auto one=type("int",1),two=type("long int",2);
 const auto row=[&](const Json& declared){return Json{{"range",physical},{"declared",declared},{"computed",one},{"expected",one},
     {"cx",{{"rangeMeaning","compiler-identifier-byte-range"}}}};};
 Session s;s.native_tsp=true;s.snapshot=9;
 s.documents[original]={{"text",a},{"version",3},{"languageId","cpp2"}};
 s.documents[generated]={{"text",b},{"version",4},{"languageId","cpp"}};
 s.provider_facts=normalize_facts(Json{{"format","cx-editor-facts/1"},{"provider","cxc"},{"snapshot",9},
    {"documents",{{original,{{"version",3},{"sourceText",a},{"language","cpp2"},{"types",Json::array()}}},
        {generated,{{"version",4},{"sourceText",b},{"language","cpp"},{"types",Json::array({row(one),row(two),row(one)})}}}}},
    {"sourceMaps",Json::array({{{"generatedUri",generated},{"generatedRange",physical},{"originalUri",original},{"originalRange",target}}})}});
 s.facts=s.provider_facts;
 const Json request={{"textDocument",{{"uri",original},{"version",3}}},{"range",target},{"snapshot",9}};
 const auto result=cxtsp_snapshot_query(s,request);
 assert(result.at("status")=="typeAmbiguous"&&result.at("ambiguousTypes")==Json::array({"declaredType"})&&result.at("declaredType").is_null());
 assert(result.at("computedType").at("spelling")=="int"&&result.at("computedType").at("sourceMapping").at("originalRange")==target);
 assert(result.at("expectedType").at("spelling")=="int");
 bool threw=false;try{(void)cxtsp_mapped_type(s,Json{{"snapshot",9},{"arg",{{"uri",original},{"range",target}}}},"declared");}
 catch(const RpcFault& fault){threw=fault.code==-32802;}assert(threw);
 s.provider_facts["documents"][generated]["types"]=Json::array({row(one),row(one)});s.facts=s.provider_facts;
 assert(cxtsp_snapshot_query(s,request).at("status")=="ok");
 s.documents[generated]["version"]=5;
 assert(cxtsp_snapshot_query(s,request).at("status")=="typeAbsent");
}
