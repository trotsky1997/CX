// SPDX-License-Identifier: Apache-2.0
#include "editor_workspace_symbol_source_binding_fixture.hpp"
using namespace workspace_symbol_source_fixture;
int main(){
    auto s=session("exact");
    const auto eager=project(s,false),lazy=project(s,true);
    require(eager[0]["location"]==row["location"]&&lazy[0]["location"]==Json{{"uri",uri}},"negotiated location form");
    require(eager[0]["data"]==lazy[0]["data"]&&lazy[0]["data"]["identity"]==identity,"explicit identity changed");
    require(resolve(s,lazy[0])["result"]==eager[0],"exact lazy resolution");
    for(string state:{"missing-text","old-text","missing-snapshot","float-snapshot"}){
        auto unbound=session(state);
        require(project(unbound,true)==Json::array({row}),"unbound search became resolvable");
        require(resolve(unbound,lazy[0])==Json{{"error",-32802}},"unbound source resolved");
    }
    auto changed=lazy[0];changed["data"]["version"]=3.0;
    require(resolve(s,changed)==Json{{"error",-32802}},"floating resolution version accepted");
    changed=lazy[0];changed["data"]["snapshot"]=12.0;
    require(resolve(s,changed)==Json{{"error",-32802}},"floating resolution generation accepted");
}
