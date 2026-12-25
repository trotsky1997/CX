// SPDX-License-Identifier: Apache-2.0
#include "editor_cxc_facts.hpp"
#include "editor_inlay_hints.hpp"
#include <algorithm>
#include <fstream>
#include <iostream>
#include <sstream>
#include <stdexcept>
using namespace cx;using namespace cx::editor;
static void require(bool ok,const char* msg){if(!ok)throw std::runtime_error(msg);}
int main(int argc,char**argv){
 require(argc==5,"expected source and three compiler reports");
 const Path file=path(argv[1]);const auto uri=document_file_uri(file);
 std::ifstream source(file);std::ostringstream buf;buf<<source.rdbuf();const string text=buf.str();
 Json raws=Json::array();
 for(int i=2;i<5;++i){Json j;std::ifstream in(argv[i]);in>>j;raws.push_back(j);}
 const auto unit=[&](int i,string bytes){return Json{{"status","collected"},{"source",u8(file)},{"sourceText",bytes},{"directory",u8(file.parent_path())},{"report",raws.at(i)}};};
 auto a=unit(0,text), b=unit(1,text), c=unit(2,text);
 auto point=[&](const char* name){return offset_position(text,text.find(name));};
 auto expect=[&](const Json& hints,const char* name,const char* label){return std::count_if(hints.begin(),hints.end(),[&](const auto& h){return h.at("position")==point(name)&&h.at("label")==label;});};
 for(const string state:{"first","merged","reordered","conflict","stale"}){
  Json units=Json::array({a});
  if(state=="merged")units=Json::array({a,b,b});
  if(state=="reordered")units=Json::array({b,a,b});
  if(state=="conflict")units=Json::array({a,b,c,a});
  if(state=="stale")units=Json::array({a,unit(2,"obsolete")});
  Session s;s.snapshot=9;s.documents[uri]={{"version",7},{"text",text}};
  s.provider_facts=normalize_facts(cxc_type_facts(Json{{"format","cx-compile-facts/1"},{"units",units}},s.documents,9,file.parent_path()));
  const auto rows=s.provider_facts.at("documents").at(uri).at("autoTypes");
  const Json params={{"textDocument",{{"uri",uri}}},{"range",{{"start",{{"line",0},{"character",0}}},{"end",offset_position(text,text.size())}}}};
  const auto hints=inlay_hints(s,params);
  const bool merged=state=="merged"||state=="reordered"||state=="conflict";
  require(expect(hints,"first",": int")==1,"first native point");
  require(expect(hints,"second",": double")==static_cast<int>(merged),"second native point");
  require(expect(hints,"shared",": int")==static_cast<int>(state!="conflict"),"shared native point");
  require(expect(hints,"shared",": double")==0,"contradictory point must be omitted");
  require(rows.size()==static_cast<std::size_t>(merged&&state!="conflict"?3:2),"exact aggregate rows");
  std::cout<<Json{{"state",state},{"observations",Json::array({raws[0].at("inlayObservations"),raws[1].at("inlayObservations"),raws[2].at("inlayObservations")})},{"normalized",rows},{"hints",hints}}.dump()<<'\n';
 }
}
