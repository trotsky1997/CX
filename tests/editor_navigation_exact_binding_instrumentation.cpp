// SPDX-License-Identifier: Apache-2.0
#include "editor_navigation_exact_binding_fixture.hpp"
#include <iostream>
using namespace exact_navigation_fixture;
int main(){
    for(string method:{"implementation","typeDefinition"}){
        for(auto state:{"exact","float-source","float-target","float-request","stale-text"}){
            auto s=session(string(state)=="float-source"?Json(3.0):Json(3),string(state)=="float-target"?Json(7.0):Json(7));
            if(string(state)=="stale-text")s.documents[b]["text"]="different";
            const auto result=request(s,method,string(state)=="float-request"?Json(3.0):Json(nullptr));
            require(result==(string(state)=="exact"?expected(method):Json{{"error",string(state)=="float-request"?-32802:-32803}}),"instrument result mismatch");
            std::cout<<Json({{"method",method},{"state",state},{"response",result}}).dump()<<'\n';
        }
    }
}
