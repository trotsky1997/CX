// SPDX-License-Identifier: Apache-2.0
#include "editor_completion_explicit_format_fixture.hpp"
#include <iostream>
using namespace explicit_format_fixture;
int main(){
    for(auto suffix:{string(""),string("()")}){
        auto s=session("item"+suffix);
        for(auto capability:{Json(nullptr),Json(false),Json("true"),Json(true)}){
            const auto rows=project(s,capability);check(rows,capability==true&&suffix.empty());
            Json evidence=Json::array();
            for(const auto& row:rows)evidence.push_back({{"label",row.at("label")},{"format",row.at("insertTextFormat")},{"textEdit",row.at("textEdit")}});
            std::cout<<Json({{"suffix",suffix},{"snippetSupport",capability},{"rows",evidence}}).dump()<<'\n';
        }
    }
}
