#include "cxlint_typed_rules.hpp"

#include <string>
#include <type_traits>
#include <utility>

namespace cx::lint {
namespace {

bool valid(SourceRange range, std::string_view source) {
    return range.offset <= source.size() && range.length <= source.size() - range.offset;
}

} // namespace

std::vector<Finding> typed_rule_findings(std::string_view source,
                                         std::span<const TypedFact> facts) {
    std::vector<Finding> output;
    for (const auto& fact : facts) {
        std::visit([&](const auto& item) {
            using T = std::decay_t<decltype(item)>;
            if constexpr (std::is_same_v<T, IgnoredResultFact>) {
                if (!(item.nonvoid || item.nodiscard) || !valid(item.expression, source) ||
                    !valid(item.statement, source)) return;
                Finding finding{"cx.ignored-result",
                                item.nodiscard ? "nodiscard result is ignored" :
                                                 "non-void result is ignored"};
                finding.offset = item.expression.offset;
                finding.length = item.expression.length;
                if (item.standalone_expression_statement && item.expression.length != 0 &&
                    item.expression.offset >= item.statement.offset &&
                    item.expression.offset - item.statement.offset <= item.statement.length &&
                    item.expression.length <= item.statement.length -
                        (item.expression.offset - item.statement.offset)) {
                    const auto before = source.substr(item.statement.offset,
                        item.expression.offset - item.statement.offset);
                    const auto expression_end = item.expression.offset + item.expression.length;
                    const auto after = source.substr(expression_end,
                        item.statement.offset + item.statement.length - expression_end);
                    // A semantic fact cannot justify deleting other source
                    // tokens from the enclosing statement. Require whitespace
                    // around the complete expression followed by its semicolon.
                    const auto semicolon = after.find_first_not_of(" \t");
                    if (before.find_first_not_of(" \t") == std::string_view::npos &&
                        semicolon != std::string_view::npos && after[semicolon] == ';' &&
                        after.substr(semicolon + 1).find_first_not_of(" \t") == std::string_view::npos) {
                        std::string replacement(before);
                        replacement += "(void)(";
                        replacement.append(source.substr(item.expression.offset, item.expression.length));
                        replacement += ")";
                        replacement.append(after);
                        finding.edit = Edit{item.statement.offset, item.statement.length,
                                            std::move(replacement)};
                    }
                }
                output.push_back(std::move(finding));
            } else if constexpr (std::is_same_v<T, NarrowingFact>) {
                if (!item.value_may_change || !valid(item.conversion, source)) return;
                Finding finding{"cx.narrowing-conversion",
                                "conversion from " + std::string(item.source_type) +
                                " to " + std::string(item.destination_type) +
                                " may change the value"};
                finding.offset = item.conversion.offset;
                finding.length = item.conversion.length;
                output.push_back(std::move(finding));
            } else if constexpr (std::is_same_v<T, ImpossibleComparisonFact>) {
                if (!item.compiler_proved_impossible || !valid(item.comparison, source)) return;
                Finding finding{"cx.impossible-comparison",
                                item.explanation.empty() ? "comparison is impossible" :
                                                          std::string(item.explanation)};
                finding.offset = item.comparison.offset;
                finding.length = item.comparison.length;
                output.push_back(std::move(finding));
            } else if constexpr (std::is_same_v<T, UninitializedLocalReadFact>) {
                if (!item.possible_uninitialized || !valid(item.access, source)) return;
                std::string message = "local storage may be read before initialization";
                if (!item.slot_name.empty())
                    message = "local '" + std::string(item.slot_name) + "' may be read before initialization";
                Finding finding{"cx.uninitialized-local", std::move(message)};
                finding.offset = item.access.offset;
                finding.length = item.access.length;
                output.push_back(std::move(finding));
            } else if constexpr (std::is_same_v<T, NullableDereferenceFact>) {
                if (!item.possible_null || !valid(item.access, source)) return;
                Finding finding{"cx.nullable-dereference", item.explicit_null
                    ? "LowIR access uses an explicit null address"
                    : "LowIR access may use a null address"};
                finding.offset = item.access.offset;
                finding.length = item.access.length;
                output.push_back(std::move(finding));
            } else if constexpr (std::is_same_v<T, OptionalValueAccessFact>) {
                if (!item.receiverIsOptional || !item.directValueCall || item.engagedOnAllPaths ||
                    !valid(item.access, source)) return;
                Finding finding{"cx.optional.unchecked-value", "optional value access may throw"};
                finding.severity = Severity::warning;
                finding.offset = item.access.offset;
                finding.length = item.access.length;
                output.push_back(std::move(finding));
            } else if constexpr (std::is_same_v<T, LocalShadowFact>) {
                if (!(item.same_scope || item.nested_scope) || !item.distinct_semantic_identity ||
                    !valid(item.declaration, source)) return;
                Finding finding{"cx.local-shadow",
                                "local '" + std::string(item.name) + "' shadows '" +
                                std::string(item.hidden_declaration) + "'"};
                finding.offset = item.declaration.offset;
                finding.length = item.declaration.length;
                output.push_back(std::move(finding));
            } else if constexpr (std::is_same_v<T, UnreachableSourceFact>) {
                if (!item.unreachable || !valid(item.location, source)) return;
                Finding finding{"cx.control.unreachable", "LowIR identifies unreachable source"};
                finding.severity = Severity::warning;
                finding.offset = item.location.offset;
                finding.length = item.location.length;
                output.push_back(std::move(finding));
            }
        }, fact);
    }
    return output;
}

} // namespace cx::lint
