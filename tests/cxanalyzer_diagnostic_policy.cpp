// SPDX-License-Identifier: Apache-2.0
#include <cx/analyzer/diagnostic_policy.hpp>
#include <cassert>
#include <limits>
#include <utility>
using namespace cx::analyzer;

int main() {
    const Json original = Json::parse(R"({"status":"reported-errors","diagnostics":[
        {"code":"CxAanalyzer.uninitialized-local","severity":"warning","advisory":true,"provenance":{"materialId":"build"},"reason":"r1"},
        {"code":"CxAanalyzer.null-dereference","severity":"warning","advisory":true},
        {"code":"CxAanalyzer.index-range","severity":"warning","reason":"r2"},
        {"code":"CxAanalyzer.index-range","severity":"warning"},
        {"code":"compiler.other","severity":"error"}]})");
    const auto unchanged = apply_diagnostic_policy(original, policy_from_json(Json::object()));
    assert(unchanged.at("diagnostics") == original.at("diagnostics"));
    const auto policy = policy_from_json(Json::parse(R"({"severityOverrides":{
        "CxAanalyzer.uninitialized-local":"disabled","CxAanalyzer.null-dereference":"error",
        "CxAanalyzer.index-range":"warning"},"maxPerRule":1,"maxDiagnostics":2})"));
    const auto result = apply_diagnostic_policy(original, policy);
    const auto& diagnostics = result.at("diagnostics");
    assert(diagnostics.size() == 2);
    assert(diagnostics[0].at("code") == "CxAanalyzer.null-dereference");
    assert(diagnostics[0].at("severity") == "error" && diagnostics[0].at("rawSeverity") == "warning");
    assert(diagnostics[0].at("advisory") == true);
    assert(diagnostics[1].at("reason") == "r2" && diagnostics[1].at("severity") == "warning");
    assert(result.at("diagnosticPolicy").at("disabled") == 1);
    assert(result.at("diagnosticPolicy").at("bounded") == 2);
    assert(result.at("status") == original.at("status"));
    const auto promoted = apply_diagnostic_policy(original, policy_from_json(Json::parse(
        R"({"severityOverrides":{"CxAanalyzer.uninitialized-local":"error"}})")));
    const auto& first = promoted.at("diagnostics")[0];
    assert(first.at("provenance") == original.at("diagnostics")[0].at("provenance"));
    assert(first.at("reason") == "r1" && first.at("advisory") == true && first.at("rawSeverity") == "warning");
    const auto grouped = apply_diagnostic_policy(original, policy_from_json(Json::parse(R"({"enabledGroups":["bounds"]})")));
    assert(grouped.at("diagnostics").size() == 3);
    assert(grouped.at("diagnosticPolicy").at("excludedByGroup") == 2);
    const auto zero = apply_diagnostic_policy(original, policy_from_json(Json::parse(R"({"maxDiagnostics":0})")));
    assert(zero.at("diagnostics").empty() && zero.at("diagnosticPolicy").at("bounded") == 5);

    const Json suppression = Json::parse(R"({"code":"CxAanalyzer.index-range","source":"src/a.cpp","begin":10,"end":20,"reason":"Reviewed local invariant"})");
    const auto make_policy = [&](Json entry) {
        return policy_from_json({{"suppressions", Json::array({entry})}});
    };
    auto local = make_policy(suppression);
    const auto make_diagnostic = [](const std::string& code, const std::string& source, Json offset, Json length) -> Json {
        return {{"code", code}, {"source", source}, {"offset", offset}, {"length", length},
            {"severity", "warning"}, {"evidence", {{"detail", "original"}}}};
    };
    const std::string code = "CxAanalyzer.index-range";
    const auto d = [&](Json offset, Json length) { return make_diagnostic(code, "src/a.cpp", offset, length); };
    Json report = {{"status", "reported-errors"}, {"strictErrors", Json::array({"underlying error"})},
        {"diagnostics", Json::array({d(10, 0), d(19, 0), d(10, 10), d(19, 1), d(9, 0), d(20, 0),
            d(9, 2), d(19, 2), d(10, std::numeric_limits<std::uint64_t>::max()),
            make_diagnostic(code, "src/./a.cpp", 10, 1),
            make_diagnostic("compiler.other", "src/a.cpp", 10, 1),
            make_diagnostic("CxAanalyzer.unknown", "src/a.cpp", 10, 1),
            d(-1, 1), d(10, -1), d(10, 1.5)})}};
    const auto filtered = apply_diagnostic_policy(report, local);
    assert(filtered.at("suppressedDiagnostics").size() == 4);
    assert(filtered.at("diagnosticPolicy").at("suppressed") == 4);
    assert(filtered.at("diagnostics").size() == 11);
    assert(filtered.at("suppressedDiagnostics")[0].at("diagnostic") == report.at("diagnostics")[0]);
    assert(filtered.at("suppressedDiagnostics")[0].at("suppression") == suppression);
    assert(filtered.at("status") == report.at("status") && filtered.at("strictErrors") == report.at("strictErrors"));
    assert(filtered.at("diagnostics")[0] == report.at("diagnostics")[4]);
    local.max_diagnostics = 1;
    local.max_per_rule = 1;
    local.severity_overrides[code] = "error";
    const auto limited = apply_diagnostic_policy(report, local);
    assert(limited.at("suppressedDiagnostics").size() == 4);
    assert(limited.at("diagnostics").size() == 1);
    assert(limited.at("diagnostics")[0].at("rawSeverity") == "warning");
    assert(limited.at("diagnostics")[0].at("severity") == "error");
    assert(limited.at("diagnosticPolicy").at("bounded") == 10);
    auto groups = make_policy(suppression);
    groups.enabled_groups = std::set<std::string>{};
    const auto grouped_suppression = apply_diagnostic_policy(report, groups);
    assert(grouped_suppression.at("diagnosticPolicy").at("suppressed") == 4);
    assert(grouped_suppression.at("diagnosticPolicy").at("excludedByGroup") == 9);
    assert(grouped_suppression.at("diagnostics").size() == 2);

    const auto rejects = [](const Json& config) {
        try { (void)policy_from_json(config); }
        catch (const Error& e) { return e.code == "invalid_diagnostic_policy"; }
        return false;
    };
    assert(rejects(Json::parse(R"({"severityOverrides":{"unknown":"error"}})")));
    assert(rejects(Json::parse(R"({"severityOverrides":{"CxAanalyzer.index-range":"fatal"}})")));
    assert(rejects(Json::parse(R"({"enabledGroups":["unknown"]})")));
    assert(rejects({{"maxDiagnostics", -1}}));
    assert(rejects({{"maxPerRule", 1.5}}));
    assert(rejects({{"unknownOption", true}}));
    assert(rejects({{"suppressions", true}}));
    assert(rejects({{"suppressions", Json::array({suppression, suppression})}}));
    assert(rejects({{"suppressions", Json::array({Json::object()})}}));
    for (const auto& [key, value] : std::vector<std::pair<std::string, Json>>{
        {"code", "unknown"}, {"source", ""}, {"source", "https://example.com/a.cpp"},
        {"source", "//server/share"}, {"source", std::string("a\0b", 3)},
        {"reason", ""}, {"reason", "  "}, {"reason", 1}, {"begin", -1},
        {"begin", 20}, {"end", 9}, {"end", 1.5}, {"end", "20"}, {"end", nullptr}}) {
        auto entry = suppression;
        entry[key] = value;
        assert(rejects({{"suppressions", Json::array({entry})}}));
    }
    auto other_range=suppression;
    other_range["begin"]=18;
    other_range["end"]=30;
    other_range["reason"]="Second local scope";
    const auto overlapping=policy_from_json({{"suppressions",Json::array({suppression,other_range})}});
    Json overlap_report={{"diagnostics",Json::array({d(19,0),d(21,0)})}};
    overlap_report["diagnostics"].push_back(d(19,0));
    overlap_report["diagnostics"][2]["provider"]="CXC";
    const auto overlap=apply_diagnostic_policy(overlap_report,overlapping);
    assert(overlap.at("diagnostics").size()==1);
    assert(overlap.at("suppressedDiagnostics")[0].at("suppression")==suppression);
    assert(overlap.at("suppressedDiagnostics")[1].at("suppression")==other_range);
    auto extra = suppression;
    extra["extra"] = true;
    assert(rejects({{"suppressions", Json::array({extra})}}));
    auto many = Json::array();
    for (int i = 0; i < 257; ++i) many.push_back(suppression);
    assert(rejects({{"suppressions", many}}));
    bool malformed = false;
    try { (void)apply_diagnostic_policy(Json::object(), {}); }
    catch (const Error& e) { malformed = e.code == "invalid_analyzer_report"; }
    assert(malformed);
}
