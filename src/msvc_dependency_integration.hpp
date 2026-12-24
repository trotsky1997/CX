// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "msvc_dependency_context.hpp"
namespace cx::msvc {
// Builds bindings from the action actually scheduled by make_plan. No file IO.
DependencyContext action_dependency_context(const Json& plan,const Json& action,
                                             const ActionObservation& observation);
}
