// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "msvc_incremental_explain.hpp"
#include <map>
#include <string>
#include <vector>

namespace cx::msvc {

// IDs and edges are supplied by the owning build graph. A binding identifies
// the concrete output consumed by the destination action.
struct ChangedInputEdge {
    std::string producer;
    std::string consumer;
    std::string path;
};

struct ChangedInputGraph {
    std::vector<std::string> actions;
    std::vector<ChangedInputEdge> edges;
};

enum class ProducerResult { unchanged, changed, failed, unknown };
struct ProducerCompletion {
    std::string action;
    ProducerResult result = ProducerResult::unknown;
    // For changed results, the concrete outputs observed to change. An empty
    // list leaves the affected outputs unknown.
    std::vector<std::string> changed_outputs;
};

enum class ChangedInputStatus { unaffected, affected, unknown };
struct ChangedInputReason {
    std::string kind;
    std::string path;
    std::string producer;
    Json detail;
};
struct ActionChangedInputs {
    std::string action;
    ChangedInputStatus status = ChangedInputStatus::unknown;
    std::vector<ChangedInputReason> reasons;
    // Owns the original material explanation, including unrecognized fields.
    Json material_explanation;
};
struct ProjectChangedInputs {
    std::vector<ActionChangedInputs> actions;
    // Invalid references and ambiguous bindings are retained for the caller.
    std::vector<std::string> graph_issues;
};

// Reports are keyed by the graph's action IDs. Missing reports and unresolved
// producer results remain unknown. No filesystem access is performed.
// The returned value owns its strings and JSON independently of the arguments.
ProjectChangedInputs explain_project_changed_inputs(
    const ChangedInputGraph& graph,
    const std::map<std::string, MaterialIncrementalDecision>& reports,
    const std::vector<ProducerCompletion>& completions = {});

} // namespace cx::msvc
