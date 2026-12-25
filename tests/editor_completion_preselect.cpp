// SPDX-License-Identifier: Apache-2.0
#include "editor_completion_preselect_fixture.hpp"
using namespace preselect_fixture;
int main(){
    auto s=session(); const auto legacy=project(s,nullptr); const auto rich=project(s,true);
    require(legacy.size()==5&&rich.size()==5,"candidate count changed");
    require(rich[0]["preselect"]==true&&rich[1]["preselect"]==false&&
        !rich[2].contains("preselect")&&rich[3]["preselect"]==true&&!rich[4].contains("preselect"),"incorrect explicit preselect values");
    for(auto i=0u;i<rich.size();++i){
        auto row=rich[i];row.erase("preselect");
        require(row==legacy[i],"preselect changed row identity/edit/sort/order");
    }
    require(project(s,false)==legacy&&project(s,"true")==legacy&&project(s,1)==legacy,"unsupported capability accepted");
    s.client_capabilities["textDocument"]["completion"]["completionItem"]["resolveSupport"]={{"properties",Json::array({"detail","preselect"})}};
    auto rows=project(s,true);defer_completion_metadata(s,rows);
    require(!rows[1].contains("detail")&&rows[1]["preselect"]==false,"preselect incorrectly deferred");
    const auto resolved=resolve_completion_item(s,rows[1]);
    require(resolved["detail"]=="block detail"&&resolved["preselect"]==false&&resolved["textEdit"]==rows[1]["textEdit"],"resolve altered preselect or text");
}
