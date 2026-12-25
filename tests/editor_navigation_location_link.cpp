// SPDX-License-Identifier: Apache-2.0
#include "editor_navigation_location_link_fixture.hpp"
using namespace navigation_link_fixture;
int main(){
    for(string method:{"implementation","typeDefinition"}){
        auto valid=session("valid");
        require(request(valid,method,nullptr)==expected(method,false),"legacy location changed");
        require(request(valid,method,false)==expected(method,false)&&request(valid,method,"true")==expected(method,false),"unnegotiated link emitted");
        require(request(valid,method,true)==expected(method,true),"explicit selection link not retained");
    }
    for(string scope:{"missing","outside","conflict","mixed","duplicate"}){
        auto s=session(scope);
        require(request(s,"implementation",true)==expected("implementation",scope=="duplicate",scope=="mixed"),"invalid or conflicting/mixed selection projection");
        require(request(s,"typeDefinition",true)==expected("typeDefinition",true),"unrelated valid relation changed");
    }
    auto valid=session("valid");
    valid.client_capabilities["textDocument"]["implementation"]["linkSupport"]=true;
    require(request(valid,"typeDefinition",nullptr)==expected("typeDefinition",false),"capability leaked across methods");
}
