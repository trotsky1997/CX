// SPDX-License-Identifier: Apache-2.0
#include "cxfmt_joined_operator.hpp"
using cx::fmt::detail::joined_operator;
// The original 24 literal token spellings, retained as a flat independent
// oracle, never derived from the replacement's branching structure.
constexpr char oracle[]="++" "--" "->" "::" "&&" "||" "<<" ">>" "<=" ">=" "==" "!="
                        "+=" "-=" "*=" "/=" "%=" "&=" "|=" "^=" "/*" "//" "##" ".*";
static_assert(sizeof(oracle)==49);
static_assert(joined_operator('+','+'));
static_assert(joined_operator('/','*'));
static_assert(joined_operator('/','/'));
static_assert(joined_operator('#','#'));
static_assert(joined_operator('.','*'));
static_assert(!joined_operator('\0','+'));
static_assert(!joined_operator('>','-'));
static_assert(!joined_operator('a','b'));
int main(){
    unsigned pairs=0,positive=0;
    for(unsigned i=0;i<256;++i){
        for(unsigned j=0;j<256;++j){
            const char a=static_cast<char>(i),b=static_cast<char>(j);
            if(static_cast<unsigned char>(a)!=i||static_cast<unsigned char>(b)!=j)return 1;
            bool expected=false;
            for(unsigned k=0;k<48;k+=2){
                if(a==oracle[k]&&b==oracle[k+1]){expected=true;break;}
            }
            if(joined_operator(a,b)!=expected)return 2;
            if(expected)++positive;
            ++pairs;
        }
    }
    if(pairs!=65536||positive!=24)return 3;
    return 42;
}
