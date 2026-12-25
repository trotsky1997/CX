// SPDX-License-Identifier: Apache-2.0
#include "editor_completion_explicit_format_fixture.hpp"
using namespace explicit_format_fixture;
int main(){
    auto s=session();
    check(project(s,nullptr),false);check(project(s,false),false);
    check(project(s,"true"),false);check(project(s,true),true);
    s.client_capabilities["textDocument"]["completion"]["completionItem"]["resolveSupport"]={{"properties",Json::array({"detail","insertTextFormat"})}};
    auto rows=project(s,true);defer_completion_metadata(s,rows);
    auto plain=by_label(rows,"itemPlain");
    require(!plain.contains("detail")&&plain["insertTextFormat"]==1,"explicit format deferred");
    auto resolved=resolve_completion_item(s,plain);
    require(resolved["detail"]=="plain detail"&&resolved["insertTextFormat"]==1&&resolved["textEdit"]==plain["textEdit"],"resolve changed format");
    auto existing=session("item()");
    check(project(existing,true),false); // actual existing call requires plain fallback.
}
