#pragma once

#include "cxlint.hpp"

#include <cstddef>
#include <span>
#include <string_view>
#include <vector>

namespace cx::lint {

inline constexpr std::string_view nodiscard_contract_rule = "CXLINT_NODISCARD_CONTRACT";

// Byte ranges in the original source buffer.
struct NnodiscardRange {
    std::size_t offset = 0;
    std::size_t length = 0;
};

enum class ResultContract {
    unknown,
    ordinary,
    nodiscard,
    mandatory_handling
};

enum class ResultUse {
    unknown,
    discarded,
    explicitly_discarded,
    consumed
};

// The provider supplies semantic facts for the result of a particular call.
// A discarded result must be proven to be a standalone expression statement.
// Explicit discard includes a deliberate void cast or equivalent suppression.
// The provider must classify macro expansions and ambiguous uses as unknown
// when it cannot establish the corresponding source ranges and semantics.
struct NnodiscardContractFact {
    NnodiscardRange expression;
    NnodiscardRange statement;
    ResultContract contract = ResultContract::unknown;
    ResultUse use = ResultUse::unknown;
    bool declared_by_provider = false;
    bool nonvoid_result = false;
    bool standalone_expression_statement = false;
    std::string_view reason;
    // Explicit producer point evidence, rather than an empty expression span.
    bool source_point = false;
};

// Reports proven, implicitly discarded results with an explicit required contract.
// Unknown facts, explicit discards and consumed results are omitted. No edits
// are proposed because choosing how to handle a result requires user intent.
// Caller integration: register nodiscard_contract_rule with supports_fix=false,
// obtain facts from the typed provider for this source, and append the returned
// findings to the ordinary analysis output before applying rule selection.
std::vector<Finding> nodiscard_contract_findings(
    std::string_view source, std::span<const NnodiscardContractFact> facts);

} // namespace cx::lint
