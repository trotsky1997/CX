// SPDX-License-Identifier: Apache-2.0
#include <cx/regex.hpp>
#include <iostream>
#include <string_view>
int main() {
    auto pattern = cx::TextView::check(std::string_view(R"(([a-z]+)=([0-9]+))"));
    auto input = cx::TextView::check(std::string_view("alpha=12 beta=34"));
    if (!pattern || !input) return 1;
    auto regex = cx::Regex::compile(*pattern);
    if (!regex) return 1;
    auto matches = regex->find_all(*input);
    if (!matches) return 1;
    for (const auto& match : *matches)
        std::cout << input->utf8().substr(match.whole.begin, match.whole.end-match.whole.begin) << '\n';
    return 0;
}
