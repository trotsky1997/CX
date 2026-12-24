// SPDX-License-Identifier: Apache-2.0
#include <cx/analyzer/direct_return_alias_query.hpp>

#include <cassert>
#include <stdexcept>

namespace {
using Json = nlohmann::json;
using namespace cx::analyzer;

Json program() {
    const Json evidence{{"instruction", 91}, {"origin", {{"symbol", 7},
        {"kind", "parameter"}}}, {"nested", Json::array({{{"callee", 42},
        {"instruction", 12}}})}};
    const Json first{{"caller", 7}, {"callee", 42}, {"instruction", 91},
        {"evidence", evidence}};
    const Json second{{"caller", 7}, {"callee", 43}, {"instruction", 92}};
    const Json third{{"caller", 8}, {"callee", 42}, {"instruction", 91}};
    return Json{{"schema", "cxc.lowir-facts.v1"}, {"materialId", "m"}, {"reportId", "r"},
        {"functions", Json::array({
            {{"name", "first"}, {"symbol", 7}, {"directReturnAliases", Json::array({first, second})}},
            {{"name", "second"}, {"symbol", 8}, {"directReturnAliases", {
                {"status", "computed"}, {"rows", Json::array({third})}}}},
            {{"name", "missing"}, {"symbol", 9}}
        })}};
}

void test_projection() {
    Json source = program();
    const Json original = source;
    DirectReturnAliasQuery query(source);
    source["functions"] = Json::array();
    const Json result = query.query({{"reportId", "r"}, {"caller", 7},
                                    {"callee", 42}, {"instruction", 91}});
    assert(result.at("status") == "reported-subset");
    assert(result.at("functions").size() == 1);
    const auto& aliases = result.at("functions").at(0).at("directReturnAliases");
    assert(aliases.size() == 1);
    assert(aliases.at(0) == original.at("functions").at(0).at("directReturnAliases").at(0));
    assert(result.at("materialId") == "m");
    assert(result.at("sourceSpellingInferred") == false);

    const Json other = query.query({{"caller", 8}, {"callee", 42}, {"instruction", 91}});
    assert(other.at("functions").at(0).at("symbol") == 8);
    assert(other.at("functions").at(0).at("directReturnAliases").size() == 1);
    const Json no_match = query.query({{"caller", 7}, {"callee", 42}, {"instruction", 92}});
    assert(no_match.at("functions").at(0).at("directReturnAliases").empty());
}

void test_unknown_and_limits() {
    Json source = program();
    assert(direct_return_alias_query(source, {{"symbol", 9}}).at("status") == "unknown");
    assert(direct_return_alias_query(source, {{"reportId", "other"}}).at("status") == "unknown");
    assert(direct_return_alias_query(Json::object()).at("status") == "unknown");
    source["functions"][2]["directReturnAliases"] = {{"status", "unknown"}, {"rows", Json::array()}};
    assert(direct_return_alias_query(source, {{"symbol", 9}}).at("status") == "unknown");
    source["functions"][2]["directReturnAliases"] = Json::array();
    assert(direct_return_alias_query(source, {{"symbol", 9}}).at("status") == "reported-subset");
    const Json limited = direct_return_alias_query(source, Json::object(), {128, 1});
    assert(limited.at("status") == "partial");
    assert(limited.at("truncated") == true);
    source["functions"][0]["directReturnAliases"] = {{"status", "computed"},
        {"truncated", true}, {"rows", Json::array()}};
    assert(direct_return_alias_query(source, {{"symbol", 7}}).at("status") == "partial");
}

void test_invalid_filters() {
    bool rejected = false;
    try { direct_return_alias_query(program(), {{"instruction", -1}}); }
    catch (const std::invalid_argument&) { rejected = true; }
    assert(rejected);
    rejected = false;
    try { direct_return_alias_query(program(), {{"callee", "42"}}); }
    catch (const std::invalid_argument&) { rejected = true; }
    assert(rejected);
}
} // namespace

int main() {
    test_projection();
    test_unknown_and_limits();
    test_invalid_filters();
}
