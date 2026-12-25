// SPDX-License-Identifier: Apache-2.0
#include "editor_native_type_decomposition.hpp"
#include "editor_native_type_alias_chain.hpp"
#include "editor_cxc_facts.hpp"
#include <fstream>
#include <iostream>
#include <sstream>
#include <stdexcept>
using namespace cx;using namespace cx::editor;
static void require(bool yes,const char* why){if(!yes)throw std::runtime_error(why);}
int main(int argc,char** argv){
 require(argc==4,"actual source and two CXC reports required");
 const Path file=path(argv[1]);const auto uri=document_file_uri(file);
 std::ifstream source(file);std::ostringstream buf;buf<<source.rdbuf();const auto text=buf.str();
 Json raw=Json::array();for(int i=2;i<4;++i){Json d;std::ifstream in(argv[i]);in>>d;raw.push_back(d);}
 auto record=[&](int i,const Json& id){for(const auto& row:raw.at(i).at("types"))if(row.at("id")==id)return row;throw std::runtime_error("raw type not found");};
 auto declared=[&](int i,const string& name){const auto& r=raw.at(i);for(const auto& obs:r.at("observations"))if(obs.value("kind",string{})=="declaration"&&obs.contains("entity"))
  for(const auto& e:r.at("entities"))if(e.at("id")==obs.at("entity")&&e.value("name",string{})==name)return obs.at("declared");throw std::runtime_error("native declaration missing");};
 const auto pointer=declared(0,"ptr"),array=declared(0,"values");
 require(pointer==declared(1,"ptr")&&array==declared(1,"values"),"actual type ID collision absent");
 for(int i=0;i<2;++i){
   const auto ptr=record(i,pointer),arr=record(i,array);
   require(ptr.at("typeKindName")=="pointer"&&arr.at("typeKindName")=="array"&&ptr.at("element")==arr.at("element"),"actual pointer/array relation");
   require(arr.at("typeAttributes").at("arrayBound")==2,"actual array bound");
   require(record(i,ptr.at("element")).at("spelling")== (i?"double":"int"),"distinct terminal record");
 }
 Session s;s.root=file.parent_path();s.snapshot=7;s.documents={{uri,{{"version",1},{"text",text}}}};
 auto unit=[&](int i){return Json{{"status","collected"},{"source",u8(file)},{"directory",u8(s.root)},{"sourceText",text},{"report",raw.at(i)}};};
 const auto a=unit(0),b=unit(1);
 for(const string state:{"first","second","nested","stale_primary","stale_nested","contradiction","foreign","stale_binding"}){
   auto x=a,y=b;int selected=0,expected=0,error=0;s.documents[uri]["version"]=1;
   if(state=="second"){selected=1;expected=1;}
   if(state=="nested"){x["semantic"]={{"status","collected"},{"sourceText",text},{"report",raw.at(1)}};expected=1;}
   if(state=="stale_primary"){x["sourceText"]="obsolete";error=-32802;}
   if(state=="stale_nested"){x["semantic"]={{"status","collected"},{"sourceText","obsolete"},{"report",raw.at(0)}};error=-32802;}
   if(state=="contradiction"){x["inputMaterials"]=Json::array({{{"path",u8(file)},{"state","file"},{"text","obsolete"}}});error=-32802;}
   if(state=="foreign"){x["report"]["unit"]="foreign.cpp";error=-32602;}
   const Json material={{"format","cx-compile-facts/1"},{"units",Json::array({x,y})}};
   const auto normalized=cxc_type_facts(material,s.documents,7,s.root);
   s.analyzer_materials=Json::array({{{"snapshot",7},{"directory",u8(s.root)},{"documents",s.documents},{"report",material}}});
   if(state=="stale_binding"){s.documents[uri]["version"]=2;error=-32802;}
   Json results=Json::array();
   for(const auto& id:{pointer,array}){
     const Json params={{"snapshot",7},{"compilerMaterial",0},{"compileUnit",selected},{"typeId",id}};
     try {
       const auto result=native_type_decomposition(s,params);
       require(!error,"expected refusal");
       const auto written=record(expected,id),terminal=record(expected,written.at("element"));
       require(result.at("status")=="available"&&result.at("compileUnit")==selected&&result.at("reportUnit")==u8(file)&&result.at("primaryUri")==uri,"exact owning selection");
       require(result.at("identityPath")==Json::array({id,written.at("element")})&&result.at("layers").size()==1&&result.at("underlyingRecord")==terminal,"exact native decomposition");
       require(result.at("layers").at(0).at("kind")==written.at("typeKindName"),"native layer kind");
       if(id==array)require(result.at("arrayDimensions").size()==1&&result.at("arrayDimensions").at(0).at("bound")==2,"actual array dimension");
       else require(result.at("arrayDimensions").empty(),"pointer not array");
       auto alias_params=params;alias_params["textDocument"]={{"uri",uri},{"version",1}};
       const auto chain=native_type_alias_chain(s,alias_params);
       require(chain.at("compileUnit")==selected&&chain.at("reportUnit")==u8(file)&&chain.at("primaryUri")==uri,"alias chain owning selector");
       require(chain.at("nodes")==Json::array({written,terminal})&&chain.at("edges").size()==1&&chain.at("unresolved").empty(),"actual explicit element relation only");
       const auto edge=chain.at("edges").at(0);
       require(edge.at("field")=="element"&&edge.at("from")==id&&edge.at("to")==written.at("element")&&edge.at("status")=="available","native element edge");
       require(terminal.at("element")==0,"actual producer absent element sentinel");
       results.push_back({{"decomposition",result},{"chain",chain}});
     }catch(const RpcFault& fault){require(error==fault.code,"wrong decomposition refusal");bool denied=false;try{(void)native_type_alias_chain(s,params);}catch(const RpcFault& e){denied=e.code==error;}require(denied,"alias query bypassed graph binding");results.push_back({{"typeId",id},{"error",fault.code},{"message",fault.what()},{"aliasRefused",true}});}
   }
   std::cout<<Json{{"state",state},{"results",results},{"normalizedDocuments",normalized.at("documents").size()}}.dump()<<'\n';
 }
}
