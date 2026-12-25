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
 auto observation=[&](int i,const string& name){auto& d=raw.at(i);for(const auto& obs:d.at("observations"))if(obs.value("kind",string{})=="declaration"&&obs.contains("entity"))for(const auto& e:d.at("entities"))if(e.at("id")==obs.at("entity")&&e.value("name",string{})==name)return obs;throw std::runtime_error("declaration missing");};
 const auto true_obs=observation(0,"conditional"),false_obs=observation(1,"conditional");
 require(true_obs.at("declaredNoexcept")==true&&!false_obs.contains("declaredNoexcept"),"actual known versus absent producer declaration evidence");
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
   for(const string name:{"conditional","fixed_true","fixed_false","ordinary","independent"}){
      std::set<string> expected,actual;
      for(const int i:active){const auto obs=observation(i,name);const auto& r=raw.at(i);
        Json entity=nullptr,type=nullptr;
        for(const auto& e:r.at("entities"))if(e.at("id")==obs.at("entity"))entity=e;
        for(const auto& t:r.at("types"))if(t.at("id")==obs.at("declared"))type=t;
        if(entity.value("isFunction",Json{})!=true)continue;
        expected.insert(Json::array({obs.at("entity"),obs.at("declared"),obs.value("declaredNoexcept",Json{}),
          entity.value("noexceptState",Json{}),type.at("typeAttributes").value("noexceptKind",Json{})}).dump());}
      const auto at=text.find(name);const auto pos=offset_position(text,at);
      const Json params={{"snapshot",7},{"textDocument",{{"uri",uri},{"version",1}}},{"typeRole","declared"},{"position",pos}};
      const auto result=native_context_query(s,params);
      for(const auto& ctx:result.at("contexts"))if(ctx.contains("exceptionContext")){
        const auto& e=ctx.at("exceptionContext");require(e.at("reportUnit")==u8(source)&&ctx.at("reportUnit")==e.at("reportUnit")&&ctx.at("typeId")==e.at("reportTypeId"),"exact declaration identity");
        actual.insert(Json::array({e.at("reportEntityId"),e.at("reportTypeId"),e.value("declaredNoexcept",Json{}),
          e.value("entityNoexceptState",Json{}),e.value("typeNoexceptKind",Json{})}).dump());
        require(e.at("provenance").at("entityNoexceptState")=="entities[].noexceptState"&&
                e.at("provenance").at("typeNoexceptKind")=="types[].typeAttributes.noexceptKind","explicit source provenance");
      }
      require(actual==expected&&result.at("satisfiability")=="unavailable","only native declaration evidence");
      if(name=="independent")require(actual.empty(),"variable must not gain exception context");
      queries.push_back({{"name",name},{"result",result}});
   }
   std::cout<<Json{{"state",state},{"queries",queries}}.dump()<<'\n';
 }
}
