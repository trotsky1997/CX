// SPDX-License-Identifier: Apache-2.0
#include "editor_stable_declaration.hpp"
#include <iostream>
#include <stdexcept>
using namespace cx;using namespace cx::editor;
Json pos(int c){return {{"line",0},{"character",c}};}
Json span(int a,int b){return {{"start",pos(a)},{"end",pos(b)}};}
int main(){
 const string uri="file:///uses.cpp",target="file:///decls.cpp",text="use",target_text="\xf0\x9f\x98\x80 x";
 const Json actual={{"uri",target},{"range",span(3,4)},{"version",4},{"sourceText",target_text}};
 const Json symbol={{"name","use"},{"range",span(0,3)},{"identity",{{"provider","fixture"},{"id","one"}}},
   {"definition",{{"uri",target},{"range",span(0,2)}}},{"declaration",actual}};
 const Json base={{"format","cx-editor-facts/1"},{"provider","fixture"},{"snapshot",8},
   {"documents",{{uri,{{"version",2},{"sourceText",text},{"symbols",Json::array({symbol})}}}}}};
 Session s;s.snapshot=8;s.documents[uri]={{"version",2},{"text",text}};
 const Json params={{"textDocument",{{"uri",uri}}},{"position",pos(1)}};
 for(const string state:{"bound","stale_version","wrong_source","split_surrogate","ambiguous_identity","closed","rebound"}){
    auto raw=base;
    s.documents[target]={{"version",4},{"text",target_text}};
    auto& syms=raw["documents"][uri]["symbols"];
    if(state=="stale_version")s.documents[target]["version"]=5;
    if(state=="wrong_source")s.documents[target]["text"]="different";
    if(state=="split_surrogate")syms[0]["declaration"]["range"]=span(1,2);
    if(state=="ambiguous_identity"){auto row=symbol;row["identity"]["id"]="other";syms.push_back(row);}
    if(state=="closed")s.documents.erase(target);
    s.facts=normalize_facts(raw);
    const auto result=explicit_stable_declaration_locations(s,params);
    const bool bound=state=="bound"||state=="rebound";
    const Json expected=bound?Json::array({{{"uri",target},{"range",span(3,4)}}}):Json::array();
    if(!result||*result!=expected)throw std::runtime_error("explicit declaration target mismatch");
    std::cout<<Json{{"state",state},{"normalizedDeclaration",s.facts["documents"][uri]["symbols"][0]["declaration"]},
        {"independentDefinition",s.facts["documents"][uri]["symbols"][0]["definition"]},{"locations",*result}}.dump()<<'\n';
 }
}
