#include "cxlint_local_reference_origin.hpp"

#include <string>
#include <utility>

namespace cx::lint {
namespace {

bool valid(SourceRange range, std::string_view source) {
    return range.offset <= source.size() &&
           range.length <= source.size() - range.offset;
}

} // namespace

std::vector<Finding> local_reference_origin_findings(
    std::string_view source, std::span<const LocalReferenceOriginFact> facts) {
    std::vector<Finding> output;
    for (const auto& fact : facts) {
        if (!fact.returns_reference_or_view || !fact.owner_is_local ||
            !fact.owner_scope_ends_at_escape || fact.owner_identity == 0 ||
            fact.owner_identity != fact.escape_identity ||
            !valid(fact.owner_declaration, source) ||
            !valid(fact.escape_expression, source)) {
            continue;
        }

        std::string message = "returned reference or view refers to local storage declared at byte " +
                              std::to_string(fact.owner_declaration.offset);
        if (!fact.owner_name.empty()) {
            message = "returned reference or view refers to local '" +
                      std::string(fact.owner_name) + "' declared at byte " +
                      std::to_string(fact.owner_declaration.offset);
        }

        Finding finding{"cx.local-reference-origin", std::move(message)};
        finding.severity = Severity::error;
        finding.offset = fact.escape_expression.offset;
        finding.length = fact.escape_expression.length;
        output.push_back(std::move(finding));
    }
    return output;
}

} // namespace cx::lint
