// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "cps_runtime_stage.hpp"

namespace cx::cps {

enum class NativeComponentRole { interface_, static_, shared, tool, executable_ };

struct NativeComponentRuntimeNode {
    string id;
    NativeComponentRole role = NativeComponentRole::interface_;
    // IDs from the native component declaration, including tool dependencies.
    Strings dependencies;
    // Absolute installed runtime image. Required for shared components.
    Path installed_runtime;
    // Optional installed link artifact, including Windows import libraries.
    // This path is never delivered by the runtime planner.
    Path installed_link;
};

struct NativeComponentRuntimeGraph {
    std::vector<NativeComponentRuntimeNode> nodes;
    Strings roots;
    string configuration;
    string target;
};

struct NativeComponentRuntimeResult {
    std::optional<RuntimePlan> plan;
    string error;
    explicit operator bool() const { return plan.has_value(); }
};

// Select the declared target runtime closure from a CPS runtime plan. The
// candidate must have been produced by runtime_plan from resolved CPS Usage.
// The artifact report must describe a completed native build. Installed paths
// are supplied explicitly by the caller's installation mapping.
NativeComponentRuntimeResult native_component_runtime_plan(
    const NativeComponentRuntimeGraph&, const Json& artifact_report,
    const RuntimePlan& candidate, const RuntimePlanOptions&);

// Integration: populate graph nodes and dependency IDs from Plan::nodes and
// their declared native dependencies. Map native kinds to the roles above.
// Use the requested component IDs as roots and the build's configuration and
// target. Obtain artifact_report from native_artifact_report after linking.
// Map each shared product to its installed DLL, shared object or dylib using
// the same installation mapping used to publish CPS. Resolve CPS Usage for
// these components with the same configuration and target, then call
// runtime_plan(usage, options). Unwrap its successful result and pass it here.
// On success, pass *result.plan to stage_runtime with the same destination
// directory and the caller's explicit replacement choice. Report both stage
// errors and partial reports. No filesystem operations occur in this planner.

} // namespace cx::cps
