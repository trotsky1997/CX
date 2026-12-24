// SPDX-License-Identifier: Apache-2.0
#pragma once

#ifndef CX_HTTP_BUILDING_MODULE
#include "cx/core/prelude.hpp"
#include <cx/http/exchange.hpp>
#include <cx/http/headers.hpp>
#include <algorithm>
#include <cstddef>
#include <functional>
#include <optional>
#include <ranges>
#include <string>
#include <string_view>
#include <utility>
#include <vector>
#endif

namespace cx::http {

inline constexpr std::string_view kProblemMediaType = "application/problem+json";

/// Owned field-level error entry serialized under RFC 9457 extension member "errors".
struct ProblemFieldError {
    std::string path;
    std::string code;
    std::string message;
};

/// Owned RFC 9457 Problem Details payload.
/// All fields must contain explicit caller-provided data only; never auto-copy
/// exception text, raw payloads, or secrets.
struct Problem {
    std::string type = "about:blank";
    std::string title;
    unsigned status = 500;
    std::string detail;
    std::string instance;
    std::vector<ProblemFieldError> errors;
};

enum class ProblemErrorCode {
    invalid_status,
    invalid_utf8,
    invalid_header_input,
    header_error,
    too_many_errors,
    output_too_large,
};

struct ProblemError {
    ProblemErrorCode code = ProblemErrorCode::invalid_status;
    std::string field;
    std::optional<HeaderError> header_error;
};

struct ProblemSerializeOptions {
    std::size_t max_bytes = 65536;
    std::size_t max_errors = 64;
    std::size_t max_field_bytes = 0;
    bool require_error_status = false;
    bool emit_empty_errors = false;
};

struct ProblemResponseOptions {
    ProblemSerializeOptions serialize{};
    HeaderOptions header_options{};
    std::vector<Header> extra_headers;
    std::string version = "HTTP/1.1";
    std::string reason;
};

/// Returns the standard static HTTP reason phrase for common status codes, or empty if unknown.
std::string_view default_reason_phrase(unsigned status) noexcept;

/// Validates that `text` is well-formed UTF-8.
bool is_valid_utf8(std::string_view text) noexcept;

/// Serializes `problem` as bounded, RFC 8259-compliant RFC 9457 JSON.
Result<std::string, ProblemError> serialize_problem_json(
    const Problem& problem,
    const ProblemSerializeOptions& options = {});

/// Builds an HTTP Response with `application/problem+json` Content-Type and exact Content-Length.
Result<Response, ProblemError> build_problem_response(
    const Problem& problem,
    const ProblemResponseOptions& options = {});

/// Explicit caller-supplied conversion from a model error range to ProblemFieldError entries.
template <std::ranges::input_range Range, typename Convert>
std::vector<ProblemFieldError> adapt_model_errors(const Range& source, Convert&& convert) {
    std::vector<ProblemFieldError> out;
    if constexpr (std::ranges::sized_range<Range>) {
        out.reserve(std::ranges::size(source));
    }
    for (const auto& item : source) {
        out.push_back(std::invoke(convert, item));
    }
    return out;
}

/// Appends explicitly converted model errors onto `problem.errors`.
template <std::ranges::input_range Range, typename Convert>
void append_model_errors(Problem& problem, const Range& source, Convert&& convert) {
    if constexpr (std::ranges::sized_range<Range>) {
        problem.errors.reserve(problem.errors.size() + std::ranges::size(source));
    }
    for (const auto& item : source) {
        problem.errors.push_back(std::invoke(convert, item));
    }
}

/// Bounded variant of `append_model_errors` that stops and reports `too_many_errors` before exceeding `max_errors`.
template <std::ranges::input_range Range, typename Convert>
Result<void, ProblemError> append_model_errors_bounded(
    Problem& problem,
    const Range& source,
    Convert&& convert,
    std::size_t max_errors) {
    if (problem.errors.size() > max_errors) {
        return std::unexpected(ProblemError{
            ProblemErrorCode::too_many_errors,
            "errors",
            std::nullopt,
        });
    }
    if constexpr (std::ranges::sized_range<Range>) {
        const std::size_t target = std::min(max_errors, problem.errors.size() + std::ranges::size(source));
        problem.errors.reserve(target);
    }
    for (const auto& item : source) {
        if (problem.errors.size() >= max_errors) {
            return std::unexpected(ProblemError{
                ProblemErrorCode::too_many_errors,
                "errors",
                std::nullopt,
            });
        }
        problem.errors.push_back(std::invoke(convert, item));
    }
    return {};
}

/// Fluent builder for owned RFC 9457 Problem objects and HTTP Responses.
class ProblemBuilder {
public:
    ProblemBuilder() = default;
    explicit ProblemBuilder(
        unsigned status,
        std::string title = {},
        std::string type = "about:blank");

    ProblemBuilder& status(unsigned value);
    ProblemBuilder& type(std::string value);
    ProblemBuilder& title(std::string value);
    ProblemBuilder& detail(std::string value);
    ProblemBuilder& instance(std::string value);
    ProblemBuilder& add_error(std::string path, std::string code, std::string message);
    ProblemBuilder& add_error(ProblemFieldError error);

    template <std::ranges::input_range Range, typename Convert>
    ProblemBuilder& add_errors(const Range& source, Convert&& convert) {
        append_model_errors(problem_, source, std::forward<Convert>(convert));
        return *this;
    }

    ProblemBuilder& max_bytes(std::size_t limit);
    ProblemBuilder& max_errors(std::size_t limit);
    ProblemBuilder& max_field_bytes(std::size_t limit);
    ProblemBuilder& require_error_status(bool enabled = true);
    ProblemBuilder& emit_empty_errors(bool enabled = true);
    ProblemBuilder& header_options(HeaderOptions options);
    ProblemBuilder& header(std::string name, std::string value);
    ProblemBuilder& version(std::string value);
    ProblemBuilder& reason(std::string value);

    const Problem& problem() const& noexcept { return problem_; }
    Problem problem() && noexcept { return std::move(problem_); }

    Result<std::string, ProblemError> build_json() const;
    Result<Response, ProblemError> build_response() const;

private:
    Problem problem_{};
    ProblemResponseOptions options_{};
};

} // namespace cx::http
