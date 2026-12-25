// SPDX-License-Identifier: Apache-2.0
#include <cx/regex.hpp>
#include <cassert>
#include <iostream>
int main() {
    using namespace cx;
    auto t=[](std::string_view s){return *TextView::check(s);};
    std::string input="é42=x 7"; auto names=NamedRegex::compile(t("(?<id>[0-9]+)(?:=(?<tag>x))?")); assert(names);
    std::string fmt="$<tag>:${1}:$$"; auto replacement=ReplacementTemplate::compile(t(fmt), &*names);
    assert(replacement); fmt.clear();
    auto expanded=replace_template(names->positional(),t(input),*replacement);
    std::vector<std::size_t> visited;
    auto seen=regex_replace_callback(names->positional(),t(input),[&](TextView v,const std::vector<TextView>& caps)
        -> Result<std::string,std::string> {
        visited.push_back(static_cast<std::size_t>(v.utf8().data()-input.data()));
        if(caps.at(2).utf8().empty()) return std::unexpected(std::string("missing tag"));
        return std::string(caps.at(1).utf8());
    });
    input.clear();
    assert(expanded && *expanded=="éx:42:$ :7:$");
    assert(!seen && seen.error().kind==RegexReplaceCallbackError::Kind::callback_error &&
           seen.error().callback_error=="missing tag" && (visited==std::vector<std::size_t>{2,7}));
    std::cout<<"callbacks="<<visited[0]<<','<<visited[1]<<" error="<<seen.error().callback_error<<" expanded="<<*expanded<<'\n';
}
