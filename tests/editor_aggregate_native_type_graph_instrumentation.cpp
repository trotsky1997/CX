// SPDX-License-Identifier: Apache-2.0
#include "editor_native_type_graph.hpp"
#include "editor_native_type_uses.hpp"
#include "editor_native_callable_signature.hpp"
#include "editor_cxc_facts.hpp"
#include <fstream>
#include <iostream>
#include <sstream>
#include <stdexcept>
using namespace cx;using namespace cx::editor;
static void require(bool ok,const char* why){if(!ok)throw std::runtime_error(why);}
int main(int argc,char** argv){
 require(argc==4,"actual source and two native reports required");
 const Path file=path(argv[1]);const auto uri=document_file_uri(file);
 std::ifstream source(file);std::ostringstream buf;buf<<source.rdbuf();const auto text=buf.str();
 Json raw=Json::array();for(int i=2;i<4;++i){Json d;std::ifstream in(argv[i]);in>>d;raw.push_back(d);}
 Session s;s.root=file.parent_path();s.snapshot=7;s.documents={{uri,{{"version",1},{"text",text}}}};
 auto id=[&](int i){const auto& d=raw.at(i);for(const auto& obs:d.at("observations")){
   if(obs.value("kind",string{})!="declaration"||!obs.contains("entity"))continue;
   for(const auto& entity:d.at("entities"))
    if(entity.at("id")==obs.at("entity")&&entity.value("name",string{})=="item")return obs.at("declared");
 }throw std::runtime_error("actual item declared ID missing");};
 const auto id_a=id(0),id_b=id(1);
 auto f_id=[&](int i){Json result=nullptr; for(const auto& t:raw.at(i).at("types"))if(t.value("typeKindName",string{})=="function"){require(result.is_null(),"multiple fixture functions");result=t.at("id");}return result;};
 require(!f_id(0).is_null()&&f_id(0)==f_id(1),"actual colliding function type IDs");
 const auto raw_type=[&](int i,const Json& root){for(const auto& t:raw.at(i).at("types"))if(t.at("id")==root)return t;throw std::runtime_error("actual raw type missing");};
 require(raw_type(0,id_a).at("spelling")=="int"&&raw_type(1,id_b).at("spelling")=="double","actual distinct native types");
 auto unit=[&](int i){return Json{{"status","collected"},{"source",u8(file)},{"directory",u8(s.root)},{"sourceText",text},{"report",raw.at(i)}};};
 const auto a=unit(0),b=unit(1);
 for(const string state:{"first","second","nested","stale_primary","stale_nested","contradiction","foreign","stale_binding"}){
   auto x=a,y=b;auto selected=0;auto root=id_a;int expected=0,error=0;
   s.documents[uri]["version"]=1;
   if(state=="second"){selected=1;root=id_b;expected=1;}
   if(state=="nested"){x["semantic"]={{"status","collected"},{"sourceText",text},{"report",raw.at(1)}};root=id_b;expected=1;}
   if(state=="stale_primary"){x["sourceText"]="obsolete";error=-32802;}
   if(state=="stale_nested"){x["semantic"]={{"status","collected"},{"sourceText","obsolete"},{"report",raw.at(0)}};error=-32802;}
   if(state=="contradiction"){x["inputMaterials"]=Json::array({{{"path",u8(file)},{"state","file"},{"text","obsolete"}}});error=-32802;}
   if(state=="foreign"){x["report"]["unit"]="foreign.cpp";error=-32602;}
   Json material={{"format","cx-compile-facts/1"},{"units",Json::array({x,y})}};
   const auto normalized=cxc_type_facts(material,s.documents,7,s.root);
   s.analyzer_materials=Json::array({{{"snapshot",7},{"directory",u8(s.root)},{"documents",s.documents},{"report",material}}});
   if(state=="stale_binding"){s.documents[uri]["version"]=2;error=-32802;}
   Json params={{"snapshot",7},{"compilerMaterial",0},{"compileUnit",selected},{"typeId",root}};
   try{const auto graph=native_type_graph(s,params);
     require(!error,"expected explicit graph refusal");require(graph.at("nodes").at(0)==raw_type(expected,root),"wrong report-local record");
     const auto uses=native_type_uses(s,params);
     require(uses.at("compileUnit")==selected&&uses.at("primaryUri")==uri&&uses.at("reportUnit")==u8(file),"uses ownership");
     require(uses.at("total")>0&&uses.at("matches").size()==uses.at("total"),"actual complete uses");
     bool function_record=false;
     for(const auto& match:uses.at("matches")){
       const auto table=match.at("table").get<string>();
       const auto row=match.at("rowIndex").get<std::size_t>();
       require(match.at("record")==raw.at(expected).at(table).at(row),"uses record from wrong report");
       if(table=="types"&&match.at("record").value("typeKindName",string{})=="function"){
         require(match.at("record").at("spelling")== (expected?"function of (double) returning double":"function of (int) returning int"),"native function owner type mismatch");
         function_record=true;
       }
     }
     require(function_record,"actual native function use missing");
     Json function=nullptr;
     for(const auto& type:raw.at(expected).at("types"))
       if(type.value("typeKindName",string{})=="function")function=type;
     require(function.is_object()&&function.at("element")==root&&function.at("parameters")==Json::array({root}),"actual function type table");
     auto callable_params=params;callable_params["typeId"]=function.at("id");
     const auto signature=native_callable_signature(s,callable_params);
     require(signature.at("status")=="available"&&signature.at("function")==function&&signature.at("compileUnit")==selected&&signature.at("reportUnit")==u8(file)&&signature.at("primaryUri")==uri,"selected callable identity");
     require(signature.at("returnType").at("record")==raw_type(expected,root)&&signature.at("parameters").size()==1&&signature.at("parameters").at(0).at("record")==raw_type(expected,root),"exact native callable type records");
     require(native_callable_signature(s,params).at("status")=="unsupported","noncallable type not a function signature");

     auto bounded=params;bounded["maxResults"]=1;const auto one=native_type_uses(s,bounded);
     require(one.at("total")==uses.at("total")&&one.at("matches").size()==1&&one.at("truncated")==true&&one.at("matches").at(0)==uses.at("matches").at(0),"bounded uses projection");
     std::cout<<Json{{"state",state},{"params",params},{"graph",graph},{"uses",uses},{"boundedUses",one},{"signature",signature},{"normalizedDocuments",normalized.at("documents").size()}}.dump()<<'\n';
   }catch(const RpcFault& fault){require(error==fault.code,"wrong graph refusal");bool denied=false;try{(void)native_type_uses(s,params);}catch(const RpcFault& e){denied=e.code==error;}require(denied,"uses bypassed graph binding");bool callable_denied=false;try{(void)native_callable_signature(s,params);}catch(const RpcFault& e){callable_denied=e.code==error;}require(callable_denied,"callable bypassed graph binding");std::cout<<Json{{"state",state},{"params",params},{"error",fault.code},{"message",fault.what()},{"usesRefused",true},{"callableRefused",true}}.dump()<<'\n';}
 }
}
