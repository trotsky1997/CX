// SPDX-License-Identifier: Apache-2.0
#include <cx/model.hpp>
#include <cassert>
#include <iostream>
#include <map>
#include <string>
#include <vector>
using namespace cx::model;
int main() {
    std::string bad = "a\xc3\xa9";
    bad += char(0xff);
    auto encoded = dump_json(bad);
    assert(!encoded && encoded.error().errors.size() == 1);
    const auto& issue = encoded.error().errors.front();
    assert(issue.type == "string_unicode" && issue.offset == 3 && issue.loc.empty());
    auto root_bad = validate<std::string>(cx::json::value(bad));
    assert(!root_bad && root_bad.error().errors[0].offset == 3);
    std::string truncated = "ok";
    truncated += char(0xe2);
    auto nested = dump_json(std::vector<std::string>{"valid", truncated});
    assert(!nested && nested.error().errors[0].type == "string_unicode");
    assert(nested.error().errors[0].loc == location({std::size_t(1)}));
    assert(nested.error().errors[0].offset == 2);
    std::string key = "not-a-key";
    key += char(0xff);
    auto dict = dump_json(std::map<std::string,int>{{key, 1}});
    assert(!dict && dict.error().errors[0].offset == 9);
    assert(dict.error().errors[0].loc.empty());
    assert(dict.error().json().find("not-a-key") == std::string::npos);
    auto valid = dump_json(std::string("a\xc3\xa9"));
    assert(valid);
    auto raw = validate_json<std::string>(std::string("\"") + bad + "\"");
    assert(!raw && raw.error().errors[0].type == "json_invalid");
    std::cout << "PASS typed model UTF-8 invalid scalar byte offsets and paths\n";
}
