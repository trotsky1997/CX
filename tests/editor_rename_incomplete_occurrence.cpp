// SPDX-License-Identifier: Apache-2.0
#include "editor_rename_incomplete_occurrence_fixture.hpp"
using namespace rename_incomplete_fixture;
int main(){
    for(string mode:{"valid","closed","stale","out-of-range","unmapped","duplicate","other-incomplete"}){
        auto s=session(mode);check(s,mode);
    }
}
