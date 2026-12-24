#pragma once
// SPDX-License-Identifier: Apache-2.0
// Optional header-only bounded JSON Lines model parsing and serialization
// built on cx::model::validate_json<T> and cx::model::dump_json<T>. Baseline
// cxcore headers do not include this header or depend on cx-model/JSON.
#ifndef CX_CORE_JSON_LINES_BUILDING_MODULE
#include <cx/core/model.hpp>

#include <concepts>
#include <cstddef>
#include <expected>
#include <initializer_list>
#include <limits>
#include <optional>
#include <ranges>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <vector>
#endif

namespace cx {

enum class JsonLinesErrorCode {
    total_bytes_exceeded,
    line_bytes_exceeded,
    record_limit_exceeded,
    line_limit_exceeded,
    output_bytes_exceeded,
    invalid_serialized_framing,
};

enum class JsonLinesLimitKind {
    none,
    total_bytes,
    line_bytes,
    record_limit,
    line_limit,
    output_bytes,
};

struct JsonLinesError {
    JsonLinesErrorCode code{};
    std::string message;
    std::optional<std::size_t> line_number;
    std::optional<std::size_t> row_index;
    std::size_t limit = 0;
    std::size_t actual = 0;
};

namespace detail {

inline constexpr std::size_t default_max_total_bytes = 16u * 1024u * 1024u;
inline constexpr std::size_t default_max_line_bytes = 1024u * 1024u;
inline constexpr std::size_t default_max_records = 100'000u;
inline constexpr std::size_t default_max_lines = 1'000'000u;
inline constexpr std::size_t default_max_output_bytes = 16u * 1024u * 1024u;

template <typename Opts>
constexpr void apply_max_bytes_limit(Opts &opts, std::size_t limit) noexcept {
    if constexpr (requires { opts.max_bytes.has_value(); *opts.max_bytes; }) {
        if (!opts.max_bytes.has_value() || *opts.max_bytes > limit) {
            opts.max_bytes = limit;
        }
    } else if constexpr (requires { opts.max_bytes = limit; opts.max_bytes > limit; }) {
        if (opts.max_bytes > limit) {
            opts.max_bytes = limit;
        }
    }
}

[[nodiscard]] constexpr bool is_blank_line(std::string_view line) noexcept {
    for (const char ch : line) {
        if (ch != ' ' && ch != '\t' && ch != '\r') {
            return false;
        }
    }
    return true;
}

[[nodiscard]] inline JsonLinesError make_limit_error(
    JsonLinesErrorCode code,
    std::string_view message,
    std::optional<std::size_t> line_number,
    std::optional<std::size_t> row_index,
    std::size_t limit,
    std::size_t actual) {
    return JsonLinesError{
        .code = code,
        .message = std::string(message),
        .line_number = line_number,
        .row_index = row_index,
        .limit = limit,
        .actual = actual,
    };
}

[[nodiscard]] constexpr std::size_t saturating_add_line_bytes(
    std::size_t current_size,
    std::size_t line_size) noexcept {
    constexpr std::size_t max_sz = (std::numeric_limits<std::size_t>::max)();
    if (line_size >= max_sz - current_size) {
        return max_sz;
    }
    return current_size + line_size + 1;
}

} // namespace detail

struct JsonLinesParseOptions {
    bool skip_blank_lines = true;
    bool continue_on_error = false;
    bool allow_partial = false;
    std::size_t max_total_bytes = detail::default_max_total_bytes;
    std::size_t max_line_bytes = detail::default_max_line_bytes;
    std::size_t max_records = detail::default_max_records;
    std::size_t max_lines = detail::default_max_lines;
    model::options model_options{};
};

template <typename T>
struct JsonLinesRecord {
    std::size_t line_number = 0;
    Result<T, model::validation_error> value;

    [[nodiscard]] bool ok() const noexcept {
        return value.has_value();
    }
};

template <typename T>
struct JsonLinesParseResult {
    std::vector<JsonLinesRecord<T>> records;
    std::size_t lines_processed = 0;
    std::size_t blank_lines_skipped = 0;
    std::size_t bytes_consumed = 0;
    std::size_t error_count = 0;
    bool stopped_on_error = false;
    bool truncated = false;
    JsonLinesLimitKind truncation_reason = JsonLinesLimitKind::none;

    [[nodiscard]] bool ok() const noexcept {
        return error_count == 0 && !stopped_on_error && !truncated;
    }

