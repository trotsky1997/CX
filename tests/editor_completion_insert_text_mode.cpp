// SPDX-License-Identifier: Apache-2.0
#include "editor_completion_insert_text_mode_fixture.hpp"
using namespace insert_mode_fixture;
int main() {
    auto s=session();
    const auto legacy=project(s,nullptr);
    require(legacy.size()==4,"expected candidates");
    const auto modes=project(s,support(Json::array({1,2})));
    require(modes.size()==4&&modes[0]["insertTextMode"]==1&&modes[1]["insertTextMode"]==2,"negotiated modes lost");
    require(!modes[2].contains("insertTextMode")&&!modes[3].contains("insertTextMode"),"invalid mode accepted");
    for(auto i=0u;i<modes.size();++i){
        auto row=modes[i];row.erase("insertTextMode");
        require(row==legacy[i],"indentation metadata altered actual text or edit");
    }
    const auto only1=project(s,support(Json::array({1})));
    require(only1[0]["insertTextMode"]==1&&!only1[1].contains("insertTextMode"),"subset1 not respected");
    const auto only2=project(s,support(Json::array({2})));
    require(!only2[0].contains("insertTextMode")&&only2[1]["insertTextMode"]==2,"subset2 not respected");
    require(project(s,support(Json::array({1.0,2.0,"2",true})))==legacy,"noninteger modes negotiated");
    require(project(s,true)==legacy&&project(s,support("2"))==legacy,"invalid capability accepted");
    s.client_capabilities["textDocument"]["completion"]["completionItem"]["resolveSupport"]={{"properties",Json::array({"detail","insertTextMode"})}};
    auto rows=project(s,support(Json::array({1,2})));defer_completion_metadata(s,rows);
    require(!rows[1].contains("detail")&&rows[1]["insertTextMode"]==2,"insertion mode deferred");
    const auto resolved=resolve_completion_item(s,rows[1]);
    require(resolved["detail"]=="block detail"&&resolved["insertTextMode"]==2&&resolved["textEdit"]==rows[1]["textEdit"],"resolve altered mode or text");
}
