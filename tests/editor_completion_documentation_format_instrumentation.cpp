// SPDX-License-Identifier: Apache-2.0
#include "editor_completion_documentation_format_fixture.hpp"
#include <iostream>
using namespace completion_docs_fixture;
int main(){
    auto s=session();
    s.client_capabilities["textDocument"]["completion"]["completionItem"]["resolveSupport"]={{"properties",Json::array({"detail","documentation"})}};
    for(auto formats:{Json(nullptr),Json::array({"markdown","plaintext"}),Json::array({"plaintext"}),Json::array({"markdown"}),Json("markdown")}){
        const auto eager=project(s,formats);auto rows=eager;defer_completion_metadata(s,rows);
        require(rows.size()==5,"instrument candidate count");
        Json evidence=Json::array();
        for(auto i=0u;i<rows.size();++i){
            auto resolved=resolve_completion_item(s,rows[i]);
            require(resolved==eager[i],"trace resolved docs mismatch");
            evidence.push_back({{"label",rows[i].at("label")},{"eager",eager[i].value("documentation",Json(nullptr))},
                {"deferred",rows[i].value("documentation",Json(nullptr))},{"resolved",resolved.value("documentation",Json(nullptr))}});
        }
        require(doc_values(eager)[2]=="legacy string"&&doc_values(eager)[3].is_null()&&doc_values(eager)[4].is_null(),"trace legacy/malformed docs");
        std::cout<<Json({{"formats",formats},{"rows",evidence}}).dump()<<'\n';
    }
}
