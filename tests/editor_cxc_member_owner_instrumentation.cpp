// SPDX-License-Identifier: Apache-2.0
#include "editor_cxc_facts.hpp"
#include "editor_tsp_snapshot_query.hpp"
#include <fstream>
#include <iostream>
#include <sstream>
#include <stdexcept>
using namespace cx;using namespace cx::editor;
static void require(bool ok,const char* why){if(!ok)throw std::runtime_error(why);}
int main(int argc,char** argv){
 require(argc==4,"actual CXC source and two native reports required");
 const Path source=path(argv[1]);const auto uri=document_file_uri(source);
 std::ifstream in(source);std::ostringstream buffer;buffer<<in.rdbuf();const auto text=buffer.str();
 Json raw=Json::array();for(int i=2;i<4;++i){Json d;std::ifstream f(argv[i]);f>>d;raw.push_back(d);}
 auto type=[&](int i,const Json& id){for(const auto& t:raw.at(i).at("types"))if(t.at("id")==id)return t;throw std::runtime_error("type missing");};
 auto evidence=[&](int i,const string& name){for(const auto& obs:raw.at(i).at("observations"))if(obs.value("kind",string{})=="declaration"&&obs.contains("entity"))for(const auto& e:raw.at(i).at("entities"))if(e.at("id")==obs.at("entity")&&e.value("name",string{})==name)return type(i,obs.at("declared"));throw std::runtime_error("member declaration missing");};
 auto owner_spelling=[&](int i,const Json& row){const auto owner=type(i,row.at("owner"));return owner.value("cppSpelling",owner.at("spelling"));};
 require(owner_spelling(0,evidence(0,"changing_member"))!=owner_spelling(1,evidence(1,"changing_member")),"actual distinct member owners");
 Session s;s.root=source.parent_path();s.snapshot=7;s.native_tsp=true;s.documents={{uri,{{"version",1},{"text",text}}}};
 auto unit=[&](int i){return Json{{"status","collected"},{"source",u8(source)},{"directory",u8(s.root)},{"sourceText",text},{"report",raw.at(i)}};};
 const auto a=unit(0),b=unit(1);
 for(const string state:{"first","second","duplicate","aggregate","reversed","stale_inner"}){
   Json units=Json::array({a});int selected=0;
   if(state=="second"){units=Json::array({b});selected=1;}
   if(state=="duplicate")units=Json::array({a,a});
   if(state=="aggregate")units=Json::array({a,b});
   if(state=="reversed")units=Json::array({b,a});
   if(state=="stale_inner"){auto stale=b;stale["sourceText"]="obsolete";units=Json::array({a,stale});}
   s.provider_facts=normalize_facts(cxc_type_facts(Json{{"format","cx-compile-facts/1"},{"units",units}},s.documents,7,s.root));
   s.facts=s.provider_facts;Json queries=Json::array();
   for(const string name:{"changing_member","independent_member","independent_pointer"}){
      const auto at=text.find(name);const Json range={{"start",offset_position(text,at)},{"end",offset_position(text,at+name.size())}};
      const Json params={{"snapshot",7},{"textDocument",{{"uri",uri},{"version",1}}},{"range",range}};
      auto result=native_snapshot_query(s,params);
      if(name=="changing_member"&&(state=="aggregate"||state=="reversed")){
        require(result.at("status")=="typeAmbiguous"&&result.at("declaredType").is_null(),"conflicting actual member owner");
      }else{
        require(result.at("status")=="ok","actual pointer declaration");
        const auto& native=result.at("declaredType");const auto expected=evidence(selected,name);
        require(native.at("reportTypeId")==expected.at("id")&&native.at("reportUnit")==u8(source),"owning report identity");
        require(native.at("element")==expected.at("element"),"independent element identity");
        if(name=="independent_pointer")require(!native.contains("owner")&&!native.contains("ownerSpelling"),"ordinary pointer has no member owner");
        else require(native.at("owner")==expected.at("owner")&&native.at("ownerSpelling")==owner_spelling(selected,expected),"exact compiler member owner");
      }
      queries.push_back({{"name",name},{"result",result}});
   }
   std::cout<<Json{{"state",state},{"queries",queries}}.dump()<<'\n';
 }
}
