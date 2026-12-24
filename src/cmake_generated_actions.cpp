// SPDX-License-Identifier: Apache-2.0
#include "native_workflow.hpp"
namespace cx {
Json cmake_generated_actions(const migration::Graph &graph, const Json &commands) {
    return migration::generated_action_specification(graph, commands);
}
}
