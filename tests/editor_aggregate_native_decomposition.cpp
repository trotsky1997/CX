// SPDX-License-Identifier: Apache-2.0
#include "editor_native_type_decomposition.hpp"
#include <cassert>
using namespace cx;using namespace cx::editor;
static void fault(const Session& s,Json p,int code){bool caught=false;try{(void)native_type_decomposition(s,p);}catch(const RpcFault& e){caught=e.code==code;}assert(caught);}
int main(){
 Session s;s.root="/tmp/aggregate-decomposition";s.snapshot=7;
 const string file="/tmp/aggregate-decomposition/main.cpp",uri=document_file_uri(path(file)),text="int item;";
 s.documents={{uri,{{"version",1},{"text",text}}}};
 auto report=[&](const char* spelling){return Json{{"format","cxc.editor-facts.v1"},{"unit",file},{"types",Json::array({
    {{"id",1},{"typeKindName","fundamental"},{"spelling",spelling},{"cv",1}},
    {{"id",2},{"typeKindName","array"},{"element",1},{"typeAttributes",{{"arrayBoundKind","known"},{"arrayBound",2}}}},
    {{"id",3},{"typeKindName","pointer"},{"element",2},{"cv",2}}})}};};
 auto unit=[&](const char* spelling){return Json{{"status","collected"},{"source",file},{"sourceText",text},{"report",report(spelling)}};};
 const auto a=unit("int"),b=unit("double");
 auto install=[&](const Json& x,const Json& y){s.analyzer_materials=Json::array({{{"snapshot",7},{"directory",u8(s.root)},{"documents",s.documents},{"report",{{"format","cx-compile-facts/1"},{"units",Json::array({x,y})}}}}});};
 const Json p={{"snapshot",7},{"compilerMaterial",0},{"compileUnit",0},{"typeId",3}};
 install(a,b);auto out=native_type_decomposition(s,p);
 assert(out.at("status")=="available"&&out.at("compileUnit")==0&&out.at("reportUnit")==file&&out.at("primaryUri")==uri);
 assert(out.at("identityPath")==Json::array({3,2,1})&&out.at("topLevelCv")==2&&out.at("arrayDimensions").at(0).at("bound")==2);
 assert(out.at("underlyingRecord").at("spelling")=="int");
 auto q=p;q["compileUnit"]=1;out=native_type_decomposition(s,q);assert(out.at("compileUnit")==1&&out.at("underlyingRecord").at("spelling")=="double");
 auto nested=a;nested["semantic"]={{"status","collected"},{"sourceText",text},{"report",b.at("report")}};
 install(nested,b);assert(native_type_decomposition(s,p).at("underlyingRecord").at("spelling")=="double");
 nested["semantic"]["sourceText"]="stale";install(nested,b);fault(s,p,-32802);
 auto stale=a;stale["sourceText"]="stale";install(stale,b);fault(s,p,-32802);
 auto conflict=a;conflict["inputMaterials"]=Json::array({{{"path",file},{"state","file"},{"text","stale"}}});install(conflict,b);fault(s,p,-32802);
 install(a,b);q["compileUnit"]=1.0;fault(s,q,-32602);q=p;q.erase("compilerMaterial");fault(s,q,-32602);
 s.documents[uri]["version"]=2;fault(s,p,-32802);
}
