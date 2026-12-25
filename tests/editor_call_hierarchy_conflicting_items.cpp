// SPDX-License-Identifier: Apache-2.0
#include "editor_call_hierarchy.hpp"
#include <cassert>
using namespace cx; using namespace cx::editor;
Json pos(int c){return {{"line",0},{"character",c}};}
Json span(int a,int b){return {{"start",pos(a)},{"end",pos(b)}};}
int main(){
  const string uri="file:///call.cpp",text="abcdefghijklmno";
  const Json caller={{"symbolId","caller"},{"name","caller"},{"kind",12},{"range",span(0,6)},{"selectionRange",span(0,1)}};
  const Json callee={{"symbolId","callee"},{"name","callee"},{"kind",12},{"range",span(6,10)},{"selectionRange",span(6,7)}};
  const Json other={{"symbolId","other"},{"name","other"},{"kind",12},{"range",span(10,15)},{"selectionRange",span(10,11)}};
  const Json calls=Json::array({{{"callerId","caller"},{"calleeId","callee"},{"range",span(2,3)}},
                               {{"callerId","caller"},{"calleeId","other"},{"range",span(4,5)}}});
  Session s;s.snapshot=3;s.documents[uri]={{"uri",uri},{"version",2},{"text",text}};
  s.provider_facts={{"snapshot",3},{"documents",{{uri,{{"version",2},{"sourceText",text},
      {"symbols",Json::array({caller,callee,other})},{"calls",calls}}}}}};
  auto select=[&](int c){return native_call_hierarchy(s,"textDocument/prepareCallHierarchy",{{"textDocument",{{"uri",uri}}},{"position",pos(c)}});};
  auto out=[&](Json item){return native_call_hierarchy(s,"callHierarchy/outgoingCalls",{{"item",item}});};
  auto in=[&](Json item){return native_call_hierarchy(s,"callHierarchy/incomingCalls",{{"item",item}});};
  const auto first=select(0).at(0), initial=select(6).at(0);
  assert(out(first).size()==2 && in(initial).size()==1);
  auto& symbols=s.provider_facts["documents"][uri]["symbols"];
  for(const char* field:{"name","detail","deprecated","kind"}){
    Json conflict=callee;
    if(string(field)=="deprecated")conflict[field]=true;
    else if(string(field)=="kind")conflict[field]=6;
    else conflict[field]="different";
    symbols.push_back(conflict);
    assert(select(6).empty() && in(initial).empty());
    const auto result=out(first);
    assert(result.size()==1 && result[0]["to"]["name"]=="other");
    symbols.erase(symbols.end()-1);
  }
  symbols.push_back(callee);
  assert(select(6).size()==1 && out(first).size()==2 && in(initial).size()==1);
}
