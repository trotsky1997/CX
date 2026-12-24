#pragma once

#include "cxlint_typed_rules.hpp"

#include <span>
#include <string_view>
#include <vector>

namespace cx::lint {

inline constexpr std::string_view noexcept_throw_rule_id = "CXLINT-NOEXCEPT-THROW";

// These states must be established by CXC semantic analysis or a normalizer.
enum class NoexceptBoundaryState { unknown, potentially_throwing, nonthrowing };
enum class ThrowEscapeState { unknown, contained, escapes_boundary };

struct NoexceptThrowFact {
    // Exact source range of the throw expression, in bytes.
    SourceRange throw_expression;
    // The boundary is the one the exception would escape from.
    NoexceptBoundaryState boundary = NoexceptBoundaryState::unknown;
    ThrowEscapeState escape = ThrowEscapeState::unknown;
};

// Emits a warning only when the boundary is proven nonthrowing and the
// exception is proven to escape it. Invalid and empty ranges are omitted.
// No source spelling is used to establish semantic properties.
std::vector<Finding> noexcept_rule_findings(std::string_view source,
                                            std::span<const NoexceptThrowFact> facts);

} // namespace cx::lint
