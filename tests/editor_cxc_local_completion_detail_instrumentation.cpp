// SPDX-License-Identifier: Apache-2.0
#include "editor_cxc_facts.hpp"
#include "editor_symbol_call_completion.hpp"
#include <fstream>
#include <iostream>
#include <sstream>
#include <stdexcept>
using namespace cx;using namespace cx::editor;
int main(int argc,char** argv){
 if(argc!=3)throw std::runtime_error("expected source and actual native CXC report");
 const Path source=path(argv[1]);const auto uri=document_file_uri(source);
 std::ifstream file(source,std::ios::binary);std::ostringstream buffer;buffer<<file.rdbuf();const string text=buffer.str();
 std::ifstream input(argv[2]);Json report;input>>report;
 Session s;s.snapshot=8;s.documents[uri]={{"version",2},{"text",text}};
 s.provider_facts=normalize_facts(cxc_type_facts(report,s.documents,8,source.parent_path()));
 auto& facts=s.provider_facts["documents"][uri];const auto original=facts;
 const auto local=local_document_facts(uri,s.documents[uri]);
 Json declaration;
 for(const auto& row:local.at("declarations"))if(row.at("name")=="value"){declaration=row;break;}
 if(declaration.is_null())throw std::runtime_error("actual local lexical candidate absent");
 const auto cursor=text.rfind("value");
 const Json edit_range={{"start",offset_position(text,cursor)},{"end",offset_position(text,cursor+3)}};
 const Json item={{"label","value"},{"kind",6},{"detail",declaration.at("detail")},
  {"textEdit",{{"range",edit_range},{"newText","value"}}},{"data",{{"provider","cxlsp-source"},{"version",2}}}};
 Json observed;
 for(const auto& row:original.at("types"))
   if(row.at("range")==declaration.at("selectionRange")&&row.at("cx").value("observationKind",string{})=="declaration"){observed=row;break;}
 if(observed.is_null()||observed.at("declared").value("cppSpelling",string{})!="int")
   throw std::runtime_error("actual observed deduced native type absent");
 for(const string state:{"native","stale_source","point_only","conflicting_type","rebound"}){
   facts=original;
   if(state=="stale_source")facts["sourceText"]="different";
   if(state=="point_only")for(auto& row:facts["types"])if(row.at("range")==declaration.at("selectionRange"))row["cx"]["rangeMeaning"]="compiler-source-point";
   if(state=="conflicting_type"){auto row=observed;row["declared"]["reportTypeId"]=1000;row["declared"]["cppSpelling"]="double";facts["types"].push_back(row);}
   auto result=item;
   const auto changed=enrich_local_completion_detail(s,uri,declaration,result);
   const bool should_change=state=="native"||state=="rebound";
   if(changed!=should_change || result["detail"]!=(should_change?Json(item.at("detail").get<string>()+" (CXC type: int)"):item.at("detail")))
       throw std::runtime_error("local completion type enrichment mismatch");
   auto unchanged=result;unchanged["detail"]=item.at("detail");
   if(unchanged!=item)throw std::runtime_error("local choice, edit or provider changed");
   std::cout<<Json{{"state",state},{"nativeObserved",observed.at("declared")},{"localDeclaration",declaration},{"completion",result}}.dump()<<'\n';
 }
}
