// SPDX-License-Identifier: Apache-2.0
#include <cx/regex.hpp>
#include <cassert>
#include <iostream>
int main() {
    using namespace cx;
    const std::string input="éabab-ab";
    auto digits=LinearRegex::compile(R"(\d{2,3})"); assert(digits);
    auto decimal=digits->search("v42!");assert(decimal && *decimal && (**decimal).begin==1 && (**decimal).end==3);
    auto pattern=LinearRegex::compile("(ab)+"); assert(pattern); auto matches=linear_regex_find_all(*pattern,input);
    assert(matches && matches->size()==2);
    assert((*matches)[0].begin==2 && (*matches)[0].end==6 && (*matches)[1].begin==7 && (*matches)[1].end==9);
    auto parts=linear_regex_split(*pattern,input); assert(parts && (*parts==std::vector<std::string>{"é","-",""}));
    auto replaced=linear_regex_replace(*pattern,input,{"#",true}); assert(replaced && *replaced=="é#abab-#ab");
    auto empty=LinearRegex::compile("a{0}");assert(empty);
    auto starts=linear_regex_find_all(*empty,input); assert(starts && starts->size()==input.size()+1);
    LinearRegexOptions limited;limited.max_steps=1;auto bounded=LinearRegex::compile("(ab)+",limited);assert(bounded);
    auto error=bounded->search(input);assert(!error && error.error().code==LinearRegexErrorCode::step_limit);
    std::cout<<"ranges="<<(*matches)[0].begin<<':'<<(*matches)[0].end<<','<<(*matches)[1].begin<<':'<<(*matches)[1].end
             <<" byte_starts="<<starts->size()<<" replaced="<<*replaced<<" step_limit=1\n";
}
