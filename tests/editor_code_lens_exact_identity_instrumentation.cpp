// SPDX-License-Identifier: Apache-2.0
#include "editor_code_lens.hpp"
#include <iostream>
#include <stdexcept>
using namespace cx;
using namespace cx::editor;
Json span(int a,int b){return {{"start",{{"line",0},{"character",a}}},{"end",{{"line",0},{"character",b}}}};}
int main(){
    const string uri="file:///overloads.cpp";
    Session s;s.snapshot=4;s.documents[uri]={{"version",2},{"text","abcdefghijk"}};
    const Json params={{"textDocument",{{"uri",uri}}}};
    s.client_capabilities["experimental"]["cx"]["deferCodeLenses"]=true;
    auto symbol=[&](const string& id,int use){
        Json identity={{"provider","fixture"}};
        if(!id.empty())identity["id"]=id;
        return Json{{"selectionRange",span(0,1)},{"identity",identity},
                    {"references",Json::array({{{"uri",uri},{"range",span(use,use+1)}}})}};
    };
    for(const string state:{"different_ids","same_id_conflict","same_id_duplicate","legacy_conflict","legacy_single"}){
        Json symbols;
        if(state=="different_ids")symbols=Json::array({symbol("a",3),symbol("b",5)});
        if(state=="same_id_conflict")symbols=Json::array({symbol("a",3),symbol("a",5)});
        if(state=="same_id_duplicate")symbols=Json::array({symbol("a",3),symbol("a",3)});
        if(state=="legacy_conflict")symbols=Json::array({symbol("",3),symbol("",5)});
        if(state=="legacy_single")symbols=Json::array({symbol("",3)});
        s.provider_facts={{"snapshot",4},{"documents",{{uri,{{"version",2},{"sourceText","abcdefghijk"},{"symbols",symbols}}}}}};
        const auto lenses=code_lenses(s,params);
        Json outcomes=Json::array();
        for(std::size_t i=0;i<lenses.size();++i){
            Json outcome;
            try{outcome=resolve_code_lens(s,lenses.at(i));}catch(const RpcFault& e){outcome={{"error",e.code}};}
            if(state=="same_id_conflict"||state=="legacy_conflict"){
                if(outcome.value("error",0)!=-32602)throw std::runtime_error("ambiguous row resolved");
            }else{
                const auto expected=state=="different_ids" && i==1 ? span(5,6):span(3,4);
                if(outcome.at("command").at("arguments").at(2).at(0).at("range")!=expected)
                    throw std::runtime_error("wrong reference identity");
            }
            outcomes.push_back(outcome);
        }
        if(lenses.size()!=symbols.size())throw std::runtime_error("missing lens");
        std::cout<<Json{{"state",state},{"lenses",lenses},{"resolutions",outcomes}}.dump()<<'\n';
    }
}
