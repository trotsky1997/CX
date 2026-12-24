// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "msvc_dependency_report.hpp"
#include "msvc_incremental.hpp"

namespace cx::msvc {

// Explicit bindings supplied by the build graph. Names are logical spellings
// from the dependency report. No compatibility is inferred from a BMI path.
struct DependencyContext {
    Path directory;                  // Absolute compiler working directory.
    Path source;                     // Translation unit, relative to directory or absolute.
    ActionObservation action;        // Actual compiler action, including its environment.
    std::map<string, string> module_ifcs;
    std::map<string, string> header_ifcs;
    // Generated output path -> stable generator identity from the build graph.
    std::map<string, string> generated_by;
    // Opaque declared identities, such as compiler, SDK, generator or input IDs.
    std::map<string, string> identities;
};

using DependencyIdentities = std::map<string, string>;

// Build one unit's report from a loaded MSVC/P1689 document or the owning
// cx-msvc-dependency-report/1 result of parse_dependency_report. The optional
// previous identities are the last successful unit's declared identities.
// No files are opened, searched, statted or hashed. Relative paths are resolved
// lexically against directory. Missing IFC bindings remain explicitly unresolved.
// Reports can contain compiler arguments and paths; environment values are not
// included. Callers must supply all environment entries relevant to their action.
//
// Integration: after compile_action has produced the actual action metadata,
// populate DependencyContext from that action and its build graph bindings. Load
// the corresponding /sourceDependencies JSON in the caller, then call
// dependency_context_report(document, context, previous_identities). Persist
// context.identities only after a successful build. Feed resolved dependencies
// into the existing incremental observation machinery using observations already
// supplied by the caller. An unresolved IFC must be resolved by the build graph
// before treating the dependency list as complete.
Json dependency_context_report(const Json& document, const DependencyContext& context,
                               const std::optional<DependencyIdentities>& previous_identities = std::nullopt);

} // namespace cx::msvc
