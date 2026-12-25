// SPDX-License-Identifier: Apache-2.0
#include "editor_native_type_uses.hpp"
#include <cassert>
using namespace cx;using namespace cx::editor;
int main(){
 Session s;s.snapshot=7;s.documents={{"file:///main.cpp",{{"version",1},{"text","int x;"}}}};
 Json row={{"file","main.cpp"},{"line",1},{"column",5},{"extent","point"},{"computed",2},
           {"conversion",{{"kind","explicit-example"},{"destination",1}}}};
 Json rows=Json::array({row,{{"computed",1}},{{"conversion",{{"kind","explicit-example"},{"destination",2}}}}});
 for(const Json invalid:{Json(0),Json(-1),Json(1.0),Json("1"),Json(nullptr),Json(99)}){
   auto bad=row;bad["conversion"]["destination"]=invalid;bad.erase("computed");rows.push_back(bad);
 }
 auto bad=row;bad.erase("computed");bad["conversion"].erase("kind");rows.push_back(bad);
 bad["conversion"]["kind"]="";rows.push_back(bad);bad["conversion"]=1;rows.push_back(bad);
 Json report={{"format","cxc.editor-facts.v1"},{"unit","main.cpp"},
  {"types",Json::array({{{"id",0}},{{"id",1}},{{"id",2}},{{"id","1"}}})},{"observations",rows}};
 s.analyzer_materials=Json::array({{{"snapshot",7},{"documents",s.documents},{"report",report}}});
 Json q={{"typeId",1},{"snapshot",7}};auto plain=native_type_uses(s,q);
 assert(plain.at("total")==1&&plain.at("matches")[0].at("field")=="computed");
 q["includeConversionDestinations"]=false;assert(native_type_uses(s,q)==plain);
 q["includeConversionDestinations"]=true;auto result=native_type_uses(s,q);
 assert(result.at("total")==2&&result["matches"][0]==plain["matches"][0]);
 assert(result["matches"][1]==Json({{"table","observations"},{"rowIndex",0},{"record",row},{"field","conversion.destination"},{"typeId",1}}));
 q["maxResults"]=0;result=native_type_uses(s,q);assert(result["total"]==2&&result["matches"].empty()&&result["truncated"]==true);
 q.erase("maxResults");q["typeId"]=0;assert(native_type_uses(s,q)["total"]==0);
 q["typeId"]="1";assert(native_type_uses(s,q)["total"]==0);
 q["typeId"]=2;result=native_type_uses(s,q);assert(result["matches"].back()["field"]=="conversion.destination"&&result["matches"].back()["rowIndex"]==2);
 q["includeConversionDestinations"]=1;bool invalid=false;try{(void)native_type_uses(s,q);}catch(const RpcFault& e){invalid=e.code==-32602;}assert(invalid);
}
