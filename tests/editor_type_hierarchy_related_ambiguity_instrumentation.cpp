// SPDX-License-Identifier: Apache-2.0
#include "editor_type_hierarchy.hpp"
#include <iostream>
#include <stdexcept>
using namespace cx; using namespace cx::editor;
Json pos(int c){return {{"line",0},{"character",c}};}
Json span(int a,int b){return {{"start",pos(a)},{"end",pos(b)}};}
int main(){
  const string uri="file:///types.cpp",text="Base Other Derived";
  const Json base={{"name","Base"},{"identity","base"},{"range",span(0,4)}};
  const Json other={{"name","Other"},{"identity","other"},{"range",span(5,10)}};
  const Json derived={{"name","Derived"},{"identity","derived"},{"range",span(11,18)},
                      {"supertypes",Json::array({"base","other"})}};
  Session s;s.snapshot=5;s.documents[uri]={{"version",2},{"text",text}};
  const auto select=[&](int c){return lsp_type_hierarchy(s,"textDocument/prepareTypeHierarchy",{{"textDocument",{{"uri",uri}}},{"position",pos(c)}}).at(0);};
  for(const string state:{"unique","equal","base_conflict","child_conflict","stale_conflict"}){
    Json types=Json::array({base,other,derived});
    if(state=="equal"){types.push_back(base);types.push_back(derived);}
    if(state=="base_conflict"){auto row=base;row["detail"]="another observation";types.push_back(row);}
    if(state=="child_conflict"){auto row=derived;row["supertypes"]=Json::array({"other"});types.push_back(row);}
    if(state=="stale_conflict"){auto row=base;row["detail"]="another observation";row["version"]=1;types.push_back(row);}
    s.provider_facts={{"snapshot",5},{"documents",{{uri,{{"version",2},{"sourceText",text},{"types",types}}}}}};
    const auto parents=lsp_type_hierarchy(s,"typeHierarchy/supertypes",{{"item",select(12)}});
    const auto children=lsp_type_hierarchy(s,"typeHierarchy/subtypes",{{"item",select(6)}});
    const std::size_t parent_count=state=="base_conflict"?1:state=="child_conflict"?0:2;
    const std::size_t child_count=state=="child_conflict"?0:1;
    if(parents.size()!=parent_count||children.size()!=child_count)throw std::runtime_error("unexpected hierarchy ambiguity behavior");
    if(state=="base_conflict"&&parents[0]["name"]!="Other")throw std::runtime_error("wrong target retained");
    std::cout<<Json{{"state",state},{"supertypes",parents},{"subtypes",children}}.dump()<<'\n';
  }
}
