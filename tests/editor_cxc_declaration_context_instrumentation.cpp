// SPDX-License-Identifier: Apache-2.0
#include "editor_cxc_facts.hpp"
#include "editor_native_constraint_query.hpp"
#include <fstream>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <set>
using namespace cx;using namespace cx::editor;
static void require(bool ok,const char* why){if(!ok)throw std::runtime_error(why);}
int main(int argc,char** argv){
 require(argc==4,"actual CXC source and two native reports required");
 const Path source=path(argv[1]);const auto uri=document_file_uri(source);
 std::ifstream in(source);std::ostringstream buffer;buffer<<in.rdbuf();const auto text=buffer.str();
 Json raw=Json::array();for(int i=2;i<4;++i){Json d;std::ifstream f(argv[i]);f>>d;raw.push_back(d);}
 auto evidence=[&](int i,const string& name){for(const auto& obs:raw.at(i).at("observations"))if(obs.value("kind",string{})=="declaration"&&obs.contains("entity"))for(const auto& e:raw.at(i).at("entities"))if(e.at("id")==obs.at("entity")&&e.value("name",string{})==name)return Json::array({obs.at("entity"),obs.at("declared"),e.at("storageFlags"),e.at("constexprState"),e.at("isVariable"),e.at("isFunction")});throw std::runtime_error("declaration missing");};
 require(evidence(0,"changing_storage").at(2)==1&&evidence(1,"changing_storage").at(2)==2,"actual static/extern producer flags");
 require(evidence(0,"changing_constexpr").at(3)==2&&evidence(1,"changing_constexpr").at(3)==1,"actual constexpr producer states");
 Session s;s.root=source.parent_path();s.snapshot=7;s.documents={{uri,{{"version",1},{"text",text}}}};
 auto unit=[&](int i){return Json{{"status","collected"},{"source",u8(source)},{"directory",u8(s.root)},{"sourceText",text},{"report",raw.at(i)}};};
 const auto a=unit(0),b=unit(1);
 for(const string state:{"first","second","duplicate","aggregate","reversed","stale_inner"}){
   Json units=Json::array({a});std::vector<int> active{0};
   if(state=="second"){units=Json::array({b});active={1};}
   if(state=="duplicate")units=Json::array({a,a});
   if(state=="aggregate"){units=Json::array({a,b});active={0,1};}
   if(state=="reversed"){units=Json::array({b,a});active={1,0};}
   if(state=="stale_inner"){auto stale=b;stale["sourceText"]="obsolete";units=Json::array({a,stale});}
   s.provider_facts=normalize_facts(cxc_type_facts(Json{{"format","cx-compile-facts/1"},{"units",units}},s.documents,7,s.root));
   Json queries=Json::array();
   for(const string name:{"changing_storage","changing_constexpr","independent_thread","ordinary_value"}){
      std::set<string> expected,actual;for(int i:active)expected.insert(evidence(i,name).dump());
      const Json params={{"snapshot",7},{"textDocument",{{"uri",uri},{"version",1}}},{"typeRole","declared"},{"position",offset_position(text,text.find(name))}};
      const auto result=native_context_query(s,params);
      for(const auto& ctx:result.at("contexts"))if(ctx.contains("declarationContext")){
         const auto& e=ctx.at("declarationContext");
         require(e.at("reportUnit")==u8(source)&&ctx.at("typeId")==e.at("reportTypeId"),"exact declaration identity");
         actual.insert(Json::array({e.at("reportEntityId"),e.at("reportTypeId"),e.at("storageFlags"),e.at("constexprState"),e.at("isVariable"),e.at("isFunction")}).dump());
         require(e.at("provenance").at("storageFlags")=="entities[].storageFlags"&&e.at("provenance").at("constexprState")=="entities[].constexprState","producer provenance");
         require(!e.contains("storageDuration")&&!e.contains("constantEvaluated"),"no inferred state");
      }
      require(actual==expected&&result.at("satisfiability")=="unavailable","exact current native rows");
      queries.push_back({{"name",name},{"result",result}});
   }
   std::cout<<Json{{"state",state},{"queries",queries}}.dump()<<'\n';
 }
}
