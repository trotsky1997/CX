// SPDX-License-Identifier: Apache-2.0
#include "editor_native_type_graph.hpp"
#include "editor_native_type_uses.hpp"
#include "editor_native_callable_signature.hpp"
#include "editor_native_type_decomposition.hpp"
#include <cassert>
using namespace cx;using namespace cx::editor;
static void fault(const Session& s,Json p,int code){bool caught=false;try{(void)native_type_graph(s,p);}catch(const RpcFault& e){caught=e.code==code;}assert(caught);}
int main(){
 Session s;s.root="/tmp/aggregate-graph";s.snapshot=7;
 const string file="/tmp/aggregate-graph/main.cpp",uri=document_file_uri(path(file)),text="int item;";
 s.documents={{uri,{{"version",1},{"text",text}}}};
 auto native=[&](const char* type){return Json{{"format","cxc.editor-facts.v1"},{"unit",file},{"types",Json::array({{{"id",1},{"spelling",type}},{{"id",2},{"typeKindName","function"},{"element",1},{"parameters",Json::array({1})}}})},{"observations",Json::array({{{"declared",1},{"context",type}}})}};};
 auto first=Json{{"status","collected"},{"source",file},{"sourceText",text},{"report",native("int")}};
 auto second=first;second["report"]=native("double");
 auto install=[&](const Json& a,const Json& b){s.analyzer_materials=Json::array({{{"snapshot",7},{"directory",u8(s.root)},{"documents",s.documents},{"report",{{"format","cx-compile-facts/1"},{"units",Json::array({a,b})}}}}});};
 const Json p={{"compilerMaterial",0},{"compileUnit",0},{"typeId",1},{"snapshot",7}};
 install(first,second);
 auto a=native_type_graph(s,p);assert(a.at("nodes").at(0).at("spelling")=="int"&&a.at("compileUnit")==0&&a.at("reportUnit")==file&&a.at("primaryUri")==uri);
 auto q=p;q["compileUnit"]=1;assert(native_type_graph(s,q).at("nodes").at(0).at("spelling")=="double");
 auto uses=native_type_uses(s,p);assert(uses.at("matches").at(2).at("record").at("context")=="int"&&uses.at("compileUnit")==0&&uses.at("reportUnit")==file&&uses.at("primaryUri")==uri);
 uses=native_type_uses(s,q);assert(uses.at("matches").at(2).at("record").at("context")=="double"&&uses.at("compileUnit")==1);
 q["maxResults"]=0;uses=native_type_uses(s,q);assert(uses.at("total")==3&&uses.at("matches").empty()&&uses.at("truncated")==true);
 auto callable=p;callable["typeId"]=2;
 auto sig=native_callable_signature(s,callable);assert(sig.at("status")=="available"&&sig.at("compileUnit")==0&&sig.at("reportUnit")==file&&sig.at("primaryUri")==uri);
 assert(sig.at("returnType").at("record").at("spelling")=="int"&&sig.at("parameters").at(0).at("record").at("spelling")=="int");
 callable["compileUnit"]=1;sig=native_callable_signature(s,callable);
 assert(sig.at("compileUnit")==1&&sig.at("returnType").at("record").at("spelling")=="double");
 assert(native_callable_signature(s,p).at("status")=="unsupported");

 fault(s,{{"compilerMaterial",0},{"typeId",1}},-32602);
 fault(s,{{"compileUnit",0},{"typeId",1}},-32602);

 for(const Json bad:{Json(-1),Json(0.0),Json(2),Json("0")}){auto x=p;x["compileUnit"]=bad;fault(s,x,-32602);}
 auto stale=first;stale["sourceText"]="old";install(stale,second);fault(s,p,-32802);
 auto conflict=first;conflict["inputMaterials"]=Json::array({{{"path",file},{"state","file"},{"text","old"}}});install(conflict,second);fault(s,p,-32802);
 auto nested=first;nested["semantic"]={{"status","collected"},{"sourceText",text},{"report",native("double")}};install(nested,second);assert(native_type_graph(s,p).at("nodes").at(0).at("spelling")=="double");
 nested["semantic"]["sourceText"]="old";install(nested,second);fault(s,p,-32802);
 nested["semantic"].erase("sourceText");install(nested,second);fault(s,p,-32802);
 auto foreign=first;foreign["report"]["unit"]="other.cpp";install(foreign,second);fault(s,p,-32602);
 install(first,second);s.documents[uri]["version"]=2;fault(s,p,-32802);
}
