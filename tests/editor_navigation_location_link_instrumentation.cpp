// SPDX-License-Identifier: Apache-2.0
#include "editor_navigation_location_link_fixture.hpp"
#include <iostream>
using namespace navigation_link_fixture;
int main(){
    for(string scope:{"valid","missing","outside","conflict","mixed","duplicate"}){
        auto s=session(scope);
        for(string method:{"implementation","typeDefinition"}){
            for(auto capability:{Json(nullptr),Json(true)}){
                const auto result=request(s,method,capability);
                const bool links=capability==true&&(method=="typeDefinition"||scope=="valid"||scope=="duplicate");
                require(result==expected(method,links,method=="implementation"&&scope=="mixed"),"instrument representation mismatch");
                std::cout<<Json({{"scope",scope},{"method",method},{"linkSupport",capability},{"result",result}}).dump()<<'\n';
            }
        }
    }
}
