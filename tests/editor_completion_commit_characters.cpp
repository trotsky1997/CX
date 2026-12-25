// SPDX-License-Identifier: Apache-2.0
#include "editor_completion_commit_characters_fixture.hpp"
using namespace commit_fixture;
int main() {
    auto s=session();
    auto absent=project(s,nullptr); auto enabled=project(s,true);
    require(absent.size()==3&&enabled.size()==3,"candidate count changed");
    require(enabled[0].at("commitCharacters")==Json::array(),"explicit empty set lost");
    require(enabled[1].at("commitCharacters")==Json::array({".","(",";","é"}),"character filtering/order");
    require(!enabled[2].contains("commitCharacters"),"nonarray accepted");
    for (auto i=0u;i<absent.size();++i) {
        require(!absent[i].contains("commitCharacters"),"unnegotiated characters");
        auto row=enabled[i];row.erase("commitCharacters");
        require(row==absent[i],"candidate changed beyond negotiated metadata");
    }
    require(project(s,false)==absent&&project(s,"true")==absent,"nontrue capability accepted");
    s.client_capabilities["textDocument"]["completion"]["completionItem"]["resolveSupport"]={{"properties",Json::array({"detail","commitCharacters"})}};
    auto deferred=project(s,true);defer_completion_metadata(s,deferred);
    require(!deferred[1].contains("detail")&&deferred[1]["commitCharacters"]==enabled[1]["commitCharacters"],"needed characters deferred");
    auto resolved=resolve_completion_item(s,deferred[1]);
    require(resolved["detail"]=="typed member"&&resolved["commitCharacters"]==enabled[1]["commitCharacters"],"resolve changed character set");
}