    [[nodiscard]] bool has_row_errors() const noexcept {
        return error_count > 0;
    }
};

struct JsonLinesDumpOptions {
    bool continue_on_error = false;
    bool allow_partial = false;
    std::size_t max_records = detail::default_max_records;
    std::size_t max_line_bytes = detail::default_max_line_bytes;
    std::size_t max_output_bytes = detail::default_max_output_bytes;
    model::options model_options{};
};

struct JsonLinesDumpRowError {
    std::size_t row_index = 0;
    model::validation_error error;
};

struct JsonLinesDumpResult {
    std::string output;
    std::size_t rows_processed = 0;
    std::size_t rows_written = 0;
    std::vector<JsonLinesDumpRowError> errors;
    bool stopped_on_error = false;
    bool truncated = false;
    JsonLinesLimitKind truncation_reason = JsonLinesLimitKind::none;

    [[nodiscard]] bool ok() const noexcept {
        return errors.empty() && !stopped_on_error && !truncated;
    }

    [[nodiscard]] bool has_row_errors() const noexcept {
        return !errors.empty();
    }
};

template <typename T>
[[nodiscard]] Result<JsonLinesParseResult<T>, JsonLinesError>
parse_json_lines(std::string_view input, const JsonLinesParseOptions &opts = {}) {
    if (!opts.allow_partial && input.size() > opts.max_total_bytes) {
        return std::unexpected(detail::make_limit_error(
            JsonLinesErrorCode::total_bytes_exceeded,
            "JSON Lines input exceeds maximum total byte limit",
            std::nullopt,
            std::nullopt,
            opts.max_total_bytes,
            input.size()));
    }

    JsonLinesParseResult<T> result;
    model::options line_opts = opts.model_options;
    detail::apply_max_bytes_limit(line_opts, opts.max_line_bytes);

    std::size_t pos = 0;
    std::size_t line_number = 0;

    while (pos < input.size()) {
        const std::size_t remaining_budget =
            pos < opts.max_total_bytes ? (opts.max_total_bytes - pos) : 0;
        if (remaining_budget == 0) {
            if (!opts.allow_partial) {
                return std::unexpected(detail::make_limit_error(
                    JsonLinesErrorCode::total_bytes_exceeded,
                    "JSON Lines input exceeds maximum total byte limit",
                    line_number + 1,
                    std::nullopt,
                    opts.max_total_bytes,
                    input.size()));
            }
            result.truncated = true;
            result.truncation_reason = JsonLinesLimitKind::total_bytes;
            break;
        }

        if (result.lines_processed >= opts.max_lines) {
            if (!opts.allow_partial) {
                return std::unexpected(detail::make_limit_error(
                    JsonLinesErrorCode::line_limit_exceeded,
                    "JSON Lines input exceeds maximum line limit",
                    line_number + 1,
                    std::nullopt,
                    opts.max_lines,
                    result.lines_processed + 1));
            }
            result.truncated = true;
            result.truncation_reason = JsonLinesLimitKind::line_limit;
            break;
        }

        const std::string_view window = input.substr(pos, remaining_budget);
        const std::size_t nl_rel = window.find('\n');
        std::size_t line_end = 0;
        std::size_t next_pos = 0;

        if (nl_rel == std::string_view::npos) {
            if (pos + window.size() < input.size()) {
                if (!opts.allow_partial) {
                    return std::unexpected(detail::make_limit_error(
                        JsonLinesErrorCode::total_bytes_exceeded,
                        "JSON Lines input exceeds maximum total byte limit",
                        line_number + 1,
                        std::nullopt,
                        opts.max_total_bytes,
                        input.size()));
                }
                result.truncated = true;
                result.truncation_reason = JsonLinesLimitKind::total_bytes;
                break;
            }
            line_end = input.size();
            next_pos = input.size();
        } else {
            line_end = pos + nl_rel;
            next_pos = line_end + 1;
            if (line_end > pos && input[line_end - 1] == '\r') {
                --line_end;
            }
        }

        const std::size_t next_line_number = line_number + 1;
        const std::string_view line = input.substr(pos, line_end - pos);

        if (line.size() > opts.max_line_bytes) {
            if (!opts.allow_partial) {
                return std::unexpected(detail::make_limit_error(
                    JsonLinesErrorCode::line_bytes_exceeded,
                    "JSON Lines line exceeds maximum byte limit",
                    next_line_number,
                    std::nullopt,
                    opts.max_line_bytes,
                    line.size()));
            }
            result.truncated = true;
            result.truncation_reason = JsonLinesLimitKind::line_bytes;
            break;
        }

        if (opts.skip_blank_lines && detail::is_blank_line(line)) {
            line_number = next_line_number;
            ++result.lines_processed;
            ++result.blank_lines_skipped;
            pos = next_pos;
            result.bytes_consumed = pos;
            continue;
        }

        if (result.records.size() >= opts.max_records) {
            if (!opts.allow_partial) {
                return std::unexpected(detail::make_limit_error(
                    JsonLinesErrorCode::record_limit_exceeded,
                    "JSON Lines input exceeds maximum record limit",
                    next_line_number,
                    std::nullopt,
                    opts.max_records,
                    result.records.size() + 1));
            }
            result.truncated = true;
            result.truncation_reason = JsonLinesLimitKind::record_limit;
            break;
        }

        line_number = next_line_number;
        ++result.lines_processed;
        pos = next_pos;
        result.bytes_consumed = pos;

        auto parsed = model::validate_json<T>(line, line_opts);
        if (!parsed) {
            ++result.error_count;
            result.records.push_back(JsonLinesRecord<T>{
                .line_number = line_number,
                .value = Result<T, model::validation_error>(
                    std::unexpect, std::move(parsed.error())),
            });
            if (!opts.continue_on_error) {
                result.stopped_on_error = true;
                break;
            }
        } else {
            result.records.push_back(JsonLinesRecord<T>{
                .line_number = line_number,
                .value = Result<T, model::validation_error>(
                    std::in_place, std::move(*parsed)),
            });
        }
    }

    return result;
}

template <typename T>
[[nodiscard]] Result<JsonLinesParseResult<T>, JsonLinesError>
parse_json_lines(TextView input, const JsonLinesParseOptions &opts = {}) {
    return parse_json_lines<T>(input.utf8(), opts);
}

template <typename T, std::ranges::input_range Range>
    requires std::convertible_to<std::ranges::range_reference_t<Range>, const T &>
[[nodiscard]] Result<JsonLinesDumpResult, JsonLinesError>
dump_json_lines(Range &&rows, const JsonLinesDumpOptions &opts = {}) {
    JsonLinesDumpResult result;
    model::options row_opts = opts.model_options;
    detail::apply_max_bytes_limit(row_opts, opts.max_line_bytes);

    std::size_t row_index = 0;
    for (auto &&raw_row : rows) {
        if (row_index >= opts.max_records) {
            if (!opts.allow_partial) {
                return std::unexpected(detail::make_limit_error(
                    JsonLinesErrorCode::record_limit_exceeded,
                    "JSON Lines input exceeds maximum record limit",
                    std::nullopt,
                    row_index,
                    opts.max_records,
                    row_index + 1));
            }
            result.truncated = true;
            result.truncation_reason = JsonLinesLimitKind::record_limit;
            break;
        }

        const T &row = raw_row;
        auto dumped = model::dump_json<T>(row, row_opts);
        ++result.rows_processed;

        if (!dumped) {
            result.errors.push_back(JsonLinesDumpRowError{
                .row_index = row_index,
                .error = std::move(dumped.error()),
            });
            if (!opts.continue_on_error) {
                result.stopped_on_error = true;
                break;
            }
            ++row_index;
            continue;
        }

        if (dumped->find_first_of("\r\n") != std::string::npos) {
            return std::unexpected(detail::make_limit_error(
                JsonLinesErrorCode::invalid_serialized_framing,
                "Serialized JSON record contains an unescaped line break",
                std::nullopt,
                row_index,
                0,
                0));
        }

        if (dumped->size() > opts.max_line_bytes) {
            if (!opts.allow_partial) {
                return std::unexpected(detail::make_limit_error(
                    JsonLinesErrorCode::line_bytes_exceeded,
                    "Serialized JSON Lines record exceeds maximum line byte limit",
                    std::nullopt,
                    row_index,
                    opts.max_line_bytes,
                    dumped->size()));
            }
            result.truncated = true;
            result.truncation_reason = JsonLinesLimitKind::line_bytes;
            break;
        }

        if (result.output.size() >= opts.max_output_bytes ||
            dumped->size() >= opts.max_output_bytes - result.output.size()) {
            const std::size_t actual = detail::saturating_add_line_bytes(
                result.output.size(), dumped->size());
            if (!opts.allow_partial) {
                return std::unexpected(detail::make_limit_error(
                    JsonLinesErrorCode::output_bytes_exceeded,
                    "Serialized JSON Lines output exceeds maximum byte limit",
                    std::nullopt,
                    row_index,
                    opts.max_output_bytes,
                    actual));
            }
            result.truncated = true;
            result.truncation_reason = JsonLinesLimitKind::output_bytes;
            break;
        }

        result.output.append(*dumped);
        result.output.push_back('\n');
        ++result.rows_written;
        ++row_index;
    }

    return result;
}

template <std::ranges::input_range Range>
[[nodiscard]] Result<JsonLinesDumpResult, JsonLinesError>
dump_json_lines(Range &&rows, const JsonLinesDumpOptions &opts = {}) {
    using Value = std::ranges::range_value_t<Range>;
    return dump_json_lines<Value, Range>(std::forward<Range>(rows), opts);
}

template <typename T>
[[nodiscard]] Result<JsonLinesDumpResult, JsonLinesError>
dump_json_lines(std::initializer_list<T> rows, const JsonLinesDumpOptions &opts = {}) {
    return dump_json_lines<T, std::initializer_list<T>>(rows, opts);
}

} // namespace cx
