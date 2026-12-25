#include "cxlint_lifetime_rules.hpp"

#include <string>
#include <type_traits>
#include <utility>

namespace cx::lint {
namespace {

bool valid(SourceRange range, std::string_view source) {
    if (range.length == 0 || range.offset > source.size() ||
        range.length > source.size() - range.offset) return false;
    const auto boundary = [&](std::size_t at) {
        return at == source.size() || (static_cast<unsigned char>(source[at]) & 0xc0) != 0x80;
    };
    return boundary(range.offset) && boundary(range.offset + range.length);
}

} // namespace

std::vector<Finding> lifetime_rule_findings(std::string_view source,
                                            std::span<const LifetimeFact> facts) {
    std::vector<Finding> output;
    for (const auto& fact : facts) {
        std::visit([&](const auto& item) {
            using T = std::decay_t<decltype(item)>;
            if constexpr (std::is_same_v<T, UseAfterMoveFact>) {
                if (!item.object_was_moved || !item.use_is_after_move ||
                    !valid(item.use, source)) return;
                std::string message = "use of object after move";
                if (!item.object_name.empty())
                    message = "use of '" + std::string(item.object_name) + "' after move";
                Finding finding{"cx.use-after-move", std::move(message)};
                finding.offset = item.use.offset;
                finding.length = item.use.length;
                output.push_back(std::move(finding));
            } else if constexpr (std::is_same_v<T, DanglingReferenceReturnFact>) {
                const auto range = item.return_expression;
                const bool point = item.source_point && range.length == 0 &&
                    range.offset < source.size() &&
                    (static_cast<unsigned char>(source[range.offset]) & 0xc0) != 0x80;
                if (!item.returns_reference || !item.refers_to_local_storage ||
                    !item.storage_dies_at_return || (!point && !valid(range, source))) return;
                std::string message = "returning a reference to storage that dies at return";
                if (!item.object_name.empty())
                    message = "returning a reference to local '" +
                              std::string(item.object_name) + "'";
                Finding finding{"cx.dangling-reference-return", std::move(message)};
                finding.severity = Severity::error;
                finding.offset = item.return_expression.offset;
                finding.length = item.return_expression.length;
                output.push_back(std::move(finding));
            } else if constexpr (std::is_same_v<T, RedundantMoveTemporaryFact>) {
                if (!item.expression_is_temporary || !item.move_is_redundant ||
                    !valid(item.expression, source) || !valid(item.removable_move, source)) return;
                Finding finding{"cx.redundant-move-temporary",
                                "explicit move of a temporary is redundant"};
                finding.offset = item.expression.offset;
                finding.length = item.expression.length;
                if (item.removal_preserves_semantics)
                    finding.edit = Edit{item.removable_move.offset,
                                        item.removable_move.length, {}};
                output.push_back(std::move(finding));
            } else if constexpr (std::is_same_v<T, DiscardedOwningResourceFact>) {
                if (!item.owns_resource || !item.result_is_discarded ||
                    !item.destruction_loses_resource || !valid(item.expression, source)) return;
                std::string message = "owning resource is discarded and destroyed";
                if (!item.resource_type.empty())
                    message = "owning resource of type '" + std::string(item.resource_type) +
                              "' is discarded and destroyed";
                Finding finding{"cx.discarded-owning-resource", std::move(message)};
                finding.offset = item.expression.offset;
                finding.length = item.expression.length;
                output.push_back(std::move(finding));
            }
        }, fact);
    }
    return output;
}

} // namespace cx::lint
