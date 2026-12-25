// SPDX-License-Identifier: Apache-2.0
#include "editor_native_type_uses.hpp"
#include <cassert>
using namespace cx;using namespace cx::editor;
int main(){
 Session s;s.snapshot=7;s.documents={{"file:///main.cpp",{{"version",1},{"text","int x;"}}}};
 Json rows=Json::array({
    {{"sourceTypeId",1},{"targetTypeId",2},{"shapeEquality","different"}},
    {{"sourceTypeId",1},{"targetTypeId",1},{"shapeEquality","unknown"}},
    {{"sourceTypeId",1},{"targetTypeId",0}},{{"sourceTypeId",1},{"targetTypeId",99}},
    {{"sourceTypeId",1.0},{"targetTypeId",2}},{{"sourceTypeId","1"},{"targetTypeId",2}}
 });
 Json report={{"format","cxc.editor-facts.v1"},{"unit","main.cpp"},
  {"types",Json::array({{{"id",0}},{{"id",1}},{{"id",2}},{{"id","1"}}})},
  {"typeShapeQueries",{{"requested","cpu"},{"device","cpu"},{"status","computed"},{"rows",rows}}}};
 s.analyzer_materials=Json::array({{{"snapshot",7},{"documents",s.documents},{"report",report}}});
 Json q={{"typeId",1},{"snapshot",7}};
 auto plain=native_type_uses(s,q);assert(plain.at("total")==0&&!plain.contains("shapeQueryCoverage"));
 q["includeShapeQueries"]=true;
 auto answer=native_type_uses(s,q);assert(answer.at("total")==3&&answer.at("matches").size()==3);
 const auto& matches=answer.at("matches");assert(matches[0].at("table")=="typeShapeQueries.rows"&&matches[0].at("field")=="sourceTypeId"&&matches[0].at("record")==rows[0]);
 assert(matches[1].at("field")=="sourceTypeId"&&matches[2].at("field")=="targetTypeId"&&matches[2].at("record")==rows[1]);
 assert(answer.at("shapeQueryCoverage").at("status")=="computed"&&!answer.at("shapeQueryCoverage").at("compatibilityInferred").get<bool>());
 q["maxResults"]=0;answer=native_type_uses(s,q);assert(answer.at("total")==3&&answer.at("matches").empty()&&answer.at("truncated")==true);q.erase("maxResults");
 q["typeId"]="1";assert(native_type_uses(s,q).at("total")==0);q["typeId"]=1;
 s.analyzer_materials[0]["report"]["typeShapeQueries"]["status"]="unavailable";answer=native_type_uses(s,q);assert(answer.at("total")==0&&answer.at("shapeQueryCoverage").at("status")=="unavailable");
 s.analyzer_materials[0]["report"]["typeShapeQueries"]["rows"]=Json::array();answer=native_type_uses(s,q);assert(answer.at("shapeQueryCoverage").at("rowsPresent")==true&&answer.at("shapeQueryCoverage").at("rowsAvailable")==true);
 s.analyzer_materials[0]["report"].erase("typeShapeQueries");answer=native_type_uses(s,q);assert(answer.at("shapeQueryCoverage").at("present")==false);
 q["includeShapeQueries"]=1;bool invalid=false;try{(void)native_type_uses(s,q);}catch(const RpcFault& e){invalid=e.code==-32602;}assert(invalid);
}
