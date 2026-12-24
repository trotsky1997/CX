// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "msvc_incremental.hpp"

namespace cx::msvc {
struct MaterialIncrementalDecision {
    IncrementalDecision decision;
    Json explanation;
};

// The actual plan's explicit roles, bindings and ABI, without output states or
// file IO. Persisted alongside the existing successful action observation.
Json action_material_context(const Json& plan, std::size_t action_index);
// Merge actual compiler-discovered paths with explicit resolved IFC/generator
// bindings. Unknown compiler fields or unbound imports retain incomplete status.
Strings incremental_dependency_inputs(const Json& source_report,
                                      const Json& dependency_context = Json::object());
bool incremental_dependency_complete(const Json& source_report,
                                     const Json& dependency_context = Json::object());

// Uses only caller-provided observations, successful prior state and already
// executed preceding action rows. compare(...) and its legacy API are retained.
MaterialIncrementalDecision incremental_material_decision(
    const Json& plan, std::size_t action_index,
    const std::optional<ActionObservation>& previous, const ActionObservation& current,
    const Json& previous_state, const Json& preceding_actions, bool force = false);
} // namespace cx::msvc
