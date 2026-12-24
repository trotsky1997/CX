// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "cps_native_abi_selection.hpp"

namespace cx::cps {

// A candidate identifies a component in the supplied packages. The request is
// the resolver spelling for that component and configuration. Candidates are
// ordered by caller preference.
struct DependencyComponentCandidate {
    string package;
    string component;
    string configuration;
    string request;
};

struct DependencyComponentEvidence {
    DependencyComponentCandidate candidate;
    NativeAbiResult abi;
    std::optional<Error> resolution_error;
    std::optional<Resolution> resolution;
};

struct DependencyComponentSelection {
    NativeAbiStatus status = NativeAbiStatus::unknown;
    std::optional<std::size_t> index;
    std::vector<DependencyComponentEvidence> candidates;
};

// Compare explicit component metadata with target and resolve each candidate's
// request using only the supplied packages. The request must identify the same
// component and configuration as the candidate. Resolution failures are retained
// as evidence and cannot produce a selection. Unknown evidence takes precedence
// over incompatibility when no candidate is selected.
DependencyComponentSelection select_dependency_component(
    const std::vector<Package>& packages,
    const std::vector<DependencyComponentCandidate>& candidates,
    const Json& target,
    const ResolveOptions& options = {});

} // namespace cx::cps
