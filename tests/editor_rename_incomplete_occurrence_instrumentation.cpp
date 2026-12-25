// SPDX-License-Identifier: Apache-2.0
#include "editor_rename_incomplete_occurrence_fixture.hpp"
#include <iostream>
using namespace rename_incomplete_fixture;
int main(){
    for(string mode:{"valid","closed","stale","out-of-range","unmapped","duplicate","other-incomplete"}){
        auto s=session(mode);
        auto p=prepared(s),r=renamed(s),h=highlights(s);
        require(h.size()==1&&p.is_null()==!valid(mode)&&r.is_null()==!valid(mode),"instrument partial rename contract");
        if(valid(mode))require(r["documentChanges"].size()==2,"instrument exact cross-doc edits");
        std::cout<<Json({{"scope",mode},{"prepare",p},{"rename",r},{"highlight",h}}).dump()<<'\n';
    }
}
