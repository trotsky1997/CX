// SPDX-License-Identifier: Apache-2.0
#include "diagnostic_related_paths.hpp"
#include <map>
#include <set>

namespace cx::analyzer {
namespace {
std::string string_field(const Json& row, const char* key) {
    if (!row.is_object() || !row.contains(key) || !row.at(key).is_string()) return {};
    return row.at(key).get<std::string>();
}

Json source_positions(const Json& row) {
    Json out = Json::array();
    if (!row.is_object()) return out;
    for (const char* key : {"sourcePosition", "position", "location", "relatedPositions", "relatedLocations"}) {
        if (!row.contains(key)) continue;
        const auto& value = row.at(key);
        if (value.is_object()) out.push_back(value);
        else if (value.is_array())
            for (const auto& item : value) if (item.is_object()) out.push_back(item);
    }
    return out;
}

// Only explicit reason references establish graph edges.
std::vector<std::string> references(const Json& row) {
    std::vector<std::string> out;
    if (!row.is_object()) return out;
    const auto parent = string_field(row, "parentReasonId");
    if (!parent.empty()) out.push_back(parent);
    for (const char* key : {"reasonIds", "relatedReasonIds"}) {
        if (!row.contains(key) || !row.at(key).is_array()) continue;
        for (const auto& id : row.at(key))
            if (id.is_string() && !id.get_ref<const std::string&>().empty())
                out.push_back(id.get<std::string>());
    }
    return out;
}

bool context_compatible(const Json& reason, const Json& diagnostic) {
    for (const char* key : {"materialId", "analysisContext"}) {
        if (diagnostic.contains(key) && (!reason.contains(key) || reason.at(key) != diagnostic.at(key))) return false;
    }
    return true;
}

bool stale_reason(const Json& reason, const Json& diagnostic, const Json& report) {
    if (!reason.contains("snapshot")) return false;
    if (report.contains("snapshot")) return reason.at("snapshot") != report.at("snapshot");
    return diagnostic.contains("snapshot") && reason.at("snapshot") != diagnostic.at("snapshot");
}

struct Step {
    std::string id;
    std::string parent;
    std::size_t depth;
    bool leave = false;
};
}

Json project_related_paths(const Json& report, RelatedPathLimits limits) {
    if (!report.is_object() || string_field(report, "format") != "cx-analyzer-report/1")
        throw Error("invalid_report", "Related paths require an owning cx-analyzer-report/1 report");
    if (!report.contains("diagnostics") || !report.at("diagnostics").is_array() ||
        !report.contains("reasons") || !report.at("reasons").is_array())
        throw Error("invalid_report", "Related paths require diagnostics and reasons arrays");

    std::map<std::string, std::vector<const Json*>> index;
    for (const auto& reason : report.at("reasons")) {
        const auto id = string_field(reason, "reasonId");
        if (!id.empty()) index[id].push_back(&reason);
    }
    Json result{{"format", "cx-analyzer-related-paths/1"}, {"diagnostics", Json::array()}};
    if (report.contains("snapshot")) result["snapshot"] = report.at("snapshot");
    for (const auto& diagnostic : report.at("diagnostics")) {
        Json item{{"diagnostic", diagnostic}, {"positions", source_positions(diagnostic)},
                  {"events", Json::array()}, {"truncated", false}};
        auto& events = item["events"];
        const auto root = string_field(diagnostic, "reasonId");
        if (root.empty()) {
            if (limits.events) events.push_back({{"status", "missing-reason-id"}});
            else item["truncated"] = true;
            result["diagnostics"].push_back(std::move(item));
            continue;
        }
        std::vector<Step> stack{{root, {}, 0, false}};
        std::set<std::string> active, visited;
        while (!stack.empty()) {
            Step step = std::move(stack.back());
            stack.pop_back();
            if (step.leave) { active.erase(step.id); continue; }
            if (events.size() >= limits.events) { item["truncated"] = true; break; }
            Json event{{"reasonId", step.id}, {"depth", step.depth}, {"positions", Json::array()}};
            if (!step.parent.empty()) event["fromReasonId"] = step.parent;
            if (active.count(step.id)) {
                event["status"] = "cycle";
            } else if (visited.count(step.id)) {
                event["status"] = "already-visited";
            } else if (step.depth > limits.depth) {
                event["status"] = "depth-limit";
                item["truncated"] = true;
            } else {
                std::vector<const Json*> matches;
                const auto found = index.find(step.id);
                const bool stale = diagnostic.is_object() && diagnostic.contains("snapshot") && report.contains("snapshot") &&
                                   diagnostic.at("snapshot") != report.at("snapshot");
                bool stale_candidate = false;
                if (!stale && found != index.end())
                    for (const auto* candidate : found->second) {
                        if (!context_compatible(*candidate, diagnostic)) continue;
                        if (stale_reason(*candidate, diagnostic, report)) stale_candidate = true;
                        else matches.push_back(candidate);
                    }
                if (matches.empty()) {
                    event["status"] = stale || stale_candidate ? "stale" : "missing-reason";
                    visited.insert(step.id);
                } else if (matches.size() != 1) {
                    event["status"] = "ambiguous-reason";
                    visited.insert(step.id);
                } else {
                    const auto& reason = *matches.front();
                    event["status"] = "available";
                    event["reason"] = reason;
                    event["positions"] = source_positions(reason);
                    visited.insert(step.id);
                    active.insert(step.id);
                    stack.push_back({step.id, {}, step.depth, true});
                    const auto children = references(reason);
                    for (auto it = children.rbegin(); it != children.rend(); ++it)
                        stack.push_back({*it, step.id, step.depth + 1, false});
                }
            }
            events.push_back(std::move(event));
        }
        result["diagnostics"].push_back(std::move(item));
    }
    return result;
}
}
