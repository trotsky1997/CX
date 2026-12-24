// SPDX-License-Identifier: Apache-2.0
#include "cps_version_expression.hpp"

#include <algorithm>
#include <cctype>

namespace cx::cps {
namespace {

class ExpressionEvaluator {
public:
    ExpressionEvaluator(const Package& package, std::string_view input,
                        VersionExpressionLimits limits)
        : package_(package), input_(input), limits_(limits) {}

    Result<bool> evaluate() {
        if (input_.size() > limits_.max_bytes)
            return fail("cps-limit", "version expression exceeds byte limit");
        skip_space();
        if (at_end()) return true;
        auto result = parse_or(0);
        if (!result) return result;
        skip_space();
        if (!at_end()) return fail("cps-version-expression", "unexpected token");
        return result;
    }

private:
    const Package& package_;
    std::string_view input_;
    VersionExpressionLimits limits_;
    std::size_t pos_ = 0;
    std::size_t nodes_ = 0;

    bool at_end() const { return pos_ == input_.size(); }

    void skip_space() {
        while (!at_end() && std::isspace(static_cast<unsigned char>(input_[pos_])))
            ++pos_;
    }

    bool consume(std::string_view token) {
        skip_space();
        if (input_.substr(pos_, token.size()) != token) return false;
        pos_ += token.size();
        return true;
    }

    Error make_error(string code, string message) const {
        message += " at byte " + std::to_string(pos_);
        return {std::move(code), std::move(message), package_.descriptor};
    }

    std::unexpected<Error> fail(string code, string message) const {
        return std::unexpected(make_error(std::move(code), std::move(message)));
    }

    Result<void> count_node() {
        if (nodes_ >= limits_.max_nodes)
            return fail("cps-limit", "version expression exceeds node limit");
        ++nodes_;
        return {};
    }

    Result<bool> parse_or(std::size_t depth) {
        auto lhs = parse_and(depth);
        if (!lhs) return lhs;
        while (consume("||")) {
            auto count = count_node();
            if (!count) return std::unexpected(count.error());
            auto rhs = parse_and(depth);
            if (!rhs) return rhs;
            *lhs = *lhs || *rhs;
        }
        return lhs;
    }

    Result<bool> parse_and(std::size_t depth) {
        auto lhs = parse_primary(depth);
        if (!lhs) return lhs;
        while (consume("&&")) {
            auto count = count_node();
            if (!count) return std::unexpected(count.error());
            auto rhs = parse_primary(depth);
            if (!rhs) return rhs;
            *lhs = *lhs && *rhs;
        }
        return lhs;
    }

    Result<bool> parse_primary(std::size_t depth) {
        if (consume("(")) {
            // The hard ceiling also bounds stack use when callers supply large limits.
            if (depth >= std::min(limits_.max_depth, std::size_t{64}))
                return fail("cps-limit", "version expression exceeds nesting limit");
            auto count = count_node();
            if (!count) return std::unexpected(count.error());
            auto value = parse_or(depth + 1);
            if (!value) return value;
            if (!consume(")")) return fail("cps-version-expression", "expected closing parenthesis");
            return value;
        }

        auto count = count_node();
        if (!count) return std::unexpected(count.error());
        std::string_view op;
        for (const auto candidate : {std::string_view("=="), std::string_view("!="),
                                     std::string_view("<="), std::string_view(">="),
                                     std::string_view("<"), std::string_view(">")}) {
            if (consume(candidate)) {
                op = candidate;
                break;
            }
        }
        skip_space();
        const auto start = pos_;
        while (!at_end()) {
            const auto c = static_cast<unsigned char>(input_[pos_]);
            if (std::isspace(c) || std::string_view("()&|=!<>").find(static_cast<char>(c)) != std::string_view::npos)
                break;
            ++pos_;
        }
        if (start == pos_) return fail("cps-version-expression", "expected version literal");
        const auto version = input_.substr(start, pos_ - start);
        if (op.empty() || op == "==" || op == "!=") {
            auto match = version_matches(package_, version, !op.empty());
            if (!match) return with_source(match.error());
            return op == "!=" ? !*match : *match;
        }
        if (package_.version.empty()) return false;
        auto order = compare_version(package_.version, version, package_.version_schema);
        if (!order) return with_source(order.error());
        if (op == "<") return *order < 0;
        if (op == "<=") return *order <= 0;
        if (op == ">") return *order > 0;
        return *order >= 0;
    }

    std::unexpected<Error> with_source(Error error) const {
        if (error.source.empty()) error.source = package_.descriptor;
        return std::unexpected(std::move(error));
    }
};

} // namespace

Result<bool> evaluate_version_expression(const Package& package,
                                         std::string_view expression,
                                         VersionExpressionLimits limits) {
    return ExpressionEvaluator(package, expression, limits).evaluate();
}
Result<bool> version_requirement_matches(const Package& package, std::string_view requirement,
                                         bool exact, VersionExpressionLimits limits) {
    auto expression = requirement;
    while (!expression.empty() && (expression.front() == ' ' || expression.front() == '\t' || expression.front() == '\r' || expression.front() == '\n')) expression.remove_prefix(1);
    const bool explicit_expression = !expression.empty() &&
        (expression.front() == '<' || expression.front() == '>' || expression.front() == '=' || expression.front() == '!' || expression.front() == '(' ||
         expression.find("&&") != std::string_view::npos || expression.find("||") != std::string_view::npos);
    if (exact || !explicit_expression) return version_matches(package, requirement, exact);
    return evaluate_version_expression(package, expression, limits);
}

} // namespace cx::cps
