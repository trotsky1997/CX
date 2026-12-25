// SPDX-License-Identifier: Apache-2.0
#include <cx/regex/named.hpp>
#include <cassert>
#include <iostream>
#include <string>
#include <vector>

int main() {
    using namespace cx;
    std::string source="(?<id>[0-9]+)(?:=(?<tail>x))?", input="é42=x 7";
    auto pattern=NamedRegex::compile(*TextView::check(source)); assert(pattern);
    source.assign(source.size(),'!');
    const auto view=*TextView::check(input);
    auto matches=pattern->find_all(view); assert(matches);
    std::vector<std::size_t> starts; unsigned tails=0;
    for (const auto& match : *matches) {
        const auto id=pattern->capture(match,"id"); assert(id);
        starts.push_back(id->begin); tails+=pattern->capture(match,"tail").has_value();
    }
    auto out=pattern->replace(view,*TextView::check("${id}=$<tail>"));
    auto parts=pattern->split(view); input.assign(input.size(),'!');
    assert((starts==std::vector<std::size_t>{2,7}) && tails==1 && out && *out=="é42=x 7=");
    assert(parts && (*parts==std::vector<std::string>{"é"," ",""}));
    auto empty=NamedRegex::compile(*TextView::check("(?<word>x*)")); assert(empty);
    auto utf=*TextView::check("é"); auto zero=empty->find_all(utf); auto split=empty->split(utf);
    auto joined=empty->replace(utf,*TextView::check(".")); assert(joined && *joined==".é.");
    assert(zero && zero->size()==2 && zero->back().whole.begin==2);
    assert(split && (*split==std::vector<std::string>{"","é",""}));
    std::cout<<"id_offsets="<<starts[0]<<','<<starts[1]<<" optional="<<tails<<" result="<<*out<<'\n';
}
