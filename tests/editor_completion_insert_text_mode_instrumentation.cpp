// SPDX-License-Identifier: Apache-2.0
#include "editor_completion_insert_text_mode_fixture.hpp"
#include <iostream>
using namespace insert_mode_fixture;
int main(){
    auto s=session();
    const Json cases[]={nullptr,support(Json::array({1})),support(Json::array({2})),
        support(Json::array({1,2})),support(Json::array({1.0,2.0}))};
    const Json expected[]={Json::array({nullptr,nullptr,nullptr,nullptr}),Json::array({1,nullptr,nullptr,nullptr}),
        Json::array({nullptr,2,nullptr,nullptr}),Json::array({1,2,nullptr,nullptr}),Json::array({nullptr,nullptr,nullptr,nullptr})};
    for(std::size_t i=0;i<std::size(cases);++i){
        const auto rows=project(s,cases[i]);
        require(rows.size()==4,"instrument candidate count");
        Json modes=Json::array(),evidence=Json::array();
        for(const auto& row:rows){
            const auto mode=row.value("insertTextMode",Json(nullptr));modes.push_back(mode);
            evidence.push_back({{"label",row.at("label")},{"mode",mode},{"textEdit",row.at("textEdit")}});
        }
        require(modes==expected[i],"instrument negotiated modes");
        require(rows[0]["textEdit"]["newText"]=="itemLiteral(\n\tvalue\n)"&&rows[1]["textEdit"]["newText"]=="itemBlock({\n    value\n})","multiline bytes changed");
        std::cout<<Json({{"capability",cases[i]},{"rows",evidence}}).dump()<<'\n';
    }
}
