// SPDX-License-Identifier: Apache-2.0
#include "diagnostic_patterns.hpp"
#include "pattern_consumers.hpp"
#include "manifest.hpp"
#include <algorithm>
#include <cstdint>
#include <optional>
#include <utility>

namespace cx {
namespace {
constexpr std::size_t max_records = 100000;
constexpr std::size_t max_patterns = 256;
constexpr std::size_t max_fact_bytes = 1024 * 1024;

bool supported_field(const string &name) {
    return name == "code" || name == "file" || name == "severity" ||
           name == "message" || name == "provider";
}
string child(const string &base, const string &key) {
    return (base.empty() ? string{} : base + ".") + toml_key(key);
}
[[noreturn]] void invalid(const string &field, const string &reason) {
    throw ConfigPatternError(field, reason);
}
DiagnosticPatternFieldRules &field_rules(DiagnosticPatternPolicy &policy, const string &name) {
    for (auto &entry : policy.fields) if (entry.field == name) return entry;
    policy.fields.push_back({name, {}, {}});
    return policy.fields.back();
}
void patterns(const Json &values, const string &field, std::vector<ConfigPattern> &into) {
    if (!values.is_array()) invalid(field, "expected an array of configuration patterns");
    if (values.size() > max_patterns || into.size() > max_patterns - values.size())
        invalid(field, "too many diagnostic patterns");
    for (std::size_t index = 0; index < values.size(); ++index)
        into.push_back(parse_config_pattern(values[index], field + "[" + std::to_string(index) + "]"));
}
DiagnosticPatternPolicy from_rules(const Json &rules, const Path &root,
                                    const Path &manifest, const string &base) {
    DiagnosticPatternPolicy policy;
    policy.root = root.lexically_normal();
    policy.manifest = manifest;
    policy.field = base;
    policy.active = true;
    if (!rules.is_object()) invalid(base, "diagnostic selection must be an object");
    for (const auto &[name, unused] : rules.items())
        if (name != "include" && name != "exclude" && name != "field" &&
            name != "maxResults" && name != "max-results")
            invalid(child(base, name), "unknown diagnostic selection field");
    string selected_field = "code";
    if (rules.contains("field")) {
        if (!rules.at("field").is_string()) invalid(child(base, "field"), "expected a string");
        selected_field = rules.at("field").get<string>();
        if (!supported_field(selected_field))
            invalid(child(base, "field"), "expected code, file, severity, message or provider");
    }
    if (rules.contains("maxResults") && rules.contains("max-results") &&
        rules.at("maxResults") != rules.at("max-results"))
        invalid(child(base, "max-results"), "conflicting result limits");
    const auto limit = rules.contains("maxResults") ? rules.find("maxResults") : rules.find("max-results");
    if (limit != rules.end()) {
        const auto where = child(base, "max-results");
        if ((!limit->is_number_integer() && !limit->is_number_unsigned()) ||
            (limit->is_number_integer() && limit->get<std::int64_t>() < 0) ||
            limit->get<std::uint64_t>() > max_records)
            invalid(where, "expected a result limit between 0 and 100000");
        policy.max_results = limit->get<std::size_t>();
    }
    for (const char *direction : {"include", "exclude"}) {
        const auto side = rules.find(direction);
        if (side == rules.end()) continue;
        auto read = [&](const string &name, const Json &entries, const string &where) {
            auto &group = field_rules(policy, name);
            auto &target = string(direction) == "include" ? group.include : group.exclude;
            patterns(entries, where, target);
        };
        if (side->is_array()) {
            read(selected_field, *side, child(base, direction));
        } else if (side->is_object()) {
            // Compatibility with the earlier standalone fact-group input.
            for (const auto &[name, entries] : side->items()) {
                const string selected = name == "default" ? selected_field : name;
                if (!supported_field(selected))
                    invalid(child(child(base, direction), name), "unsupported diagnostic fact");
                read(selected, entries, child(child(base, direction), name));
            }
        } else invalid(child(base, direction), "expected a pattern array or fact group");
    }
    return policy;
}
std::optional<string> string_member(const Json &record, const char *name) {
    if (!record.is_object()) return {};
    auto at = record.find(name);
    if (at == record.end() || !at->is_string()) return {};
    return at->get<string>();
}
string portable_path(string value, const Path &root) {
    std::replace(value.begin(), value.end(), '\\', '/');
    if (value.empty()) return value;
    auto file = path(value).lexically_normal();
    if (!root.empty()) {
        auto base = u8(root);
        std::replace(base.begin(), base.end(), '\\', '/');
        auto relative = file.lexically_relative(path(base).lexically_normal());
        if (!relative.empty() && *relative.begin() != "..") file = std::move(relative);
    }
    auto result = u8(file);
    std::replace(result.begin(), result.end(), '\\', '/');
    return result;
}
std::optional<string> fact(const Json &record, const string &name, const Path &root) {
    std::optional<string> value;
    if (name == "file") {
        value = string_member(record, "source");
        if (!value) value = string_member(record, "file");
        if (!value && record.contains("location")) {
            value = string_member(record.at("location"), "file");
            if (!value) value = string_member(record.at("location"), "source");
        }
        if (value) *value = portable_path(std::move(*value), root);
    } else if (name == "provider") {
        value = string_member(record, "provider");
        if (!value && record.contains("location"))
            value = string_member(record.at("location"), "provider");
        if (!value) value = string_member(record, "provenance");
    } else value = string_member(record, name.c_str());
    return value;
}
bool matches(const std::vector<ConfigPattern> &patterns, const std::optional<string> &value) {
    if (!value) return false;
    for (const auto &pattern : patterns) {
        if (value->size() > max_fact_bytes)
            throw ConfigPatternError(pattern.field, "diagnostic fact exceeds the matching limit", {}, "match");
        if (config_pattern_matches(pattern, *value)) return true;
    }
    return false;
}
struct Decision {
    bool selected = true;
    string reason = "included";
};
Decision decide(const Json &record, const DiagnosticPatternPolicy &policy) {
    bool has_include = false, included = false;
    for (const auto &group : policy.fields) {
        if (group.include.empty()) continue;
        has_include = true;
        if (matches(group.include, fact(record, group.field, policy.root))) included = true;
    }
    if (has_include && !included) return {false, "not-included"};
    for (const auto &group : policy.fields)
        if (matches(group.exclude, fact(record, group.field, policy.root)))
            return {false, "excluded"};
    return {};
}
}
DiagnosticPatternPolicy diagnostic_pattern_policy(const Json &configuration, const Path &root,
                                                   const Path &manifest) {
    DiagnosticPatternPolicy empty;
    empty.root = root.lexically_normal();
    empty.manifest = manifest.empty() ? root / "cx.toml" : manifest;
    try {
        if (configuration.is_null()) return empty;
        if (!configuration.is_object()) invalid("selection", "configuration must be an object");
        const auto selection = configuration.find("selection");
        if (selection == configuration.end()) return empty;
        if (!selection->is_object()) invalid("selection", "selection must be an object");
        const auto rules = selection->find("diagnostics");
        if (rules == selection->end()) return empty;
        return from_rules(*rules, empty.root, empty.manifest, "selection.diagnostics");
    } catch (const ConfigPatternError &error) {
        // A resolved member can inherit this exact rule from workspace policy.
        // Use that TOML source only when the complete declared field exists.
        auto local = config_pattern_problem(empty.manifest, error);
        if (local.at("location").value("field", string{}) != error.field ||
            !local.at("location").contains("line")) {
            auto inherited = error;
            inherited.field = "policy." + error.field;
            const Path workspace_manifest = root / "cx.toml";
            const auto where = config_pattern_problem(workspace_manifest, inherited).at("location");
            if (where.contains("line") && where.value("field", string{}) == inherited.field)
                locate_config_pattern_error(workspace_manifest, inherited);
        }
        locate_config_pattern_error(empty.manifest, error);
    }
}
Json diagnostic_pattern_view(const Json &records, const DiagnosticPatternPolicy &policy) {
    if (!records.is_array()) fail("invalid-diagnostics", "diagnostics must be an array");
    if (records.size() > max_records) fail("invalid-diagnostics", "too many structured diagnostics");
    Json visible = Json::array(), decisions = Json::array(), errors = Json::array();
    std::size_t original_errors = 0, original_warnings = 0, matched = 0, excluded = 0;
    for (std::size_t ordinal = 0; ordinal < records.size(); ++ordinal) {
        const auto &record = records[ordinal];
        if (!record.is_object()) fail("invalid-diagnostics", "each structured diagnostic must be an object");
        const auto severity = string_member(record, "severity");
        if (severity == std::optional<string>("error")) ++original_errors;
        else if (severity == std::optional<string>("warning")) ++original_warnings;
        Decision decision;
        Json issue;
        try {
            if (policy.active) decision = decide(record, policy);
        } catch (const ConfigPatternError &error) {
            // Matching failure changes neither the backend result nor its records.
            decision = {true, "selection-unavailable"};
            issue = config_pattern_problem(policy.manifest, error);
            errors.push_back({{"ordinal", ordinal}, {"diagnostic", issue}});
        }
        if (decision.reason == "excluded") ++excluded;
        if (decision.selected) {
            ++matched;
            if (policy.max_results && visible.size() >= policy.max_results) {
                decision.selected = false;
                decision.reason = "limit";
            }
        }
        Json entry = {{"ordinal", ordinal}, {"visible", decision.selected}, {"reason", decision.reason}};
        if (!issue.is_null()) entry["error"] = std::move(issue);
        decisions.push_back(std::move(entry));
        if (decision.selected) {
            auto copy = record;
            copy["originalOrdinal"] = ordinal;
            visible.push_back(std::move(copy));
        }
    }
    const auto count = visible.size();
    return {{"schema", "cx-diagnostic-pattern-view/1"}, {"records", std::move(visible)},
            {"decisions", std::move(decisions)}, {"total", records.size()}, {"visible", count},
            {"hidden", records.size() - count}, {"matched", matched}, {"excluded", excluded},
            {"originalErrors", original_errors}, {"originalWarnings", original_warnings},
            {"truncated", count < matched}, {"selectionErrors", std::move(errors)},
            {"displayOnly", true}, {"affectsExitStatus", false}};
}
void apply_diagnostic_pattern_policy(Json &records, const DiagnosticPatternPolicy &policy) {
    if (!records.is_array()) return;
    for (auto &record : records) {
        if (!record.is_object()) continue;
        const auto old = record.find("displaySelection");
        if (old != record.end() && old->is_object() &&
            old->value("schema", string{}) == "cx-diagnostic-pattern-display/1")
            record.erase(old);
    }
    if (!policy.active || records.empty()) return;
    const auto view = diagnostic_pattern_view(records, policy);
    for (const auto &decision : view.at("decisions")) {
        auto &record = records.at(decision.at("ordinal").get<std::size_t>());
        Json annotation = {{"schema", "cx-diagnostic-pattern-display/1"},
                           {"visible", decision.at("visible")}, {"reason", decision.at("reason")},
                           {"displayOnly", true}, {"affectsExitStatus", false}};
        if (decision.contains("error")) annotation["error"] = decision.at("error");
        record["displaySelection"] = std::move(annotation);
    }
}
Json select_diagnostic_patterns(const Json &diagnostics, const Json &rules) {
    return diagnostic_pattern_view(diagnostics, from_rules(rules, {}, {}, "selection.diagnostics"));
}
} // namespace cx
