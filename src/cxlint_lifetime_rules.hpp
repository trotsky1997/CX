#pragma once

#include "cxlint_typed_rules.hpp"

#include <span>
#include <string_view>
#include <variant>
#include <vector>

namespace cx::lint {

// Each fact represents a compiler-established semantic condition. A rule never
// infers these conditions from token spelling or source text.
struct UseAfterMoveFact {
    SourceRange use;
    std::string_view object_name;
    bool object_was_moved = false;
    bool use_is_after_move = false;
};

struct DanglingReferenceReturnFact {
    SourceRange return_expression;
    std::string_view object_name;
    bool returns_reference = false;
    bool refers_to_local_storage = false;
    bool storage_dies_at_return = false;
    bool source_point = false;
};

struct RedundantMoveTemporaryFact {
    SourceRange expression;
    // The complete source span whose removal yields the intended expression.
    SourceRange removable_move;
    bool expression_is_temporary = false;
    bool move_is_redundant = false;
    bool removal_preserves_semantics = false;
};

struct DiscardedOwningResourceFact {
    SourceRange expression;
    std::string_view resource_type;
    bool owns_resource = false;
    bool result_is_discarded = false;
    bool destruction_loses_resource = false;
};

using LifetimeFact = std::variant<UseAfterMoveFact, DanglingReferenceReturnFact,
                                  RedundantMoveTemporaryFact,
                                  DiscardedOwningResourceFact>;

// Emits findings only for applicable explicit facts. The removal fix for a
// redundant move is attached only when the compiler has proved that removing
// that exact span preserves semantics. All ranges are checked against source.
std::vector<Finding> lifetime_rule_findings(std::string_view source,
                                            std::span<const LifetimeFact> facts);

} // namespace cx::lint
