#pragma once

#include "cxlint_typed_rules.hpp"

#include <cstdint>
#include <span>
#include <string_view>
#include <vector>

namespace cx::lint {

// A compiler-established origin relationship for an explicitly reported
// reference or view return. The identities must identify the same storage
// object, and both source ranges must refer to that object's owner declaration
// and the escaping return expression respectively. Unknown relationships must
// be omitted by the fact producer; this rule does not infer origins.
struct LocalReferenceOriginFact {
    SourceRange owner_declaration;
    SourceRange escape_expression;
    std::uint64_t owner_identity = 0;
    std::uint64_t escape_identity = 0;
    std::string_view owner_name;
    bool returns_reference_or_view = false;
    bool owner_is_local = false;
    bool owner_scope_ends_at_escape = false;
};

// Emits cx.local-reference-origin when an explicitly reported reference/view
// return has the same semantic identity as an owner in a local scope that ends
// at the escape. The finding is located on the return expression; the message
// includes the owner declaration's byte position. Invalid ranges and unknown
// or incomplete facts produce no finding.
std::vector<Finding> local_reference_origin_findings(
    std::string_view source, std::span<const LocalReferenceOriginFact> facts);

} // namespace cx::lint
