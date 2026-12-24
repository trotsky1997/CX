// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "cps.hpp"

#include <vector>

namespace cx::cps {

// Usage::tools contains spellings only. The resolver or package exporter supplies
// these identities alongside the resolved usage when component identity matters.
struct ToolIdentity {
    string package;
    string component;
    string configuration;
    string target;
};

struct ResolvedToolIdentity {
    string tool; // Exact spelling in Usage::tools.
    ToolIdentity identity;
};

// Describe the explicitly owned host runtime files for the resolved tools.
// The manifest uses package, files, and optional configuration fields. File
// records use kind=host-runtime, destination (or path), component and/or
// components, and optional configuration and target fields. A missing file
// configuration inherits the manifest configuration. Missing target and empty
// configuration fields apply to any matching identity when unambiguous.
//
// The returned object contains tools, missing and ambiguous arrays. Each tool
// retains its spelling and full identity and has a files array of relative
// paths. Evidence is also recorded at the top level. Only explicit host-runtime
// entries are included. No filesystem access or dependency discovery occurs.
Result<Json> tool_runtime_closure(const Usage&, const Json& manifest,
                                  const std::vector<ResolvedToolIdentity>&);

} // namespace cx::cps
