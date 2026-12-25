// SPDX-License-Identifier: Apache-2.0
#include "editor_document_link_source_binding_fixture.hpp"
#include <iostream>
using namespace link_binding_fixture;
int main(){
    auto valid=session("exact");const auto valid_rows=query(valid).at("result");
    require(valid_rows.size()==2,"instrument valid rows");
    for(string state:{"exact","missing-text","old-text","missing-snapshot","float-snapshot"}){
        auto s=session(state);const auto observed=query(s);const auto resolved=resolve(s,valid_rows[1]);
        require(state=="exact"?observed["result"].size()==2&&resolved["result"]["target"]=="file:///workspace/deferred.hpp":
            observed["result"].empty()&&resolved==Json{{"error",-32802}},"instrument owner contract");
        std::cout<<Json({{"state",state},{"query",observed},{"resolve",resolved}}).dump()<<'\n';
    }
    auto bad=valid_rows[1];bad["data"]["snapshot"]=12.0;
    const auto reply=resolve(valid,bad);
    require(reply==Json{{"error",-32802}},"instrument float generation");
    std::cout<<Json({{"state","float-resolution"},{"resolve",reply}}).dump()<<'\n';
}
