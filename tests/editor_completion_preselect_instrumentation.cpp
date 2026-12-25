// SPDX-License-Identifier: Apache-2.0
#include "editor_completion_preselect_fixture.hpp"
#include <iostream>
using namespace preselect_fixture;
int main(){
    auto s=session();
    for(auto capability:{Json(nullptr),Json(false),Json("true"),Json(1),Json(true)}){
        const auto rows=project(s,capability);
        require(rows.size()==5,"instrument candidate count");
        Json values=Json::array(),evidence=Json::array();
        for(const auto& row:rows){
            const auto hint=row.value("preselect",Json(nullptr));values.push_back(hint);
            evidence.push_back({{"label",row.at("label")},{"preselect",hint},{"textEdit",row.at("textEdit")},
                {"sortText",row.value("sortText",Json(nullptr))}});
        }
        require(values==(capability==true?Json::array({true,false,nullptr,true,nullptr}):Json::array({nullptr,nullptr,nullptr,nullptr,nullptr})),"instrument explicit hint values");
        std::cout<<Json({{"capability",capability},{"rows",evidence}}).dump()<<'\n';
    }
}
