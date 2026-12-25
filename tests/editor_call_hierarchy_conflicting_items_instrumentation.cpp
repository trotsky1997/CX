// SPDX-License-Identifier: Apache-2.0
#include "editor_call_hierarchy.hpp"
#include <iostream>
#include <stdexcept>
using namespace cx; using namespace cx::editor;
Json pos(int c){return {{"line",0},{"character",c}};}
Json span(int a,int b){return {{"start",pos(a)},{"end",pos(b)}};}
int main(){
  const string uri="file:///call.cpp",text="abcdefghijklmno";
  const Json a={{"symbolId","a"},{"name","a"},{"kind",12},{"range",span(0,6)},{"selectionRange",span(0,1)}};
  const Json b={{"symbolId","b"},{"name","b"},{"kind",12},{"range",span(6,10)},{"selectionRange",span(6,7)}};
  const Json c={{"symbolId","c"},{"name","c"},{"kind",12},{"range",span(10,15)},{"selectionRange",span(10,11)}};
  const Json calls=Json::array({{{"callerId","a"},{"calleeId","b"},{"range",span(2,3)}},
                               {{"callerId","a"},{"calleeId","c"},{"range",span(4,5)}}});
  Session s;s.snapshot=4;s.documents[uri]={{"uri",uri},{"version",2},{"text",text}};
  auto select=[&](int n){return native_call_hierarchy(s,"textDocument/prepareCallHierarchy",{{"textDocument",{{"uri",uri}}},{"position",pos(n)}});};
  Json initial;
  for(const string state:{"unique","equal","name_conflict","detail_conflict","tag_conflict","stale_conflict"}){
    Json symbols=Json::array({a,b,c});
    if(state!="unique"){
      auto row=b;
      if(state=="name_conflict")row["name"]="alternate";
      if(state=="detail_conflict")row["detail"]="alternate";
      if(state=="tag_conflict")row["deprecated"]=true;
      if(state=="stale_conflict"){row["name"]="alternate";row["version"]=1;}
      symbols.push_back(row);
    }
    s.provider_facts={{"snapshot",4},{"documents",{{uri,{{"version",2},{"sourceText",text},{"symbols",symbols},{"calls",calls}}}}}};
    const auto selected=select(6); if(state=="unique")initial=selected.at(0);
    const auto outgoing=native_call_hierarchy(s,"callHierarchy/outgoingCalls",{{"item",select(0).at(0)}});
    const auto incoming=native_call_hierarchy(s,"callHierarchy/incomingCalls",{{"item",initial}});
    const bool conflict=state=="name_conflict"||state=="detail_conflict"||state=="tag_conflict";
    if(selected.size()!=(conflict?0:1)||outgoing.size()!=(conflict?1:2)||incoming.size()!=(conflict?0:1))throw std::runtime_error("ambiguous callable observation behavior");
    if(conflict && outgoing.at(0).at("to").at("name")!="c")throw std::runtime_error("independent edge lost");
    if(!conflict && incoming.at(0).at("fromRanges")!=Json::array({span(2,3)}))throw std::runtime_error("exact call site lost");
    std::cout<<Json{{"state",state},{"prepared",selected},{"outgoing",outgoing},{"incoming",incoming}}.dump()<<'\n';
  }
}
