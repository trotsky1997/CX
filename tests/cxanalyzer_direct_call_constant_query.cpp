// SPDX-License-Identifier: Apache-2.0
#include <cx/analyzer/direct_call_constant_query.hpp>

#include <cassert>
#include <cstdint>
#include <limits>
#include <stdexcept>

namespace {
using Json = nlohmann::json;
using namespace cx::analyzer;

Json program(const char* id, Json rows) {
    return Json{{"factsSchema", "cxc.lowir-facts.v1"}, {"materialId", id},
                {"directCallConstants", std::move(rows)}};
}

void expect_invalid(const Json& report, const Json& filters) {
    bool threw = false;
    try { (void)direct_call_constant_query(report, filters); }
    catch (const std::invalid_argument&) { threw = true; }
    assert(threw);
}

void test_program_scope_and_values() {
    const Json first{{"caller", 1}, {"callee", 2}, {"instruction", 3},
                     {"ordinal", 0}, {"state", "constant"},
                     {"value", "18446744073709551615"}};
    const Json unknown{{"caller", 1}, {"callee", 2}, {"instruction", 4},
                       {"ordinal", 1}, {"state", "unknown"}, {"value", nullptr}};
    Json a = program("a", Json::array({first, unknown}));
    Json other = first;
    other["value"] = 42;
    Json b = program("b", Json::array({other}));
    DirectCallConstantQuery query_a(a), query_b(b);
    a["directCallConstants"] = Json::array();
    const Json filters{{"caller", 1}, {"callee", 2}, {"instruction", 3}, {"ordinal", 0}};
    assert(query_a.query(filters).at("rows") == Json::array({first}));
    assert(query_b.query(filters).at("rows") == Json::array({other}));
    assert(query_a.query(Json{{"materialId", "b"}}).at("status") == "unknown");
    assert(query_a.query(Json{{"instruction", 4}}).at("rows") == Json::array({unknown}));
    assert(query_a.query().at("rows") == Json::array({first, unknown}));
}

void test_filters_and_bounds() {
    const Json row{{"caller", 1}, {"callee", 2}, {"instruction", 3}, {"ordinal", 0}};
    const Json report = program("a", Json::array({row, row}));
    for (const char* key : {"caller", "callee", "instruction", "ordinal"}) {
        assert(direct_call_constant_query(report, Json{{key, 99}}).at("rows").empty());
        expect_invalid(report, Json{{key, "1"}});
        expect_invalid(report, Json{{key, -1}});
        expect_invalid(report, Json{{key, 1.0}});
        expect_invalid(report, Json{{key, true}});
        expect_invalid(report, Json{{key, nullptr}});
    }
    expect_invalid(report, Json::array());
    expect_invalid(report, Json{{"materialId", 1}});
    const auto limited = direct_call_constant_query(report, Json::object(), {1});
    assert(limited.at("rows") == Json::array({row}));
    assert(limited.at("truncated") == true);
    assert(limited.at("status") == "partial");
    assert(direct_call_constant_query(report, Json::object(), {0}).at("truncated") == true);
    assert(direct_call_constant_query(report, Json{{"caller", 99}}, {0}).at("truncated") == false);
    assert(direct_call_constant_query(report, Json::object(), {2}).at("truncated") == false);
    const auto max_id = std::numeric_limits<std::uint64_t>::max();
    const Json large{{"caller", max_id}};
    assert(direct_call_constant_query(program("a", Json::array({large})), Json{{"caller", max_id}})
               .at("rows") == Json::array({large}));
}

void test_unavailable_facts() {
    Json report{{"schema", "cxc.lowir-facts.v1"}};
    assert(direct_call_constant_query(report).at("status") == "unknown");
    report["functions"] = Json::array({Json{{"directCallConstants", Json::array({Json{{"value", 7}}})}}});
    assert(direct_call_constant_query(report).at("rows").empty());
    report["directCallConstants"] = Json::array();
    assert(direct_call_constant_query(report).at("status") == "reported-subset");
    report["directCallConstants"] = nullptr;
    assert(direct_call_constant_query(report).at("status") == "unknown");
    report["directCallConstants"] = Json{{"status", "unavailable"}, {"rows", Json::array({Json{{"value", 1}}})}};
    assert(direct_call_constant_query(report).at("rows").empty());
    report["directCallConstants"] = Json{{"status", "computed"}, {"truncated", true},
                                         {"rows", Json::array({Json{{"state", "unknown"}}})}};
    const Json result = direct_call_constant_query(report);
    assert(result.at("status") == "partial");
    assert(result.at("rows") == Json::array({Json{{"state", "unknown"}}}));
    assert(direct_call_constant_query(report, Json{{"caller", 0}}).at("rows").empty());
    report["schema"] = "other";
    assert(direct_call_constant_query(report).at("status") == "unknown");
}
} // namespace

int main() {
    test_program_scope_and_values();
    test_filters_and_bounds();
    test_unavailable_facts();
}
