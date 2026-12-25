// SPDX-License-Identifier: Apache-2.0
#include "editor_cxc_facts.hpp"
#include "editor_semantic_range_tokens.hpp"
#include <fstream>
#include <iostream>
#include <map>
#include <sstream>
#include <stdexcept>
using namespace cx;using namespace cx::editor;
int main(int argc,char** argv){
 if(argc!=3)throw std::runtime_error("expected real source and native CXC report");
 const Path source=path(argv[1]);const auto uri=document_file_uri(source);
 std::ifstream input(source,std::ios::binary);std::ostringstream stream;stream<<input.rdbuf();const string text=stream.str();
 std::ifstream input_report(argv[2]);Json report;input_report>>report;
 Session s;s.snapshot=7;s.local_provider=true;s.documents[uri]={{"version",3},{"text",text}};
 auto raw=cxc_type_facts(report,s.documents,7,source.parent_path());
 auto& native=raw["documents"][uri];
 if(native.value("semanticCoverage",string{})!="partial")throw std::runtime_error("native partial marker missing");
 const auto rows=native.at("semantic");
 if(rows.size()!=5)throw std::runtime_error("unexpected exact native row count");
 const auto key=[](const Json& a){return a.at("range").dump();};
 auto range=[&](std::size_t start,std::size_t end){return Json{{"start",offset_position(text,start)},{"end",offset_position(text,end)}};};
 std::map<string,Json> expected;
 auto add=[&](const string& name,std::size_t at,int type,int mods){
    const auto where=range(at,at+name.size());expected[where.dump()]={{"range",where},{"type",type},{"modifiers",mods}};
 };
 add("value",text.find("value"),5,1);add("ordinary",text.find("ordinary"),5,1);
 add("use",text.find("use"),4,1);add("value",text.rfind("value"),5,0);add("ordinary",text.rfind("ordinary"),5,0);
 for(const auto& row:rows)if(!expected.contains(key(row))||expected.at(key(row))!=row)throw std::runtime_error("wrong exact native token");
 const auto declaration=range(text.find("value"),text.find("value")+5);
 s.local_documents[uri]=local_document_facts(uri,s.documents[uri]);
 const auto lexical=s.local_documents[uri].at("semantic");
 Json lexical_value;
 for(const auto& row:lexical)if(row.at("range")==declaration)lexical_value=row;
 if(lexical_value.is_null())throw std::runtime_error("actual local declaration token absent");
 const auto request=Json{{"textDocument",{{"uri",uri}}},{"range",range(0,text.size())}};
 for(const string state:{"native","conflicting_range","missing_native","rebound"}){
    native["semantic"]=rows;
    if(state=="conflicting_range")native["semantic"].push_back({{"range",declaration},{"type",4},{"modifiers",0}});
    if(state=="missing_native")native["semantic"]=Json::array();
    s.provider_facts=normalize_facts(raw);
    const auto result=semantic_tokens_range(s,request);
    if(result.size()<10 || result[3]!=10)throw std::runtime_error("lexical comment disappeared");
    std::size_t line=0, column=0; bool saw_value=false, saw_keyword=false;
    for(std::size_t i=0;i<result.size();i+=5){
      const auto delta=result[i].get<std::size_t>();
      line+=delta;column=delta?result[i+1].get<std::size_t>():column+result[i+1].get<std::size_t>();
      if(result[i+3]==7)saw_keyword=true;
      if(line==0 && column==declaration["start"]["character"].get<std::size_t>()){
        const bool fallback=state=="conflicting_range"||state=="missing_native";
        if(result[i+3]!=(fallback?lexical_value.at("type"):Json(5)) ||
           result[i+4]!=(fallback?lexical_value.at("modifiers"):Json(1)))
          throw std::runtime_error("native precedence/ambiguity mismatch");
        saw_value=true;
      }
    }
    if(!saw_value||!saw_keyword)throw std::runtime_error("actual lexical evidence lost");
    std::cout<<Json{{"state",state},{"observedRows",rows},{"lexicalRows",lexical},{"semantic",result}}.dump()<<'\n';
 }
}
