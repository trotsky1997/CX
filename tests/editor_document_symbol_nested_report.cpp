// SPDX-License-Identifier: Apache-2.0
#include "editor_document_symbol_nested_report_fixture.hpp"
using namespace nested_symbol_fixture;
int main(){
    for(string mode:{"nested","matching","conflict","null-parent","stale-parent","missing-id","outside","duplicate","flat-child"}){
        auto s=session(mode);
        check(projected(s,true),mode,true);check(projected(s,false),mode,false);
    }
    auto s=session("nested");s.documents[uri]["text"]="unrelated";
    require(projected(s,true).empty(),"stale buffer hierarchy");
}
