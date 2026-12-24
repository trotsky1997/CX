// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "cps.hpp"

namespace cx::cps {

struct VersionExpressionLimits {
    std::size_t max_bytes = 4096;
    std::size_t max_nodes = 256;
    std::size_t max_depth = 32;
};

// Evaluate a version requirement against a package.
// An empty expression imposes no version requirement. A bare version uses
// version_matches(package, version, false). Explicit == and != use exact
// version matching. <, <=, > and >= use compare_version with the package schema.
// Parentheses group expressions. && binds more tightly than ||.
// All branches are checked, including branches that cannot change the result.
// Version literals cannot contain whitespace, parentheses or operator characters.
Result<bool> evaluate_version_expression(
    const Package& package, std::string_view expression,
    VersionExpressionLimits limits = {});
// Normal CX consumer path. Bare requirements and exact opaque/custom strings
// retain version_matches semantics; explicit comparison/group/boolean syntax
// selects the bounded expression evaluator when exact is false.
Result<bool> version_requirement_matches(const Package&, std::string_view requirement,
                                         bool exact = false, VersionExpressionLimits limits = {});

} // namespace cx::cps
