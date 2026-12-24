// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "cps.hpp"
#include <cstddef>
#include <optional>
#include <string>
#include <vector>

namespace cx::cps {

enum class NativeAbiStatus { compatible, incompatible, unknown };

struct NativeAbiResult {
    NativeAbiStatus status = NativeAbiStatus::unknown;
    std::vector<std::string> reasons;
};

struct NativeAbiSelection {
    NativeAbiStatus status = NativeAbiStatus::unknown;
    std::optional<std::size_t> index;
    std::vector<NativeAbiResult> candidates;
};

// Pure comparison of one explicit CPS component and the consuming target.
// Component metadata uses x_cx_native_abi with optional string fields
// architecture, abi, crt, configuration, role and toolset. The target uses
// the same fields. Missing or unrecognized required values remain unknown.
// Component type is the ordinary CPS type. An interface has no binary ABI.
// No filesystem, environment, compiler or artifact inspection is performed.
NativeAbiResult native_abi_compatibility(const Json& component, const Json& target);

// Candidates are explicit component records in caller preference order.
// Select the first proven compatible record. Unknown candidates are never
// selected. If none match, unknown takes precedence over incompatible.
NativeAbiSelection select_native_abi(const std::vector<Json>& components, const Json& target);

} // namespace cx::cps
