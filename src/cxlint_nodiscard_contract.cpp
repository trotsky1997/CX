#include "cxlint_nodiscard_contract.hpp"

#include <utility>

namespace cx::lint {
namespace {

bool valid_range(NnodiscardRange range, std::size_t size) noexcept {
    return range.offset <= size &&
           range.length <= size - range.offset;
}

bool contains(NnodiscardRange outer, NnodiscardRange inner) noexcept {
    return inner.offset >= outer.offset &&
           inner.offset - outer.offset <= outer.length &&
           inner.length <= outer.length - (inner.offset - outer.offset);
}

} // namespace

std::vector<Finding> nodiscard_contract_findings(
    std::string_view source, std::span<const NnodiscardContractFact> facts) {
    std::vector<Finding> findings;
    for (const auto& fact : facts) {
        if (!fact.declared_by_provider || !fact.nonvoid_result ||
            !fact.standalone_expression_statement || fact.use != ResultUse::discarded ||
            (fact.contract != ResultContract::nodiscard &&
             fact.contract != ResultContract::mandatory_handling)) {
            continue;
        }
        const bool point = fact.source_point && fact.expression.length == 0 &&
            fact.statement.length == 0 && fact.expression.offset == fact.statement.offset &&
            fact.expression.offset < source.size() &&
            (static_cast<unsigned char>(source[fact.expression.offset]) & 0xc0) != 0x80;
        if (!valid_range(fact.expression, source.size()) ||
            !valid_range(fact.statement, source.size()) ||
            !contains(fact.statement, fact.expression) ||
            (!point && (fact.expression.length == 0 || fact.statement.length == 0))) {
            continue;
        }
        std::string message = fact.contract == ResultContract::nodiscard
            ? "Discarded result marked nodiscard."
            : "Discarded result requiring handling.";
        if (!fact.reason.empty()) {
            message += ' ';
            message += fact.reason;
        }
        findings.push_back(Finding{std::string(nodiscard_contract_rule), std::move(message),
                                   Severity::warning, fact.expression.offset,
                                   fact.expression.length, std::nullopt});
    }
    return findings;
}

} // namespace cx::lint
