// SPDX-License-Identifier: Apache-2.0
#include "editor_cxc_facts.hpp"
#include "editor_symbol_rename.hpp"
#include <fstream>
#include <iostream>
#include <sstream>
#include <stdexcept>
using namespace cx;using namespace cx::editor;
int main(int argc,char** argv){
 if(argc!=3)throw std::runtime_error("expected source and genuine native report");
 const Path source=path(argv[1]);const auto uri=document_file_uri(source);
 std::ifstream file(source,std::ios::binary);std::ostringstream buffer;buffer<<file.rdbuf();const string text=buffer.str();
 std::ifstream input(argv[2]);Json report;input>>report;
 Session s;s.snapshot=6;s.documents[uri]={{"version",2},{"text",text}};
 s.provider_facts=normalize_facts(cxc_type_facts(report,s.documents,6,source.parent_path()));
 auto& doc=s.provider_facts["documents"][uri];const auto native=doc;
 if(!doc["symbols"].empty())throw std::runtime_error("unexpected stable symbols in report-local fixture");
 const auto first=text.find("value"), last=text.rfind("value");
 auto params=[&](std::size_t at){return Json{{"textDocument",{{"uri",uri}}},{"position",offset_position(text,at)}};};
 auto span=[&](std::size_t at){return Json{{"start",offset_position(text,at)},{"end",offset_position(text,at+5)}};};
 const Json expected=Json::array({{{"range",span(first)},{"kind",1}},{{"range",span(last)},{"kind",1}}});
 for(const string state:{"native","wrong_source","point_only","foreign_unit","rebound"}){
   doc=native;
   if(state=="wrong_source")doc["sourceText"]="different";
   if(state=="point_only")for(auto& row:doc["types"])
     if(row["range"]==span(first))row["cx"]["rangeMeaning"]="compiler-source-point";
   if(state=="foreign_unit")for(auto& row:doc["types"])
     if(row["range"]==span(last))row["cx"]["entity"]["reportUnit"]="unrelated-unit";
   const auto result=typed_document_highlight(s,params(first));
   const auto use=typed_document_highlight(s,params(last));
   const auto rename=typed_symbol_rename(s,params(first),true);
   if(!rename.is_null())throw std::runtime_error("report-local highlight authorized rename");
   if(state=="native"||state=="rebound"){
       if(result!=expected||use!=expected)throw std::runtime_error("actual native highlight mismatch");
   }else if(state=="wrong_source"){if(!result.empty()||!use.empty())throw std::runtime_error("stale sources used");}
   else if(state=="point_only"){if(!result.empty()||use!=Json::array({expected[1]}))throw std::runtime_error("point expanded");}
   else if(result!=Json::array({expected[0]})||use!=Json::array({expected[1]}))throw std::runtime_error("report-local units merged");
   std::cout<<Json{{"state",state},{"declarationQuery",result},{"referenceQuery",use},{"prepareRename",rename}}.dump()<<'\n';
 }
}
