// SPDX-License-Identifier: Apache-2.0
#include "msvc_project_changed_inputs.hpp"
#include <algorithm>
#include <set>
#include <utility>

namespace cx::msvc {
namespace {
using Status = ChangedInputStatus;

void add_reason(ActionChangedInputs& action, ChangedInputReason reason) {
    const auto same = [&](const ChangedInputReason& r) {
        return r.kind == reason.kind && r.path == reason.path &&
            r.producer == reason.producer && r.detail == reason.detail;
    };
    if (std::none_of(action.reasons.begin(), action.reasons.end(), same))
        action.reasons.push_back(std::move(reason));
}

// The material explanation contains file change rows with path, direction,
// roles and changes. Walk nested containers so the enclosing report can grow
// without discarding file evidence. Keep each complete row as evidence.
void collect_inputs(const Json& value, ActionChangedInputs& action) {
    if (value.is_object()) {
        if (value.contains("path") && value.at("path").is_string() &&
            value.contains("direction") && value.at("direction") == "input" &&
            value.contains("changes") && !value.at("changes").empty()) {
            add_reason(action, {"input_changed", value.at("path").get<std::string>(), {}, value});
            return;
        }
        for (auto it = value.begin(); it != value.end(); ++it)
            collect_inputs(it.value(), action);
    } else if (value.is_array()) {
        for (const auto& item : value) collect_inputs(item, action);
    }
}

// A known cause establishes impact even if other causes remain unknown.
Status combine(Status a, Status b) {
    if (a == Status::affected || b == Status::affected) return Status::affected;
    if (a == Status::unknown || b == Status::unknown) return Status::unknown;
    return Status::unaffected;
}
}

ProjectChangedInputs explain_project_changed_inputs(
    const ChangedInputGraph& graph,
    const std::map<std::string, MaterialIncrementalDecision>& reports,
    const std::vector<ProducerCompletion>& completions) {
    ProjectChangedInputs result;
    std::map<std::string, std::size_t> index;
    for (const auto& id : graph.actions) {
        if (index.contains(id)) {
            result.graph_issues.push_back("duplicate action: " + id);
            continue;
        }
        index.emplace(id, result.actions.size());
        ActionChangedInputs action;
        action.action = id;
        const auto report = reports.find(id);
        if (report == reports.end()) {
            add_reason(action, {"missing_material_report", {}, {}, nullptr});
        } else {
            action.material_explanation = report->second.explanation;
            action.status = report->second.decision.rebuild ? Status::affected : Status::unaffected;
            collect_inputs(action.material_explanation, action);
            for (const auto& reason : report->second.decision.reasons)
                add_reason(action, {"material_decision", {}, {}, reason});
        }
        result.actions.push_back(std::move(action));
    }

    std::map<std::string, ProducerCompletion> completed;
    std::set<std::string> ambiguous;
    for (const auto& completion : completions) {
        if (!index.contains(completion.action)) {
            result.graph_issues.push_back("unknown completion action: " + completion.action);
            continue;
        }
        if (!completed.emplace(completion.action, completion).second) {
            ambiguous.insert(completion.action);
            result.graph_issues.push_back("duplicate completion: " + completion.action);
        }
    }

    std::vector<ChangedInputEdge> edges;
    std::map<std::pair<std::string, std::string>, std::string> bindings;
    for (const auto& edge : graph.edges) {
        if (!index.contains(edge.producer) || !index.contains(edge.consumer) || edge.path.empty()) {
            result.graph_issues.push_back("invalid edge: " + edge.producer + " -> " + edge.consumer + " [" + edge.path + "]");
            if (index.contains(edge.consumer)) {
                auto& consumer = result.actions[index.at(edge.consumer)];
                consumer.status = combine(consumer.status, Status::unknown);
                add_reason(consumer, {"unresolved_edge", edge.path, edge.producer, nullptr});
            }
            continue;
        }
        const auto key = std::make_pair(edge.consumer, edge.path);
        auto [it, inserted] = bindings.emplace(key, edge.producer);
        if (!inserted && it->second != edge.producer) {
            result.graph_issues.push_back("multiple producers: " + edge.consumer + " [" + edge.path + "]");
            auto& consumer = result.actions[index.at(edge.consumer)];
            consumer.status = combine(consumer.status, Status::unknown);
            add_reason(consumer, {"ambiguous_producer", edge.path, {}, nullptr});
        }
        edges.push_back(edge);
    }

    // Propagate potential impact through explicit edges. Completion observations
    // take precedence over predictions for the corresponding producer output.
    // Each status can only move upward in the unaffected/unknown/affected order.
    bool changed;
    do {
        changed = false;
        for (const auto& edge : edges) {
            auto& consumer = result.actions[index.at(edge.consumer)];
            const auto& producer = result.actions[index.at(edge.producer)];
            Status impact = Status::unaffected;
            std::string kind;
            const auto completion = completed.find(edge.producer);
            if (ambiguous.contains(edge.producer)) {
                impact = Status::unknown;
                kind = "ambiguous_completion";
            } else if (completion != completed.end()) {
                const auto& observation = completion->second;
                switch (observation.result) {
                case ProducerResult::unchanged: break;
                case ProducerResult::changed:
                    if (observation.changed_outputs.empty()) {
                        impact = Status::unknown;
                        kind = "unknown_changed_outputs";
                    } else if (std::find(observation.changed_outputs.begin(), observation.changed_outputs.end(), edge.path) != observation.changed_outputs.end()) {
                        impact = Status::affected;
                        kind = "producer_output_changed";
                    }
                    break;
                case ProducerResult::failed:
                    impact = Status::unknown;
                    kind = "producer_failed";
                    break;
                case ProducerResult::unknown:
                    impact = Status::unknown;
                    kind = "producer_completion_unknown";
                    break;
                }
            } else if (producer.status != Status::unaffected) {
                impact = Status::unknown;
                kind = producer.status == Status::affected ? "producer_may_change" : "producer_unknown";
            }
            const auto next = combine(consumer.status, impact);
            if (next != consumer.status) {
                consumer.status = next;
                changed = true;
            }
            if (!kind.empty()) add_reason(consumer, {kind, edge.path, edge.producer, nullptr});
        }
    } while (changed);
    return result;
}
} // namespace cx::msvc
