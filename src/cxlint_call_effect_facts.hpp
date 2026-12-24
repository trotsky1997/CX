#pragma once

#include "cxlint.hpp"

#include <cstddef>
#include <span>
#include <string_view>
#include <vector>

namespace cx::lint {

// Byte ranges refer to the original source buffer. These records are semantic
// facts supplied by CXC; this rule does not discover call effects from spelling.
struct CallEffectRange {
    std::size_t offset = 0;
    std::size_t length = 0;
};

enum class CallEffectDisposition {
    // CXC explicitly proved that the call's nodiscard result was discarded.
    ignored_nodiscard_result,

    // CXC explicitly proved that the call is non-returning. This is omitted
    // because a non-returning call has no result whose use can be diagnosed.
    known_non_returning_call
};

struct CallEffectFact {
    CallEffectRange call;
    CallEffectRange statement;
    CallEffectDisposition disposition =
        CallEffectDisposition::ignored_nodiscard_result;

    // True only when the relevant effect comes from a CXC-declared fact.
    // Facts without this provenance are intentionally ignored.
    bool declared_by_cxc = false;

    // For ignored_nodiscard_result, CXC must also prove the call is a
    // standalone expression statement and that its result is non-void.
    bool standalone_expression_statement = false;
    bool nonvoid_result = false;
};

// Stable rule identifiers for consumers that need to report an explicit
// omission alongside ordinary findings.
inline constexpr std::string_view ignored_nodiscard_call_rule = "CXLINT_CALL_NODISCARD";
inline constexpr std::string_view known_non_returning_call_omission =
    "CXLINT_CALL_NORETURN_OMITTED";

struct CallEffectAnalysis {
    std::vector<Finding> findings;
    std::vector<CallEffectRange> omitted_non_returning_calls;
};

// Produces findings only for in-bounds calls whose applicable semantic facts
// are explicitly declared by CXC. It never infers an effect from source text.
CallEffectAnalysis call_effect_findings(std::string_view source,
                                        std::span<const CallEffectFact> facts);

} // namespace cx::lint
