// SPDX-License-Identifier: Apache-2.0
#include "editor_cxc_facts.hpp"
#include "editor_type_occurrences.hpp"
#include <fstream>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <set>
using namespace cx;using namespace cx::editor;
static void require(bool ok,const char* why){if(!ok)throw std::runtime_error(why);}
int main(int argc,char** argv){
 require(argc==3,"actual CXC source and report required");
 const Path source=path(argv[1]);const auto uri=document_file_uri(source);
 std::ifstream in(source);std::ostringstream buffer;buffer<<in.rdbuf();const auto text=buffer.str();
 Json raw;std::ifstream report(argv[2]);report>>raw;
 Session s;s.root=source.parent_path();s.snapshot=7;s.documents={{uri,{{"version",1},{"text",text}}}};
 s.facts=normalize_facts(cxc_type_facts(raw,s.documents,7,s.root));
 std::set<string> contexts;
 for(const auto& obs:raw.at("observations")){
   if(obs.value("kind",string{})!="expression"||!obs.contains("expectedContext")||
      !obs.contains("expected")||!obs.at("expected").is_number_integer()||obs.at("expected")<=0)continue;
   const auto marker=obs.at("expectedContext").get<string>();
   if(marker!="initializer"&&marker!="call-argument"&&marker!="return-value"&&marker!="conversion")continue;
   Json range;
   if(obs.value("extent",string{})=="byte-range"){
      const auto& span=obs.at("range");range={{"start",offset_position(text,span.at("beginByte").get<size_t>())},{"end",offset_position(text,span.at("endByte").get<size_t>())}};
   }else{
      size_t offset=0;for(int line=1;line<obs.at("line").get<int>();++line)offset=text.find('\n',offset)+1;
      offset+=obs.at("column").get<size_t>()-1;
      const auto pos=offset_position(text,offset);range={{"start",pos},{"end",pos}};
   }
   Json params={{"snapshot",7},{"reportUnit",raw.at("unit")},{"reportTypeId",obs.at("expected")},{"role","expected"},{"uri",uri},{"sourceRange",range}};
   const auto result=native_type_occurrences(s,params);
   bool found=false;for(const auto& row:result.at("occurrences"))if(row.at("range")==range&&row.value("expectedContext",string{})==marker)found=true;
   require(found,"exact producer expected-context occurrence missing");
   contexts.insert(marker);
   params.erase("role");const auto mixed=native_type_occurrences(s,params);
   for(const auto& row:mixed.at("occurrences"))if(row.at("role")!="expected")require(!row.contains("expectedContext"),"context must not leak to other roles");
   std::cout<<Json{{"raw",obs},{"range",range},{"expected",result},{"mixed",mixed}}.dump()<<'\n';
 }
 require(contexts.contains("initializer")&&contexts.contains("call-argument")&&contexts.contains("return-value"),"actual ordinary contexts incomplete");
}
