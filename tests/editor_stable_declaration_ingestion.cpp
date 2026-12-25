// SPDX-License-Identifier: Apache-2.0
#include "editor_stable_declaration.hpp"
#include <cassert>
using namespace cx;using namespace cx::editor;
Json pos(int c){return {{"line",0},{"character",c}};}
Json span(int a,int b){return {{"start",pos(a)},{"end",pos(b)}};}
int main(){
 const string uri="file:///use.cpp",target="file:///decl.cpp",text="use",target_text="decl here";
 const Json location={{"uri",target},{"range",span(0,4)},{"version",8},{"sourceText",target_text}};
 const Json def={{"uri",target},{"range",span(5,9)}};
 const Json symbol={{"name","use"},{"range",span(0,3)},{"identity",{{"provider","fixture"},{"id","one"}}},
   {"definition",def},{"declaration",Json::array({location,location})}};
 const Json raw={{"format","cx-editor-facts/1"},{"provider","fixture"},{"snapshot",5},{"documents",{{uri,{{"version",3},{"sourceText",text},{"symbols",Json::array({symbol})}}}}}};
 Session s;s.snapshot=5;s.documents[uri]={{"version",3},{"text",text}};
 s.documents[target]={{"version",8},{"text",target_text}};
 s.facts=normalize_facts(raw);
 const auto& row=s.facts["documents"][uri]["symbols"][0];
 assert(row.at("declaration")==Json::array({location,location}) && row.at("definition")==def);
 const Json params={{"textDocument",{{"uri",uri}}},{"position",pos(1)}};
 const auto result=explicit_stable_declaration_locations(s,params);
 assert(result && *result==Json::array({{{"uri",target},{"range",span(0,4)}}}));
 s.documents[target]["version"]=9;
 assert(explicit_stable_declaration_locations(s,params)->empty());
 s.documents[target]["version"]=8;s.documents[target]["text"]="different";
 assert(explicit_stable_declaration_locations(s,params)->empty());
 s.documents[target]["text"]=target_text;s.documents[uri]["text"]="new";
 assert(explicit_stable_declaration_locations(s,params)->empty());
 s.documents[uri]["text"]=text;s.documents.erase(target);
 assert(explicit_stable_declaration_locations(s,params)->empty());
 auto legacy=raw;legacy["documents"][uri]["symbols"][0]["declaration"]=def;
 s.facts=normalize_facts(legacy);
 assert(explicit_stable_declaration_locations(s,params)==Json::array({def}));
 legacy["documents"][uri]["symbols"][0].erase("declaration");
 s.facts=normalize_facts(legacy);
 assert(!explicit_stable_declaration_locations(s,params));
}
