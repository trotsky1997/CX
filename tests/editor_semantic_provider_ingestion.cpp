// SPDX-License-Identifier: Apache-2.0
#include "editor_semantic_range_tokens.hpp"
#include <cassert>
using namespace cx;using namespace cx::editor;
Json pos(int l,int c){return {{"line",l},{"character",c}};}
Json span(int l,int a,int b){return {{"start",pos(l,a)},{"end",pos(l,b)}};}
int main(){
 const string uri="file:///semantic.cpp", text="\xf0\x9f\x98\x80 item\r\nend";
 const Json token={{"range",span(0,3,7)},{"type",5},{"modifiers",4}};
 Json raw={{"format","cx-editor-facts/1"},{"provider","fixture"},{"snapshot",9},{"documents",{{uri,{{"sourceText",text},{"version",2},{"semantic",Json::array({token})}}}}}};
 Session s;s.snapshot=9;s.documents[uri]={{"text",text},{"version",2}};
 s.provider_facts=normalize_facts(raw);
 const Json params={{"textDocument",{{"uri",uri}}},{"range",{{"start",pos(0,0)},{"end",pos(1,3)}}}};
 assert(s.provider_facts["documents"][uri]["semantic"]==Json::array({token}));
 assert(semantic_tokens_range(s,params)==Json::array({0,3,4,5,4}));
 auto invalid=[&](Json bad){bool rejected=false;try{normalize_facts(bad);}catch(const std::exception&){rejected=true;} assert(rejected);};
 for(const char* key:{"sourceText","version"}){auto bad=raw;bad["documents"][uri].erase(key);invalid(bad);}
 for(const auto& item:Json::array({12,-1,5.0})){auto bad=raw;bad["documents"][uri]["semantic"][0]["type"]=item;invalid(bad);}
 for(const auto& item:Json::array({8,-1,4.0})){auto bad=raw;bad["documents"][uri]["semantic"][0]["modifiers"]=item;invalid(bad);}
 for(auto range:{span(0,1,4),span(0,3,30),span(0,3,3)}){auto bad=raw;bad["documents"][uri]["semantic"][0]["range"]=range;invalid(bad);}
 auto bad=raw;bad["documents"]["file://localhost/semantic.cpp"]={{"version",3}};invalid(bad);
 s.provider_facts["documents"][uri]["semantic"]=Json::array();
 assert(semantic_tokens_range(s,params).empty());
}
