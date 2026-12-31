// SPDX-License-Identifier: Apache-2.0
#include "safety.hpp"

namespace cx {
namespace {
struct Diagnostic {
    const char *code;
    const char *category;
    const char *suggestion;
};
const Diagnostic catalogue[] = {
    {"CX1001", "allocation", "Use a value, container or std::make_unique."},
    {"CX1002", "allocation", "Keep the allocation in an owner and let RAII release it."},
    {"CX1003", "pointer_deref", "Accept a reference or a checked view with a valid owner."},
    {"CX1004", "pointer_arithmetic", "Use an iterator or a bounded range."},
    {"CX1005", "cast", "Preserve qualifiers and use a checked conversion or std::bit_cast."},
    {"CX1006", "raw_memory", "Use a bounded copy between ranges of live objects."},
    {"CX1007", "union", "Use std::variant and std::visit."},
    {"CX1008", "asm", "Isolate assembly in an audited platform adapter."},
    {"CX1009", "variadic", "Use a typed parameter pack."},
    {"CX1010", "unsafe_call", "Satisfy the callee preconditions in a reviewed wrapper."},
    {"CX1011", "ffi", "Expose a checked wrapper for the foreign or legacy API."},
    {"CX1012", "conversion", "Use an explicit named conversion with a range check."},
    {"CX1013", "control_flow", "Use structured control flow."},
    {"CX1014", "indirect_call", "Use a callable with a known contract."},
    {"CX1015", "concurrency", "Transfer owned data or use a synchronized object."},
    {"CX1016", "concurrency", "Avoid shared mutable state or use an appropriate atomic."},
    {"CX1100", "policy", "Use a verified interface without unsafe code."},
    {"CX1101", "policy", "Use a recognized capability name."},
    {"CX1102", "policy", "Specify the exact capability required by the operation."},
    {"CX1103", "policy", "Use one unsafe attribute per compound statement or function."},
    {"CX1104", "policy", "Replace or verify the legacy dependency."},
    {"CX1105", "policy", "Reduce the number of distinct unsafe regions."},
    {"CX1106", "policy", "Explain the safety preconditions with a SAFETY comment."},
    {"CX1107", "policy", "Have the new region independently reviewed against the baseline."},
    {"CX1108", "policy", "Request review of this exact region and its source."},
    {"CX1109", "policy", "Restore the reviewed compiler policy or request a new review."},
    {"CX1110", "policy", "Remove the source remapping or local suppression of safety checks."},
    {"CX2001", "borrow", "Finish using the first reference before creating a conflicting borrow."},
    {"CX2002", "move", "Reinitialize the owner or use the value before transferring ownership."},
    {"CX2003", "lifetime", "Copy the element or borrow it again after mutating the container."},
    {"CX2004", "lifetime",
     "Return an owning value or borrow from an input with a sufficient lifetime."},
    {"CX2005", "nullable", "Test the value before dereferencing it, or use checked access."},
    {"CX2006", "escape", "Capture owned values instead of escaping local references."},
    {"CX2007", "initialization", "Initialize the value on every reachable path before reading it."},
    {"CX2008", "borrow", "Finish using the borrow before modifying the owner."},
    {"CX2009", "lifetime", "Use a single owner and stop using aliases when storage is released."},
    {"CX2010", "nullable", "Provide live storage or guard the pointer before dereferencing it."},
    {"CX2011", "contract",
     "Describe every possible return source with one-based parameter indexes."},
    {"CX2099", "analysis", "Split this function into smaller verifiable functions."},
    {"CX3001", "bounds", "Keep the index below the array extent."},
    {"CX3002", "bounds", "Pass an explicit bound with the storage."},
    {"CX3003", "bounds", "Use a checked access such as .at() or a proven constant index."},
    {"CX3004", "arithmetic", "Use a nonzero integer divisor."},
    {"CX3005", "arithmetic", "Check division by zero and signed minimum divided by negative one."},
    {"CX3006", "arithmetic", "Choose a non-negative shift count below the promoted width."},
    {"CX3007", "arithmetic", "Use a checked shift operation."},
    {"CX3008", "arithmetic", "Use checked arithmetic or prove that the result is representable."},
    {"CX3009", "arithmetic", "Choose a wider type or a constant expression within range."},
    {"CX3010", "control_flow", "Return a value or terminate on every reachable path."},
};
} // namespace

Json diagnostic_advice(const string &code) {
    for (auto &r : catalogue)
        if (r.code == code)
            return {{"code", code},
                    {"category", r.category},
                    {"suggestions", Json::array({r.suggestion})}};
    return nullptr;
}

void annotate_safety(Json &rows) {
    if (!rows.is_array())
        return;
    size_t last = rows.size();
    for (size_t i = 0; i < rows.size(); i++) {
        auto &row = rows[i];
        string message = row.value("message", ""), code = row.value("code", "");
        if (message.starts_with("[CX") && message.size() > 7 && message[7] == ']')
            code = message.substr(1, 6);
        auto facts = diagnostic_advice(code);
        Json use = row.value("use", Json{{"file", row.value("source", "")},
                                         {"line", row.value("line", 0)},
                                         {"column", row.value("column", 0)}});
        if (!facts.is_null()) {
            row.update(facts);
            row["use"] = use;
            last = i;
        } else if (last < rows.size() && row.value("severity", "") == "note") {
            if (message.starts_with("value or borrow originates here"))
                rows[last]["origin"] = use;
            if (message.starts_with("state changed here"))
                rows[last]["invalidation"] = use;
        } else
            last = rows.size();
    }
}

} // namespace cx
