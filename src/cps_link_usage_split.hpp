// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "cps.hpp"

namespace cx::cps {

// One selected component in resolver link order. Usage is restricted to the
// modes enabled by the resolver for this component.
struct LinkUsageEntry {
    string name;
    string configuration;
    bool compile = false;
    bool link = false;
    bool runtime = false;
    Usage usage;
};

struct LinkUsageSplit {
    // Components reachable through public compile requirements contribute here.
    Usage public_usage;
    // Link/runtime-only components contribute here. Compile fields stay empty.
    Usage private_usage;
    // Full usage in resolver order, including repeated libraries and flags.
    Usage ordered_usage;
    // Retains component boundaries and ordering for consumers that need them.
    std::vector<LinkUsageEntry> entries;
};

// Partition the selected graph produced by resolve(). The packages and options
// must be the same ones used for that resolution. Errors are propagated without
// returning a partial partition.
Result<LinkUsageSplit> split_link_usage(const std::vector<Package>& packages,
                                       const Resolution& resolution,
                                       const ResolveOptions& options = {});

// Resolve the requested roots and partition their selected usage.
Result<LinkUsageSplit> resolve_link_usage_split(const std::vector<Package>& packages,
                                                const Strings& requested_components,
                                                const ResolveOptions& options = {});

} // namespace cx::cps
