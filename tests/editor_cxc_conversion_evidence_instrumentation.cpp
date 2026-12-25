// SPDX-License-Identifier: Apache-2.0
#include "editor_cxc_facts.hpp"
#include "editor_native_conversion_query.hpp"
#include <fstream>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <set>
using namespace cx;using namespace cx::editor;
static void require(bool ok,const char* why){if(!ok)throw std::runtime_error(why);}
int main(int argc,char** argv){
 require(argc==4,"actual source and two CXC native reports required");
 const Path source=path(argv[1]);const auto uri=document_file_uri(source);
 std::ifstream input(source);std::ostringstream buf;buf<<input.rdbuf();const auto text=buf.str();
 Json raw=Json::array();for(int i=2;i<4;++i){Json j;std::ifstream in(argv[i]);in>>j;raw.push_back(j);}
 Session session;session.root=source.parent_path();session.snapshot=7;session.documents={{uri,{{"version",1},{"text",text}}}};
 const auto site=[&](const string& name){return text.find("return value;",text.find(name))+7;};
 const auto raw_at=[&](int i,std::size_t offset){
   const auto pos=offset_position(text,offset);for(const auto& obs:raw.at(i).at("observations"))
    if(obs.at("line")==pos.at("line").get<unsigned>()+1&&obs.at("column")==pos.at("character").get<unsigned>()+1&&obs.contains("conversion"))return obs;
   return Json(nullptr);
 };
 const auto spelling=[&](int i,const Json& id){for(const auto& t:raw.at(i).at("types"))if(t.at("id")==id)return t.at("spelling");throw std::runtime_error("raw type missing");};
 const auto a_obs=raw_at(0,site("to_char")),b_obs=raw_at(1,site("to_char"));
 require(a_obs.at("conversion").at("kind")=="integer-range-exclusion"&&b_obs.at("conversion").at("kind")=="float-to-int-domain","actual context classifications");
 auto unit=[&](int i){return Json{{"status","collected"},{"source",u8(source)},{"directory",u8(session.root)},{"sourceText",text},{"report",raw.at(i)}};};
 const auto a=unit(0),b=unit(1);
 for(const string state:{"first","second","duplicate","aggregate","reversed","stale_inner"}){
   Json units=Json::array({a});std::vector<int> contexts{0};
   if(state=="second"){units=Json::array({b});contexts={1};}
   if(state=="duplicate")units=Json::array({a,a});
   if(state=="aggregate"){units=Json::array({a,b});contexts={0,1};}
   if(state=="reversed"){units=Json::array({b,a});contexts={1,0};}
   if(state=="stale_inner"){auto stale=b;stale["sourceText"]="old";units=Json::array({a,stale});}
   const auto material=Json{{"format","cx-compile-facts/1"},{"units",units}};
   session.provider_facts=normalize_facts(cxc_type_facts(material,session.documents,7,session.root));
   Json queries=Json::array();
   for(const string name:{"to_char","to_int","to_float","wider"}){
      const auto offset=site(name);const auto pos=offset_position(text,offset);
      const Json params={{"snapshot",7},{"textDocument",{{"uri",uri},{"version",1}}},{"position",pos}};
      const auto result=native_conversion_query(session,params);
      require(result.at("status")=="ok","native type observation absent");
      std::set<string> actual,expected;
      for(int i:contexts){const auto obs=raw_at(i,offset);if(obs.is_null())continue;const auto c=obs.at("conversion");
        expected.insert(Json::array({c.at("kind"),obs.at("computed"),c.at("destination"),spelling(i,obs.at("computed")),spelling(i,c.at("destination"))}).dump());}
      for(const auto& row:result.at("materials"))for(const auto& c:row.at("conversions")){
         require(c.at("reportUnit")==u8(source)&&row.at("reportUnit")==u8(source)&&row.at("typeId")==c.at("sourceTypeId"),"report ownership");
         actual.insert(Json::array({c.at("kind"),c.at("sourceTypeId"),c.at("destinationTypeId"),c.at("sourceType").at("spelling"),c.at("destinationType").at("spelling")}).dump());
      }
      require(actual==expected,"raw conversion facts differ");
      require(result.at("conversionStatus")== (expected.empty()?"unavailable":"recorded"),"recorded/unavailable");
      if(name=="wider")require(expected.empty(),"ordinary widening must not be classified");
      queries.push_back({{"name",name},{"result",result}});
   }
   std::cout<<Json{{"state",state},{"queries",queries}}.dump()<<'\n';
 }
}
