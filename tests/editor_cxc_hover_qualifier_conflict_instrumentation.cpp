// SPDX-License-Identifier: Apache-2.0
#include "editor_cxc_facts.hpp"
#include "editor_type_fact_hover.hpp"
#include <fstream>
#include <iostream>
#include <sstream>
#include <stdexcept>
using namespace cx;using namespace cx::editor;
static void require(bool ok,const char* why){if(!ok)throw std::runtime_error(why);}
int main(int argc,char** argv){
 require(argc==4,"actual source and two native reports required");
 const Path source=path(argv[1]);const auto uri=document_file_uri(source);std::ifstream in(source);std::ostringstream buf;buf<<in.rdbuf();const auto text=buf.str();
 Json raw=Json::array();for(int i=2;i<4;++i){Json j;std::ifstream f(argv[i]);f>>j;raw.push_back(j);}
 auto entity=[&](int i,const string& name){for(const auto& e:raw.at(i).at("entities"))if(e.value("name",string{})==name)return e;throw std::runtime_error("native entity missing");};
 require(entity(0,"variable").at("constexprState")==2&&entity(1,"variable").at("constexprState")==1,"actual variable constexpr context");
 require(entity(0,"conditional").at("constexprState")==2&&entity(1,"conditional").at("constexprState")==1&&entity(0,"conditional").at("noexceptState")==2&&entity(1,"conditional").at("noexceptState")==1,"actual function qualifiers");
 const Json docs={{uri,{{"version",1},{"text",text}}}};
 const Json caps={{"textDocument",{{"hover",{{"contentFormat",Json::array({"plaintext"})}}}}}};
 auto unit=[&](int i){return Json{{"status","collected"},{"source",u8(source)},{"directory",u8(source.parent_path())},{"sourceText",text},{"report",raw.at(i)}};};
 const auto a=unit(0),b=unit(1);
 for(const string state:{"first","second","duplicate","aggregate","reversed","stale_inner"}){
    Json units=Json::array({a});bool positive=true,conflict=false;
    if(state=="second"){units=Json::array({b});positive=false;}
    if(state=="duplicate")units=Json::array({a,a});
    if(state=="aggregate"){units=Json::array({a,b});conflict=true;}
    if(state=="reversed"){units=Json::array({b,a});conflict=true;}
    if(state=="stale_inner"){auto stale=b;stale["sourceText"]="old";units=Json::array({a,stale});}
    const auto facts=normalize_facts(cxc_type_facts(Json{{"format","cx-compile-facts/1"},{"units",units}},docs,7,source.parent_path()));
    Json results=Json::array();
    for(const string name:{"variable","conditional","stable_const","stable_noexcept"}){
       const auto pos=offset_position(text,text.find(name));const auto answer=type_fact_hover(facts,uri,pos,caps);
       require(answer.is_object(),"actual typed hover");
       const auto value=answer.at("contents").at("value").get<string>();
       const bool variable=name=="variable",conditional=name=="conditional";
       if(variable||conditional){
          require((value.find("Declaration: constexpr differs across compiler contexts")!=string::npos)==conflict,"constexpr conflict");
          require((value.find("Declaration: constexpr")!=string::npos)==positive,"constexpr known");
          if(conditional){
              require((value.find("Exception specification: noexcept differs across compiler contexts")!=string::npos)==conflict,"noexcept conflict");
              require((value.find("Exception specification: noexcept")!=string::npos)==positive,"noexcept known");
          }
       } else {
          require(value.find("differs across compiler contexts")==string::npos,"independent unaffected");
          require(value.find(name=="stable_const"?"Declaration: constexpr":"Exception specification: noexcept")!=string::npos,"independent known");
       }
       results.push_back({{"name",name},{"hover",answer}});
    }
    std::cout<<Json{{"state",state},{"results",results}}.dump()<<'\n';
 }
}
