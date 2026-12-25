// SPDX-License-Identifier: Apache-2.0
#include "editor_workspace_diagnostic_checkpoints_fixture.hpp"
#include <iostream>
using namespace workspace_progress_fixture;
int main(){
    for(string stage:{"before","begin","partial","report","none"}){
        auto s=session();const auto old=s.workspace_diagnostic_results;const auto old_facts=s.facts;
        const auto result=run(s,stage);
        const auto sequence=kinds(result);
        require(stage=="none"?!result.contains("error"):result.at("error")==-32800,"instrument cancellation status");
        if(stage=="begin")require(sequence==Json::array({"begin","end"})&&s.facts==old_facts,"instrument early cancellation");
        if(stage=="partial")require(sequence==Json::array({"begin","partial","end"}),"instrument partial cancellation");
        if(stage!="none")require(s.workspace_diagnostic_results==old,"instrument cache rollback");
        std::cout<<Json({{"cancelOn",stage},{"observed",result},
            {"cacheCommitted",s.workspace_diagnostic_results!=old},{"providerFactsChanged",s.facts!=old_facts}}).dump()<<'\n';
    }
}
