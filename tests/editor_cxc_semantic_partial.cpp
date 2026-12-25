// SPDX-License-Identifier: Apache-2.0
#include "editor_semantic_range_tokens.hpp"
#include <cassert>
using namespace cx;using namespace cx::editor;
Json pos(int l,int c){return {{"line",l},{"character",c}};}
Json span(int l,int a,int b){return {{"start",pos(l,a)},{"end",pos(l,b)}};}
Json token(int a,int b,int type,int mods){return {{"range",span(0,a,b)},{"type",type},{"modifiers",mods}};}
int main(){
 const string uri="file:///native-color.cpp",text="abc def ghi";
 Session s;s.snapshot=8;s.local_provider=true;s.documents[uri]={{"version",3},{"text",text}};
 s.local_documents[uri]={{"version",3},{"text",text},{"semantic",Json::array({token(0,3,1,0),token(4,7,2,0),token(8,11,3,0)})}};
 const Json params={{"textDocument",{{"uri",uri}}},{"range",span(0,0,11)}};
 Json raw={{"format","cx-editor-facts/1"},{"provider","fixture"},{"snapshot",8},{"documents",{{uri,{{"version",3},{"sourceText",text},{"semanticCoverage","partial"},
     {"semantic",Json::array({token(0,3,5,1),token(0,3,5,1),token(4,7,4,0),token(4,7,5,0)})}}}}}};
 s.provider_facts=normalize_facts(raw);
 assert(s.provider_facts["documents"][uri]["semanticCoverage"]=="partial");
 assert(semantic_tokens_range(s,params)==Json::array({0,0,3,5,1,0,4,3,2,0,0,4,3,3,0}));
 s.local_documents[uri]["text"]="different";
 assert(semantic_tokens_range(s,params)==Json::array({0,0,3,5,1}));
 s.local_documents[uri]["text"]=text;
 s.provider_facts["documents"][uri]["semantic"]=Json::array();
 assert(semantic_tokens_range(s,params)==Json::array({0,0,3,1,0,0,4,3,2,0,0,4,3,3,0}));
 raw["documents"][uri].erase("semanticCoverage");raw["documents"][uri]["semantic"]=Json::array();
 s.provider_facts=normalize_facts(raw);assert(semantic_tokens_range(s,params).empty());
}
