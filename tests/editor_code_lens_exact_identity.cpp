// SPDX-License-Identifier: Apache-2.0
#include "editor_code_lens.hpp"
#include <cassert>
using namespace cx;
using namespace cx::editor;
Json span(int a,int b){return {{"start",{{"line",0},{"character",a}}},{"end",{{"line",0},{"character",b}}}};}
int main(){
    const string uri="file:///lens.cpp";
    Session s;s.snapshot=8;s.documents[uri]={{"version",3},{"text","abcdefghijk"}};
    auto symbol=[&](const string& id,int use){
        return Json{{"selectionRange",span(0,1)},{"identity",{{"provider","fixture"},{"id",id}}},
                    {"references",Json::array({{{"uri",uri},{"range",span(use,use+1)}}})}};
    };
    s.provider_facts={{"snapshot",8},{"documents",{{uri,{{"version",3},{"sourceText","abcdefghijk"},
        {"symbols",Json::array({symbol("a",3),symbol("b",5)})}}}}}};
    const Json params={{"textDocument",{{"uri",uri}}}};
    const auto eager=code_lenses(s,params);
    s.client_capabilities["experimental"]["cx"]["deferCodeLenses"]=true;
    const auto lazy=code_lenses(s,params);
    assert(lazy.size()==2 && lazy[0]["data"]["identity"]["id"]=="a" && lazy[1]["data"]["identity"]["id"]=="b");
    assert(resolve_code_lens(s,lazy[0])==eager[0] && resolve_code_lens(s,lazy[1])==eager[1]);
    auto& symbols=s.provider_facts["documents"][uri]["symbols"];
    symbols.push_back(symbol("a",7));
    bool ambiguous=false;try{resolve_code_lens(s,lazy[0]);}catch(const RpcFault& e){ambiguous=e.code==-32602;}
    assert(ambiguous && resolve_code_lens(s,lazy[1])==eager[1]);
    symbols.erase(symbols.end()-1); symbols.push_back(symbol("a",3));
    assert(resolve_code_lens(s,lazy[0])==eager[0]);
}
