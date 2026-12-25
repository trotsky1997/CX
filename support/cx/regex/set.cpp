// SPDX-License-Identifier: Apache-2.0
#include <cx/regex/set.hpp>

#include <algorithm>
#include <memory>
#include <string>
#include <utility>
#include <variant>

namespace cx {
struct RegexSet::Impl {
    struct Clause {
        std::string id;
        RegexSetEngine engine;
        std::variant<Regex, LinearRegex> compiled;
    };
    std::vector<Clause> clauses;
};

RegexSet::RegexSet(std::unique_ptr<Impl> impl) noexcept : impl_(std::move(impl)) {}
RegexSet::~RegexSet() = default;
RegexSet::RegexSet(RegexSet&&) noexcept = default;
RegexSet& RegexSet::operator=(RegexSet&&) noexcept = default;

Result<RegexSet, RegexSetError> RegexSet::compile(
    std::span<const RegexSetClauseSpec> specs, RegexSetLimits limits) {
    if (specs.empty()) return std::unexpected(RegexSetError{RegexSetErrorCode::empty_set});
    if (specs.size() > limits.max_clauses)
        return std::unexpected(RegexSetError{RegexSetErrorCode::clause_limit});
    auto impl = std::make_unique<Impl>();
    impl->clauses.reserve(specs.size());
    for (std::size_t i = 0; i < specs.size(); ++i) {
        const auto& spec = specs[i];
        RegexSetError error{RegexSetErrorCode::invalid_name};
        error.clause_index = i; error.has_clause_index = true;
        if (spec.id.empty() || spec.id.size() > limits.max_id_bytes)
            return std::unexpected(error);
        for (unsigned char c : spec.id)
            if (!(c >= 'a' && c <= 'z') && !(c >= 'A' && c <= 'Z') &&
                !(c >= '0' && c <= '9') && c != '_' && c != '-' && c != '.')
                return std::unexpected(error);
        if (std::any_of(impl->clauses.begin(), impl->clauses.end(),
                        [&](const auto& c) { return c.id == spec.id; })) {
            error.code = RegexSetErrorCode::duplicate_name;
            return std::unexpected(error);
        }
        if (spec.engine == RegexSetEngine::ecmascript) {
            auto compiled = Regex::compile(spec.pattern, spec.options);
            if (!compiled) {
                error.code = RegexSetErrorCode::compile_error;
                error.regex_error = compiled.error();
                return std::unexpected(error);
            }
            impl->clauses.push_back({std::string(spec.id), spec.engine, std::move(*compiled)});
        } else {
            auto compiled = LinearRegex::compile(spec.pattern.utf8(), spec.linear_options);
            if (!compiled) {
                error.code = RegexSetErrorCode::compile_error;
                error.linear_error = compiled.error();
                return std::unexpected(error);
            }
            impl->clauses.push_back({std::string(spec.id), spec.engine, std::move(*compiled)});
        }
    }
    return RegexSet(std::move(impl));
}

Result<RegexSetMatch, RegexSetMatchError> RegexSet::match(
    TextView input, RegexSetMode mode, RegexSetOperation operation, std::stop_token stop) const {
    RegexSetMatch result;
    if (!impl_) return result;
    if (mode == RegexSetMode::all) result.matched = true;
    for (const auto& clause : impl_->clauses) {
        if (stop.stop_requested()) {
            RegexSetMatchError error;
            error.clause_id = clause.id; error.engine = clause.engine;
            if (clause.engine == RegexSetEngine::linear)
                error.linear_error = {LinearRegexErrorCode::cancelled, 0};
            else error.regex_error = {RegexErrorCode::cancelled};
            return std::unexpected(std::move(error));
        }
        std::optional<LinearRegexMatch> range;
        if (clause.engine == RegexSetEngine::linear) {
            const auto& regex = std::get<LinearRegex>(clause.compiled);
            auto found = operation == RegexSetOperation::search
                ? regex.search(input.utf8(), 0, stop) : regex.full_match(input.utf8(), stop);
            if (!found) {
                RegexSetMatchError error; error.clause_id = clause.id; error.engine = clause.engine;
                error.linear_error = found.error(); return std::unexpected(std::move(error));
            }
            if (*found) range = **found;
        } else {
            const auto& regex = std::get<Regex>(clause.compiled);
            auto found = operation == RegexSetOperation::search
                ? regex.search(input) : regex.full_match(input);
            if (stop.stop_requested())
                return std::unexpected(RegexSetMatchError{clause.id, clause.engine, {RegexErrorCode::cancelled}});
            if (!found) {
                RegexSetMatchError error; error.clause_id = clause.id; error.engine = clause.engine;
                error.regex_error = found.error(); return std::unexpected(std::move(error));
            }
            if (*found) range = LinearRegexMatch{(**found).whole.begin, (**found).whole.end};
        }
        const bool hit = range.has_value();
        if (hit) {
            result.clause_ids.push_back(clause.id);
            if (!result.first_range || range->begin < result.first_range->begin) result.first_range = range;
        }
        if (mode == RegexSetMode::any && hit) { result.matched = true; return result; }
        if (mode == RegexSetMode::all && !hit) { result.matched = false; return result; }
    }
    return result;
}

std::size_t RegexSet::size() const noexcept { return impl_ ? impl_->clauses.size() : 0; }
} // namespace cx
