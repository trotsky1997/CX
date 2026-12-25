// SPDX-License-Identifier: Apache-2.0
#include "editor_document_symbol_nested_report_fixture.hpp"
#include <iostream>
using namespace nested_symbol_fixture;
int main(){
    for(string mode:{"nested","matching","conflict","null-parent","stale-parent","missing-id","outside","duplicate","flat-child"}){
        auto s=session(mode);
        for(bool hierarchy:{false,true}){
            const auto result=projected(s,hierarchy);check(result,mode,hierarchy);
            std::cout<<Json({{"mode",mode},{"hierarchy",hierarchy},{"result",result}}).dump()<<'\n';
        }
    }
}
