// SPDX-License-Identifier: Apache-2.0
#include "editor_cxc_facts.hpp"
#include "editor_document_highlights.hpp"
#include <fstream>
#include <iostream>
#include <sstream>
#include <stdexcept>
using namespace cx;using namespace cx::editor;
int main(int argc,char** argv){
 if(argc!=3)throw std::runtime_error("expected source and genuine CXC native report");
 const Path source=path(argv[1]);const auto uri=document_file_uri(source);
 std::ifstream file(source,std::ios::binary);std::ostringstream buffer;buffer<<file.rdbuf();const string text=buffer.str();
 std::ifstream input(argv[2]);Json report;input>>report;
 Session s;s.snapshot=6;s.documents[uri]={{"version",2},{"text",text}};
 s.provider_facts=normalize_facts(cxc_type_facts(report,s.documents,6,source.parent_path()));
 auto& doc=s.provider_facts["documents"][uri];const auto original=doc;
 const auto first=text.find("value"),last=text.rfind("value");
 const auto source_position=offset_position(text,last);
 const Json span={{"start",offset_position(text,first)},{"end",offset_position(text,first+5)}};
 const Json expected=Json::array({{{"uri",uri},{"range",span}}});
 for(const string state:{"bound","no_declaration","foreign_unit","stale_source","unobserved","rebound"}){
   doc=original;
   if(state=="no_declaration")for(auto& row:doc["types"])
      if(row["range"]==span)row["cx"]["observationKind"]="expression";
   if(state=="foreign_unit")for(auto& row:doc["types"])
      if(row["range"]==span)row["cx"]["entity"]["reportUnit"]="other-unit";
   if(state=="stale_source")doc["sourceText"]="different";
   const auto at=state=="unobserved"?offset_position(text,text.find("42")):source_position;
   const auto result=native_report_document_declarations(s,uri,at);
   if(state=="bound"||state=="rebound"){
      if(!result||*result!=expected)throw std::runtime_error("native explicit declaration mismatch");
   }else if(state=="no_declaration"||state=="foreign_unit"){
      if(!result||!result->empty())throw std::runtime_error("observed selection guessed declaration");
   }else if(result)throw std::runtime_error("unbound selection consumed fallback");
   std::cout<<Json{{"state",state},{"nativeSelected",result.has_value()},{"locations",result?*result:Json{}}}.dump()<<'\n';
 }
}
