// SPDX-License-Identifier: Apache-2.0
#include "editor_completion_commit_characters_fixture.hpp"
#include <iostream>
using namespace commit_fixture;
int main() {
    auto s=session();
    for (auto capability : {Json(nullptr),Json(false),Json("true"),Json(true)}) {
        const auto rows=project(s,capability);
        require(rows.size()==3,"instrumented candidate count");
        Json states=Json::array();
        for (const auto& row:rows) states.push_back({{"label",row.at("label")},
            {"commitCharactersPresent",row.contains("commitCharacters")},
            {"commitCharacters",row.value("commitCharacters",Json(nullptr))},{"edit",row.at("textEdit")}});
        require(states[0]["commitCharactersPresent"]==(capability==true)&&states[1]["commitCharactersPresent"]==(capability==true)
            &&states[2]["commitCharactersPresent"]==false,"negotiated emission trace");
        if(capability==true) require(states[0]["commitCharacters"]==Json::array()&&states[1]["commitCharacters"]==Json::array({".","(",";","é"}),"trace value mismatch");
        std::cout<<Json({{"capability",capability},{"rows",states}}).dump()<<'\n';
    }
}
