// SPDX-License-Identifier: Apache-2.0
#include "editor_semantic_range_tokens.hpp"
#include <iostream>
#include <stdexcept>
using namespace cx;using namespace cx::editor;
Json pos(int l,int c){return {{"line",l},{"character",c}};}
Json span(int l,int a,int b){return {{"start",pos(l,a)},{"end",pos(l,b)}};}
int main(){
 const string uri="file:///tokens.cpp", text="\xf0\x9f\x98\x80 alpha\r\nbeta";
 const Json a={{"range",span(0,3,8)},{"type",5},{"modifiers",1}};
 const Json b={{"range",span(1,0,4)},{"type",1},{"modifiers",2}};
 Session s;s.snapshot=3;s.documents[uri]={{"text",text},{"version",7}};
 const Json whole={{"textDocument",{{"uri",uri}}},{"range",{{"start",pos(0,0)},{"end",pos(1,4)}}}};
 const Json clip={{"textDocument",{{"uri",uri}}},{"range",{{"start",pos(0,4)},{"end",pos(1,2)}}}};
 const Json full_expected=Json::array({0,3,5,5,1,1,0,4,1,2});
 for(const string state:{"bound","empty","stale_text","stale_version","missing_semantic","rebound"}){
   Json doc={{"sourceText",text},{"version",7},{"semantic",Json::array({a,b})}};
   if(state=="empty")doc["semantic"]=Json::array();
   if(state=="stale_text")doc["sourceText"]="\xf0\x9f\x98\x80 gamma\r\nbeta";
   if(state=="stale_version")doc["version"]=6;
   if(state=="missing_semantic")doc.erase("semantic");
   s.provider_facts=normalize_facts({{"format","cx-editor-facts/1"},{"provider","fixture"},{"snapshot",3},{"documents",{{uri,doc}}}});
   const auto full=semantic_tokens_range(s,whole), ranged=semantic_tokens_range(s,clip);
   const bool bound=state=="bound"||state=="rebound";
   if(bound?(full!=full_expected||ranged!=Json::array({0,4,4,5,1,1,0,2,1,2})):(!full.empty()||!ranged.empty()))
     throw std::runtime_error("wrong semantic projection");
   const auto& normalized=s.provider_facts.at("documents").at(uri);
   if(normalized.contains("semantic")!=(state!="missing_semantic"))throw std::runtime_error("semantic absence distinction lost");
   const auto cached=s.semantic_tokens.full(uri,7,3,full);
   std::cout<<Json{{"state",state},{"normalized",normalized.value("semantic",Json{})},{"full",cached},{"range",ranged}}.dump()<<'\n';
 }
}
