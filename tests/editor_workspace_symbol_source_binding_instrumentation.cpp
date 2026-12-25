// SPDX-License-Identifier: Apache-2.0
#include "editor_workspace_symbol_source_binding_fixture.hpp"
#include <iostream>
using namespace workspace_symbol_source_fixture;
int main(){
    auto exact=session("exact");const auto lazy=project(exact,true);
    require(lazy[0].contains("data"),"actual lazy data absent");
    for(string state:{"exact","missing-text","old-text","missing-snapshot","float-snapshot"}){
        auto s=session(state);auto found=project(s,true);auto resolved=resolve(s,lazy[0]);
        if(state=="exact")require(found==lazy&&resolved["result"]["location"]==row["location"],"instrument exact bound");
        else require(found==Json::array({row})&&resolved==Json{{"error",-32802}},"instrument detached source");
        std::cout<<Json({{"state",state},{"projected",found},{"resolved",resolved}}).dump()<<'\n';
    }
}
