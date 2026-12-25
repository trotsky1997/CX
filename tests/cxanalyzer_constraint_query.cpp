// SPDX-License-Identifier: Apache-2.0
#if defined(__has_include)
#if __has_include("support/cx/analyzer/constraint_query.hpp")
#include "support/cx/analyzer/constraint_query.hpp"
#else
#include <cx/analyzer/constraint_query.hpp>
#endif
#else
#include "support/cx/analyzer/constraint_query.hpp"
#endif

#include <cassert>
#include <limits>
#include <cstdint>
#include <string>

namespace { // test fixtures and assertions

using cx::analyzer::Error;
using cx::analyzer::Json;
using cx::analyzer::constraint_query;

Json sample_cxc_report() {
    return Json{
        {"columnUnit", "byte"},
        {"snapshot", 11},
        {"unit", "tu://src/algo.cpp"},
        {"materialId", "mat-algo-1"},
        {"types", {
            {{"id", 1}, {"spelling", "int"}, {"kind", "builtin"}},
            {{"id", 2}, {"spelling", "Widget"}, {"kind", "record"}},
            {{"id", 3}, {"spelling", "double"}, {"kind", "builtin"}}
        }},
        {"observations", {
            {
                {"entity", "algo::sort_items"},
                {"kind", "template-constraint"},
                {"extent", "byte-range"},
                {"range", {{"file", "src/algo.cpp"}, {"beginByte", 100}, {"endByte", 110}}},
                {"computed", 2},
                {"constraintContext", {
                    {"kind", "requires-clause"},
                    {"concept", "Sortable"},
                    {"expression", "Sortable<T>"},
                    {"status", "checked"},
                    {"parameters", {
                        {{"name", "T"}, {"index", 0}, {"kind", "type"}, {"type", 2}, {"status", "substituted"}},
                        {{"name", "N"}, {"index", 1}, {"kind", "non-type"}, {"type", 1}, {"status", "dependent"}}
                    }}
                }}
            },
            {
                {"entity", "algo::measure"},
                {"kind", "concept-check"},
                {"extent", "byte-range"},
                {"range", {{"file", "src/other.cpp"}, {"beginByte", 300}, {"endByte", 312}}},
                {"computed", 3},
                {"constraintContext", {
                    {"kind", "concept-expression"},
                    {"concept", "FloatingPoint"},
                    {"status", "reported-pass"},
                    {"satisfiability", "satisfied"},
                    {"parameters", {
                        {{"name", "U"}, {"index", 0}, {"kind", "type"}, {"type", 3}, {"status", "explicit"}}
                    }}
                }}
            },
            {
                {"entity", "algo::plain_var"},
                {"kind", "variable"},
                {"extent", "byte-range"},
                {"range", {{"file", "src/algo.cpp"}, {"beginByte", 50}, {"endByte", 59}}},
                {"computed", 1}
            }
        }},
        {"overloads", {
            {
                {"entity", "algo::emit"},
                {"extent", "byte-range"},
                {"range", {{"file", "src/algo.cpp"}, {"beginByte", 140}, {"endByte", 144}}},
                {"status", "resolved"},
                {"selected", 0},
                {"candidates", {
                    {
                        {"entity", "algo::emit(Widget)"},
                        {"status", "viable"},
                        {"viable", true},
                        {"returnType", 1},
                        {"parameters", {
                            {{"name", "w"}, {"index", 0}, {"type", 2}, {"status", "exact-match"}}
                        }},
                        {"constraintContext", {
                            {"concept", "Emittable"},
                            {"status", "checked"},
                            {"parameters", {
                                {{"name", "T"}, {"index", 0}, {"type", 2}, {"status", "deduced"}}
                            }}
                        }}
                    },
                    {
                        {"entity", "algo::emit(int)"},
                        {"status", "non-viable"},
                        {"viable", false},
                        {"reason", "constraint-rejected"},
                        {"returnType", 1},
                        {"parameters", {
                            {{"name", "x"}, {"index", 0}, {"type", 1}, {"status", "rejected"}}
                        }}
                    }
                }}
            }
        }}
    };
}

void test_preserves_parameters_status_and_no_satisfiability_inference() {
    const Json report = sample_cxc_report();
    const Json result = constraint_query(report);

    assert(result.at("kind") == "cx.constraint-query/1");
    assert(result.at("materialLocal") == true);
    assert(result.at("snapshot") == 11);
    assert(result.at("reportUnit") == "tu://src/algo.cpp");
    assert(result.at("materialId") == "mat-algo-1");
    assert(result.at("bounded") == true);
    assert(result.at("truncated") == false);

    assert(result["counts"]["constraintsReturned"] == result["constraints"].size());
    assert(result["counts"]["overloadsReturned"] == result["overloads"].size());
    const auto selected = constraint_query(report, {{"materialId","owning-selected"}});
    for (const auto& c : selected.at("constraints")) {
        assert(c.at("materialId")=="owning-selected" && c.at("constraintContext").at("materialId")=="owning-selected");
        assert(c.at("computed").at("materialId")=="owning-selected");
    }
    for (const auto& ov : selected.at("overloads"))
        for (const auto& candidate : ov.at("candidates"))
            assert(candidate.at("materialId")=="owning-selected");
    // Plain variable observation without constraintContext or overloads is excluded.
    assert(result.at("constraints").size() == 2);
    assert(result.at("overloads").size() == 1);

    const auto& first_cc = result.at("constraints").at(0).at("constraintContext");
    assert(first_cc.at("status") == "checked");
    assert(first_cc.at("satisfiability") == "unavailable");
    assert(first_cc.at("satisfiabilityInferred") == false);
    assert(first_cc.at("reportUnit") == "tu://src/algo.cpp");
    assert(first_cc.at("parameters").size() == 2);
    assert(first_cc.at("parameters").at(0).at("name") == "T");
    assert(first_cc.at("parameters").at(0).at("status") == "substituted");
    assert(first_cc.at("parameters").at(0).at("type").at("kind") == "cx.native-type/1");
    assert(first_cc.at("parameters").at(0).at("type").at("spelling") == "Widget");
    assert(first_cc.at("parameters").at(1).at("status") == "dependent");
    assert(first_cc.at("parameters").at(1).at("type").at("spelling") == "int");

    // Explicit satisfiability in the report is preserved without inference.
    const auto& second_cc = result.at("constraints").at(1).at("constraintContext");
    assert(second_cc.at("status") == "reported-pass");
    assert(second_cc.at("satisfiability") == "satisfied");
    assert(second_cc.at("satisfiabilityInferred") == false);

    // Overload resolution preserves candidates, parameters, statuses, and nested constraintContext.
    const auto& ov = result.at("overloads").at(0);
    assert(ov.at("entity") == "algo::emit");
    assert(ov.at("status") == "resolved");
    assert(ov.at("selected") == 0);
    assert(ov.at("candidates").size() == 2);
    assert(ov.at("candidates").at(0).at("status") == "viable");
    assert(ov.at("candidates").at(0).at("parameters").at(0).at("status") == "exact-match");
    assert(ov.at("candidates").at(0).at("constraintContext").at("satisfiability") == "unavailable");
    assert(ov.at("candidates").at(0).at("constraintContext").at("satisfiabilityInferred") == false);
    assert(ov.at("candidates").at(1).at("status") == "non-viable");
    assert(ov.at("candidates").at(1).at("reason") == "constraint-rejected");
    assert(ov.at("candidates").at(1).at("parameters").at(0).at("status") == "rejected");
}

void test_filters_by_entity_type_and_source_range() {
    const Json report = sample_cxc_report();

    // Filter by entity.
    const Json by_entity = constraint_query(report, Json{{"entity", "algo::sort_items"}});
    assert(by_entity.at("constraints").size() == 1);
    assert(by_entity.at("overloads").empty());
    assert(by_entity.at("constraints").at(0).at("entity") == "algo::sort_items");

    // Filter by candidate entity inside overload resolution.
    const Json by_candidate_entity = constraint_query(report, Json{{"entity", "algo::emit(int)"}});
    assert(by_candidate_entity.at("constraints").empty());
    assert(by_candidate_entity.at("overloads").size() == 1);
    assert(by_candidate_entity.at("overloads").at(0).at("candidates").size() == 2);

    // Filter by report type ID.
    const Json by_type_id = constraint_query(report, Json{{"type", 3}});
    assert(by_type_id.at("constraints").size() == 1);
    assert(by_type_id.at("constraints").at(0).at("entity") == "algo::measure");
    assert(by_type_id.at("overloads").empty());

    // Filter by report type spelling.
    const Json by_type_spelling = constraint_query(report, Json{{"typeSpelling", "Widget"}});
    assert(by_type_spelling.at("constraints").size() == 1);
    assert(by_type_spelling.at("overloads").size() == 1);

    // Filter by source file and overlapping byte range.
    const Json by_range = constraint_query(report, Json{
        {"range", {{"file", "src/algo.cpp"}, {"beginByte", 105}, {"endByte", 150}}}
    });
    assert(by_range.at("constraints").size() == 1);
    assert(by_range.at("constraints").at(0).at("entity") == "algo::sort_items");
    assert(by_range.at("overloads").size() == 1);
    assert(by_range.at("overloads").at(0).at("entity") == "algo::emit");

    // Non-overlapping range excludes everything.
    const Json empty_range = constraint_query(report, Json{
        {"range", {{"file", "src/algo.cpp"}, {"beginByte", 110}, {"endByte", 140}}}
    });
    assert(empty_range.at("constraints").empty());
    assert(empty_range.at("overloads").empty());
}

void test_bounded_and_material_local_behavior() {
    const Json report = sample_cxc_report();

    // Bounded output via max_records.
    const Json bounded = constraint_query(report, Json::object(), 2);
    assert(bounded.at("counts").at("totalMatched") == 3);
    assert(bounded.at("counts").at("totalReturned") == 2);
    assert(bounded.at("truncated") == true);
    assert(bounded.at("maxRecords") == 2);
    assert(!bounded.at("limitations").empty());

    // Stale snapshot yields empty results with stale_snapshot limitation.
    const Json stale = constraint_query(report, Json{{"snapshot", 999}});
    assert(stale.at("constraints").empty());
    assert(stale.at("overloads").empty());
    assert(stale.at("limitations").at(0).at("code") == "stale_snapshot");

    // Unknown type within material records unknown_type limitation without fabricating a type.
    const Json unknown_type_report{
        {"columnUnit", "byte"},
        {"unit", "tu://src/missing.cpp"},
        {"types", {{{"id", 1}, {"spelling", "int"}}}},
        {"observations", {
            {
                {"entity", "fn"},
                {"extent", "byte-range"},
                {"range", {{"file", "src/missing.cpp"}, {"beginByte", 0}, {"endByte", 2}}},
                {"constraintContext", {
                    {"status", "checked"},
                    {"parameters", {{{"name", "T"}, {"type", 404}, {"status", "unknown"}}}}
                }}
            }
        }}
    };
    const Json unknown_res = constraint_query(unknown_type_report);
    assert(unknown_res.at("constraints").size() == 1);
    const auto& p0 = unknown_res.at("constraints").at(0).at("constraintContext").at("parameters").at(0);
    assert(p0.at("type").is_null());
    assert(p0.at("reportTypeId") == 404);
    assert(p0.at("status") == "unknown");
    assert(unknown_res.at("limitations").at(0).at("code") == "unknown_type");

    // Duplicate report type ID throws duplicate_report_type.
    const Json dup_report{
        {"columnUnit", "byte"},
        {"types", {
            {{"id", 1}, {"spelling", "int"}},
            {{"id", 1}, {"spelling", "long"}}
        }},
        {"observations", Json::array()}
    };
    bool threw_dup = false;
    try {
        (void)constraint_query(dup_report);
    } catch (const Error& err) {
        threw_dup = (err.code == "duplicate_report_type");
    }
    assert(threw_dup);

    // Invalid query range throws invalid_constraint_query.
    bool threw_range = false;
    try {
        (void)constraint_query(report, Json{{"range", {{"beginByte", 50}, {"endByte", 10}}}});
    } catch (const Error& err) {
        threw_range = (err.code == "invalid_constraint_query");
    }
    assert(threw_range);
}

void test_legacy_offset_length_placement() {
    Json report = sample_cxc_report();
    report["observations"] = Json::array();
    report["overloads"] = Json::array();
    auto add = [&](const char* entity, std::uint64_t offset, Json length) {
        report["observations"].push_back(Json{
            {"entity", entity}, {"file", "src/legacy.cpp"},
            {"offset", offset}, {"length", length},
            {"constraintContext", {{"status", "dependent"}}}
        });
    };
    add("valid", 40, 5);
    add("point", 50, 0);
    add("missing-length", 60, 0);
    report["observations"].back().erase("length");
    add("negative", 40, -1);
    add("not-integer", 40, "5");
    add("overflow", std::numeric_limits<std::uint64_t>::max(), 1);
    const auto all = constraint_query(report);
    assert(all.at("constraints").size() == 3);
    assert(all.at("limitations").size() == 2);
    for (const auto& limitation : all.at("limitations"))
        assert(limitation.at("code") == "invalid_physical_range");
    const auto at40 = constraint_query(report, Json{{"offset", 40}});
    assert(at40.at("constraints").size() == 1);
    assert(at40.at("constraints").at(0).at("entity") == "valid");
    const auto at45 = constraint_query(report, Json{{"offset", 45}});
    assert(at45.at("constraints").empty());
    const auto at50 = constraint_query(report, Json{{"offset", 50}});
    assert(at50.at("constraints").size() == 1);
    assert(at50.at("constraints").at(0).at("entity") == "point");
    const auto at60 = constraint_query(report, Json{{"offset", 60}});
    assert(at60.at("constraints").size() == 1);
    assert(at60.at("constraints").at(0).at("entity") == "missing-length");
}

} // namespace

int main() {
    test_preserves_parameters_status_and_no_satisfiability_inference();
    test_filters_by_entity_type_and_source_range();
    test_bounded_and_material_local_behavior();
    test_legacy_offset_length_placement();
    return 0;
}
