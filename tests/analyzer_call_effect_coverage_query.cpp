// SPDX-License-Identifier: Apache-2.0
#include <cx/analyzer/call_effect_coverage_query.hpp>

#include <cassert>
#include <stdexcept>

namespace {
using Json = nlohmann::json;
using cx::analyzer::call_effect_coverage_query;

Json row(Json caller, Json callee, unsigned instruction, bool summary,
         bool complete, bool boundaries, bool read, bool write, bool unwind) {
    return Json{{"caller", caller}, {"callee", callee}, {"instruction", instruction},
                {"usesSummary", summary}, {"bodyCoverageComplete", complete},
                {"allBoundariesPresent", boundaries}, {"mayRead", read},
                {"mayWrite", write}, {"mayUnwind", unwind}};
}

void expect_invalid(const Json& report, const Json& filters) {
    bool threw = false;
    try {
        (void)call_effect_coverage_query(report, filters);
    } catch (const std::invalid_argument&) {
        threw = true;
    }
    assert(threw);
}
}

int main() {
    const Json direct = row(1, 2, 7, false, true, true, true, false, false);
    const Json complete = row(2, 3, 8, true, true, true, false, true, true);
    const Json incomplete = row(1, nullptr, 9, true, false, false, false, false, false);
    const Json unknown = row(nullptr, nullptr, 10, false, false, false, true, true, true);
    const Json report{{"factsSchema", "cxc.lowir-facts.v1"}, {"reportId", "report-a"},
                      {"callEffectCoverage", Json::array({direct, complete, incomplete, unknown})}};
    const auto all = call_effect_coverage_query(report);
    assert(all.at("status") == "reported-subset");
    assert(all.at("coverage") == "reported");
    assert(all.at("rows") == report.at("callEffectCoverage"));
    assert(all.at("truncated") == false);

    const auto selected = call_effect_coverage_query(report,
        Json{{"reportId", "report-a"}, {"caller", 1}, {"callee", 2}, {"instruction", 7}});
    assert(selected.at("rows") == Json::array({direct}));
    const auto external = call_effect_coverage_query(report, Json{{"callee", nullptr}});
    assert(external.at("rows") == Json::array({incomplete, unknown}));
    assert(external.at("rows").at(0).at("bodyCoverageComplete") == false);
    assert(external.at("rows").at(0).at("allBoundariesPresent") == false);
    assert(external.at("rows").at(0).at("mayWrite") == false);
    assert(call_effect_coverage_query(report, Json{{"caller", 2}}).at("rows") == Json::array({complete}));
    assert(call_effect_coverage_query(report, Json{{"caller", 99}}).at("rows").empty());
    assert(call_effect_coverage_query(report, Json{{"reportId", "other"}}).at("status") == "unknown");

    const auto limited = call_effect_coverage_query(report, Json::object(), 2);
    assert(limited.at("rows") == Json::array({direct, complete}));
    assert(limited.at("truncated") == true && limited.at("status") == "partial");
    assert(call_effect_coverage_query(report, Json::object(), 0).at("truncated") == true);
    assert(call_effect_coverage_query(report, Json{{"instruction", 7}}, 1).at("truncated") == false);
    assert(call_effect_coverage_query(report, Json{{"instruction", 99}}, 0).at("truncated") == false);

    Json changed = report;
    changed.erase("callEffectCoverage");
    assert(call_effect_coverage_query(changed).at("coverage") == "absent");
    changed["callEffectCoverage"] = Json::array();
    assert(call_effect_coverage_query(changed).at("status") == "reported-subset");
    changed["callEffectCoverage"] = nullptr;
    assert(call_effect_coverage_query(changed).at("coverage") == "unsupported");
    changed["callEffectCoverage"] = Json::array({direct, 42, Json::object()});
    const auto malformed = call_effect_coverage_query(changed);
    assert(malformed.at("status") == "partial" && malformed.at("invalidRows") == 2);
    assert(malformed.at("rows") == Json::array({direct}));
    changed = report;
    changed["factsSchema"] = "other";
    assert(call_effect_coverage_query(changed).at("status") == "unknown");
    assert(call_effect_coverage_query(Json(nullptr)).at("status") == "unknown");

    expect_invalid(report, Json::array());
    expect_invalid(report, Json{{"caller", -1}});
    expect_invalid(report, Json{{"callee", "2"}});
    expect_invalid(report, Json{{"instruction", nullptr}});
    expect_invalid(report, Json{{"instruction", 1.5}});
    expect_invalid(report, Json{{"reportId", 3}});
    expect_invalid(report, Json{{"unknown", true}});
}
