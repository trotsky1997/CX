// SPDX-License-Identifier: Apache-2.0
#include "editor_navigation_exact_binding_fixture.hpp"
#include <limits>
using namespace exact_navigation_fixture;
int main(){
    for(string method:{"implementation","typeDefinition"}){
        auto valid=session();require(request(valid,method)==expected(method)&&request(valid,method,3)==expected(method),"exact current integer binding");
        require(request(valid,method,3.0)==Json{{"error",-32802}},"floating request version accepted");
        auto source=session(3.0,7);require(request(source,method)==Json{{"error",-32803}},"floating source binding accepted");
        auto target=session(3,7.0);require(request(target,method)==Json{{"error",-32803}},"floating target binding accepted");
        auto signed_mix=session(3u,7u);require(request(signed_mix,method)==expected(method),"equivalent representable integer forms rejected");
        auto overflow=session(3, std::numeric_limits<std::uint64_t>::max());overflow.documents[b]["version"]=-1;
        require(request(overflow,method)==Json{{"error",-32803}},"unrepresentable unsigned version aliased negative");
        auto direct=valid.provider_facts.at("implementationNavigation");direct["snapshot"]=12.0;
        auto projection=resolve_navigation_targets(valid.documents,direct,12,a,pos(3),method);
        require(!projection.complete&&projection.locations.empty(),"floating snapshot accepted directly");
        direct["snapshot"]=12u;
        projection=resolve_navigation_targets(valid.documents,direct,12,a,pos(3),method);
        require(projection.complete&&projection.locations.size()==1,"valid snapshot rejected");
    }
}
