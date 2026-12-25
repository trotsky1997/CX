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
 auto evidence=[&](int i,const string& name){for(const auto& obs:raw.at(i).at("observations"))if(obs.value("kind",string{})=="declaration"&&obs.contains("entity"))for(const auto& e:raw.at(i).at("entities"))if(e.at("id")==obs.at("entity")&&e.value("name",string{})==name)for(const auto& type:raw.at(i).at("types"))if(type.at("id")==obs.at("declared"))return type;throw std::runtime_error("function declaration missing");};
 require(evidence(0,"changing_method").at("typeAttributes").at("functionCv")==1&&evidence(1,"changing_method").at("typeAttributes").at("functionCv")==0,"actual function cv contexts");
 require(evidence(0,"independent_variadic").at("typeAttributes").at("variadic")==true,"actual variadic producer");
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
   for(const string name:{"changing_method","independent_method","independent_variadic"}){
      const auto at=text.find(name);const Json range={{"start",offset_position(text,at)},{"end",offset_position(text,at+name.size())}};
      const Json params={{"snapshot",7},{"textDocument",{{"uri",uri},{"version",1}}},{"range",range}};
      auto result=native_snapshot_query(s,params);
      if(name=="changing_method"&&(state=="aggregate"||state=="reversed")){
        require(result.at("status")=="typeAmbiguous"&&result.at("declaredType").is_null(),"conflicting actual function cv");
      }else{
        require(result.at("status")=="ok","actual function declaration");
        const auto& native=result.at("declaredType");const auto expected=evidence(selected,name);
        require(native.at("reportTypeId")==expected.at("id")&&native.at("reportUnit")==u8(source),"owning report identity");
        const auto& attr=native.at("typeAttributes");const auto& raw_attr=expected.at("typeAttributes");
        for(const char* field:{"functionCv","unprototyped","variadic","noexceptKind"})
          require(attr.contains(field)==raw_attr.contains(field)&&(!attr.contains(field)||attr.at(field)==raw_attr.at(field)),"exact compiler function attribute");
        require(native.at("cv")==expected.at("cv")&&native.at("refQualifier")==expected.at("refQualifier"),"independent top-level cv and ref qualifier");
      }
      queries.push_back({{"name",name},{"result",result}});
   }
   std::cout<<Json{{"state",state},{"queries",queries}}.dump()<<'\n';
 }
}
