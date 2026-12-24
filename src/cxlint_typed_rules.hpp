#pragma once

#include "cxlint.hpp"

#include <cstddef>
#include <span>
#include <string_view>
#include <variant>
#include <vector>

namespace cx::lint {

// Byte ranges refer to the original source buffer. Facts are supplied by CXC
// or a normalizer that can establish the stated semantic properties.
struct SourceRange {
    std::size_t offset = 0;
    std::size_t length = 0;
};

struct IgnoredResultFact {
    SourceRange expression;
    SourceRange statement;
    bool nonvoid = false;
    bool nodiscard = false;
    bool standalone_expression_statement = false;
};

struct NarrowingFact {
    SourceRange conversion;
    std::string_view source_type;
    std::string_view destination_type;
    bool value_may_change = false;
};

struct ImpossibleComparisonFact {
    SourceRange comparison;
    std::string_view explanation;
    bool compiler_proved_impossible = false;
};

struct LocalShadowFact {
    SourceRange declaration;
    std::string_view name;
    std::string_view hidden_declaration;
    bool same_scope = false;
    bool distinct_semantic_identity = false;
    bool nested_scope = false;
};

struct UninitializedLocalReadFact {
    SourceRange access;
    std::string_view slot_name;
    bool possible_uninitialized = false;
};

struct NullableDereferenceFact {
    SourceRange access;
    bool explicit_null = false;
    bool possible_null = false;
};

struct OptionalValueAccessFact {
    SourceRange access;
    bool receiverIsOptional = false;
    bool directValueCall = false;
    bool engagedOnAllPaths = false;
};

struct UnreachableSourceFact {
    SourceRange location;
    bool unreachable = false;
};

using TypedFact = std::variant<IgnoredResultFact, NarrowingFact,
                               ImpossibleComparisonFact, LocalShadowFact,
                               UninitializedLocalReadFact, NullableDereferenceFact,
                               UnreachableSourceFact, OptionalValueAccessFact>;

// Produces findings only from explicit, applicable facts. The source view is
// used to ensure ranges are in bounds before any fix candidate is emitted.
std::vector<Finding> typed_rule_findings(std::string_view source,
                                         std::span<const TypedFact> facts);

} // namespace cx::lint
