// SPDX-License-Identifier: Apache-2.0
#pragma once
#ifndef CX_REGEX_BUILDING_MODULE
#include <cx/regex.hpp>
#include <cx/regex/linear.hpp>
#include <stop_token>
#include <string_view>
#endif

namespace cx {

enum class RegexSetEngine { ecmascript, linear };
enum class RegexSetMode { any, all };
enum class RegexSetOperation { search, full_match };
enum class RegexSetErrorCode { empty_set, clause_limit, invalid_name, duplicate_name, compile_error };

struct RegexSetClauseSpec {
    std::string_view id;
    TextView pattern;
    RegexSetEngine engine = RegexSetEngine::ecmascript;
    RegexOptions options{};
    LinearRegexOptions linear_options{};
};

struct RegexSetLimits {
    std::size_t max_clauses = 64;
    std::size_t max_id_bytes = 128;
};

struct RegexSetError {
    RegexSetErrorCode code;
    std::size_t clause_index = 0;
    bool has_clause_index = false;
    RegexError regex_error{RegexErrorCode::invalid_pattern};
    LinearRegexError linear_error{LinearRegexErrorCode::invalid_pattern};
};

struct RegexSetMatch {
    bool matched = false;
    std::vector<std::string> clause_ids;
    // Earliest start among matches visited before short circuit. Declaration order breaks ties.
    std::optional<LinearRegexMatch> first_range;
};

struct RegexSetClauseError {
    std::string clause_id;
    RegexSetEngine engine = RegexSetEngine::ecmascript;
    RegexError regex_error{RegexErrorCode::invalid_pattern};
    LinearRegexError linear_error{LinearRegexErrorCode::invalid_pattern};
};

struct RegexSetMatchError {
    std::string clause_id;
    RegexSetEngine engine = RegexSetEngine::ecmascript;
    RegexError regex_error{RegexErrorCode::invalid_pattern};
    LinearRegexError linear_error{LinearRegexErrorCode::invalid_pattern};
};

class RegexSet {
public:
    ~RegexSet();
    RegexSet(RegexSet&&) noexcept;
    RegexSet& operator=(RegexSet&&) noexcept;
    RegexSet(const RegexSet&) = delete;
    RegexSet& operator=(const RegexSet&) = delete;

    static Result<RegexSet, RegexSetError> compile(
        std::span<const RegexSetClauseSpec> clauses, RegexSetLimits limits = {});

    Result<RegexSetMatch, RegexSetMatchError> match(
        TextView input, RegexSetMode mode = RegexSetMode::any,
        RegexSetOperation operation = RegexSetOperation::search,
        std::stop_token stop = {}) const;

    std::size_t size() const noexcept;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
    explicit RegexSet(std::unique_ptr<Impl>) noexcept;
};

} // namespace cx
