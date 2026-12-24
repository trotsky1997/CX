// SPDX-License-Identifier: Apache-2.0
#include "diagnostic_policy.hpp"
#include <algorithm>
#include <cctype>
#include <limits>
#include <string_view>
#include <tuple>

namespace cx::analyzer {
namespace {
constexpr std::pair<std::string_view, std::string_view> rules[] = {
    {"CxAanalyzer.uninitialized-local", "initialization"},
    {"CxAanalyzer.null-dereference", "pointers"},
    {"CxAanalyzer.index-range", "bounds"},
    {"CxAanalyzer.integer-divide-by-zero", "arithmetic"},
    {"CxAanalyzer.signed-divide-overflow", "arithmetic"},
    {"CxAanalyzer.shift-count-range", "arithmetic"}
};
constexpr std::size_t max_suppressions = 256;

std::string_view group_for(const std::string& code) {
    for (const auto& [rule, group] : rules) if (rule == code) return group;
    return {};
}
bool known_group(const std::string& group) {
    for (const auto& rule : rules) if (rule.second == group) return true;
    return false;
}
bool valid_severity(const std::string& severity) {
    return severity == "disabled" || severity == "warning" || severity == "error";
}
[[noreturn]] void invalid(const std::string& message) {
    throw Error("invalid_diagnostic_policy", message);
}
bool natural(const Json& value) {
    return value.is_number_integer() &&
        (value.is_number_unsigned() || value.get<std::int64_t>() >= 0);
}
std::size_t budget(const Json& value, const std::string& key) {
    if (!natural(value)) invalid(key + " must be a nonnegative integer");
    const auto n = value.get<std::uint64_t>();
    if (n > std::numeric_limits<std::size_t>::max()) invalid(key + " exceeds the platform limit");
    return static_cast<std::size_t>(n);
}
bool nonblank(const std::string& value) {
    return value.find('\0') == std::string::npos &&
        std::any_of(value.begin(), value.end(), [](unsigned char c) { return !std::isspace(c); });
}
bool valid_source(const std::string& source) {
    if (!nonblank(source) || source.find("://") != std::string::npos ||
        source.starts_with("//") || source.starts_with("\\\\")) return false;
    return std::none_of(source.begin(), source.end(), [](unsigned char c) { return c < 32 || c == 127; });
}
std::string required_string(const Json& object, const char* key) {
    if (!object.contains(key) || !object.at(key).is_string())
        invalid(std::string(key) + " must be a string");
    return object.at(key).get<std::string>();
}
void validate(const DiagnosticPolicy& policy) {
    for (const auto& [code, severity] : policy.severity_overrides) {
        if (group_for(code).empty()) invalid("Unknown diagnostic rule: " + code);
        if (!valid_severity(severity)) invalid("Unsupported severity for " + code);
    }
    if (policy.enabled_groups)
        for (const auto& group : *policy.enabled_groups)
            if (!known_group(group)) invalid("Unknown diagnostic group: " + group);
    if (policy.suppressions.size() > max_suppressions) invalid("Too many suppressions");
    std::set<std::tuple<std::string,std::string,std::uint64_t,std::uint64_t>> seen;
    for (const auto& item : policy.suppressions) {
        if (group_for(item.code).empty()) invalid("Unknown suppression rule: " + item.code);
        if (!seen.emplace(item.code,item.source,item.begin,item.end).second) invalid("Duplicate suppression range: " + item.code);
        if (!valid_source(item.source)) invalid("Suppression source must be a local source path");
        if (item.begin >= item.end) invalid("Suppression range must have begin < end");
        if (!nonblank(item.reason)) invalid("Suppression reason must be nonempty");
    }
}
const DiagnosticSuppression* match(const Json& diagnostic, const std::string& code,
                                   const DiagnosticPolicy& policy) {
    // Unidentified or incomplete evidence cannot be suppressed.
    if (group_for(code).empty() || !diagnostic.contains("source") ||
        !diagnostic.at("source").is_string() || !diagnostic.contains("offset") ||
        !natural(diagnostic.at("offset")) || !diagnostic.contains("length") ||
        !natural(diagnostic.at("length"))) return nullptr;
    if (diagnostic.contains("provider") && diagnostic.at("provider") != "CxAanalyzer") return nullptr;
    const auto source = diagnostic.at("source").get<std::string>();
    const auto offset = diagnostic.at("offset").get<std::uint64_t>();
    const auto length = diagnostic.at("length").get<std::uint64_t>();
    for (const auto& item : policy.suppressions) {
        if (item.code != code || item.source != source || offset < item.begin || offset >= item.end) continue;
        // Subtraction avoids overflow even for an untrusted length.
        if (length <= item.end - offset) return &item;
    }
    return nullptr;
}
}

DiagnosticPolicy policy_from_json(const Json& config) {
    if (!config.is_object()) invalid("Diagnostic policy must be an object");
    DiagnosticPolicy policy;
    for (auto it = config.begin(); it != config.end(); ++it) {
        const auto& key = it.key();
        const auto& value = it.value();
        if (key == "severityOverrides") {
            if (!value.is_object()) invalid("severityOverrides must be an object");
            for (auto rule = value.begin(); rule != value.end(); ++rule) {
                if (!rule.value().is_string()) invalid("Severity must be a string");
                policy.severity_overrides.emplace(rule.key(), rule.value().get<std::string>());
            }
        } else if (key == "enabledGroups") {
            if (!value.is_array()) invalid("enabledGroups must be an array");
            policy.enabled_groups.emplace();
            for (const auto& item : value) {
                if (!item.is_string()) invalid("Group must be a string");
                policy.enabled_groups->insert(item.get<std::string>());
            }
        } else if (key == "maxDiagnostics") policy.max_diagnostics = budget(value, key);
        else if (key == "maxPerRule") policy.max_per_rule = budget(value, key);
        else if (key == "suppressions") {
            if (!value.is_array() || value.size() > max_suppressions)
                invalid("suppressions must be a bounded array");
            for (const auto& entry : value) {
                if (!entry.is_object() || entry.size() != 5 || !entry.contains("begin") || !entry.contains("end"))
                    invalid("Suppression requires code, source, begin, end and reason");
                DiagnosticSuppression item;
                item.code = required_string(entry, "code");
                item.source = required_string(entry, "source");
                item.begin = budget(entry.at("begin"), "begin");
                item.end = budget(entry.at("end"), "end");
                item.reason = required_string(entry, "reason");
                policy.suppressions.push_back(std::move(item));
            }
        } else invalid("Unsupported diagnostic policy key: " + key);
    }
    validate(policy);
    return policy;
}

Json apply_diagnostic_policy(Json report, const DiagnosticPolicy& policy) {
    validate(policy);
    if (!report.is_object() || !report.contains("diagnostics") || !report.at("diagnostics").is_array())
        throw Error("invalid_analyzer_report", "Report must contain a diagnostics array");
    if (report.contains("suppressedDiagnostics") && !report.at("suppressedDiagnostics").is_array())
        throw Error("invalid_analyzer_report", "suppressedDiagnostics must be an array");
    Json retained = Json::array();
    Json suppressed = report.contains("suppressedDiagnostics")
        ? std::move(report.at("suppressedDiagnostics")) : Json::array();
    std::map<std::string, std::size_t> counts;
    std::size_t disabled = 0, excluded = 0, bounded = 0, suppressed_count = 0;
    for (auto& diagnostic : report.at("diagnostics")) {
        if (!diagnostic.is_object() || !diagnostic.contains("code") || !diagnostic.at("code").is_string() ||
            !diagnostic.contains("severity") || !diagnostic.at("severity").is_string())
            throw Error("invalid_analyzer_report", "Diagnostic requires string code and severity");
        const auto code = diagnostic.at("code").get<std::string>();
        const auto group = group_for(code);
        if (const auto* item = match(diagnostic, code, policy)) {
            suppressed.push_back({{"diagnostic", std::move(diagnostic)}, {"suppression", {
                {"code", item->code}, {"source", item->source}, {"begin", item->begin},
                {"end", item->end}, {"reason", item->reason}}}});
            ++suppressed_count;
            continue;
        }
        if (policy.enabled_groups && !group.empty() && !policy.enabled_groups->contains(std::string(group))) {
            ++excluded;
            continue;
        }
        const auto override_it = policy.severity_overrides.find(code);
        if (override_it != policy.severity_overrides.end() && override_it->second == "disabled") {
            ++disabled;
            continue;
        }
        auto& count = counts[code];
        if ((policy.max_diagnostics && retained.size() >= *policy.max_diagnostics) ||
            (policy.max_per_rule && count >= *policy.max_per_rule)) {
            ++bounded;
            continue;
        }
        if (override_it != policy.severity_overrides.end()) {
            if (!diagnostic.contains("rawSeverity")) diagnostic["rawSeverity"] = diagnostic.at("severity");
            diagnostic["severity"] = override_it->second;
        }
        ++count;
        retained.push_back(std::move(diagnostic));
    }
    report["diagnostics"] = std::move(retained);
    report["suppressedDiagnostics"] = std::move(suppressed);
    // Status and underlying errors remain those of the analyzer.
    report["diagnosticPolicy"] = {{"disabled", disabled}, {"excludedByGroup", excluded},
        {"bounded", bounded}, {"suppressed", suppressed_count}};
    return report;
}
}
