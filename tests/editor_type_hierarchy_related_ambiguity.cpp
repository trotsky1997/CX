// SPDX-License-Identifier: Apache-2.0
#include "editor_type_hierarchy.hpp"
#include <cassert>
using namespace cx; using namespace cx::editor;
Json pos(int c){return {{"line",0},{"character",c}};}
Json span(int a,int b){return {{"start",pos(a)},{"end",pos(b)}};}
int main(){
  const string uri="file:///types.cpp",text="Base Other Child";
  const Json base={{"name","Base"},{"identity","base"},{"range",span(0,4)}};
  const Json other={{"name","Other"},{"identity","other"},{"range",span(5,10)}};
  const Json child={{"name","Child"},{"identity","child"},{"range",span(11,16)},
                    {"supertypes",Json::array({"base","other"})}};
  auto conflict=base; conflict["detail"]="conflicting observation";
  Session s;s.snapshot=3;s.documents[uri]={{"version",2},{"text",text}};
  s.provider_facts={{"snapshot",3},{"documents",{{uri,{{"version",2},{"sourceText",text},{"types",Json::array({base,conflict,other,child})}}}}}};
  const auto select=[&](int c){return lsp_type_hierarchy(s,"textDocument/prepareTypeHierarchy",{{"textDocument",{{"uri",uri}}},{"position",pos(c)}}).at(0);};
  const auto query=[&](const char* method,const Json& item){return lsp_type_hierarchy(s,method,{{"item",item}});};
  auto parents=query("typeHierarchy/supertypes",select(12));
  assert(parents.size()==1 && parents[0]["name"]=="Other");
  auto& types=s.provider_facts["documents"][uri]["types"];
  types[1]=base;
  parents=query("typeHierarchy/supertypes",select(12));
  assert(parents.size()==2 && parents[0]["name"]=="Base" && parents[1]["name"]=="Other");
  auto divergent=child;divergent["supertypes"]=Json::array({"other"});
  types.push_back(divergent);
  assert(query("typeHierarchy/subtypes",select(1)).empty());
  assert(query("typeHierarchy/subtypes",select(6)).empty());
  types[4]=child;
  const auto children=query("typeHierarchy/subtypes",select(1));
  assert(children.size()==1 && children[0]["name"]=="Child");
}
