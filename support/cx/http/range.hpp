#pragma once
// SPDX-License-Identifier: Apache-2.0

#ifndef CX_HTTP_BUILDING_MODULE
#include "cx/core/prelude.hpp"
#endif

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

namespace cx::http {

enum class RangeParseError {
    invalid_syntax,
    unsupported_unit,
    invalid_range,
    number_overflow,
    too_many_ranges,
    too_many_bytes,
};

enum class RangeResolveError {
    empty_range_set,
    invalid_range,
};

enum class ContentRangeError {
    invalid_syntax,
    unsupported_unit,
    invalid_range,
    number_overflow,
    too_many_bytes,
};

struct RangeOptions {
    std::size_t max_ranges = 16;
    std::size_t max_header_bytes = 8192;
};

struct ClosedByteRange {
    std::uint64_t first = 0;
    std::uint64_t last = 0;

    friend bool operator==(const ClosedByteRange&, const ClosedByteRange&) = default;
};

struct OpenByteRange {
    std::uint64_t first = 0;

    friend bool operator==(const OpenByteRange&, const OpenByteRange&) = default;
};

struct SuffixByteRange {
    std::uint64_t length = 0;

    friend bool operator==(const SuffixByteRange&, const SuffixByteRange&) = default;
};

using ByteRangeSpec = std::variant<ClosedByteRange, OpenByteRange, SuffixByteRange>;

struct ByteRangeSet {
    std::vector<ByteRangeSpec> specs;

    friend bool operator==(const ByteRangeSet&, const ByteRangeSet&) = default;
};

enum class RangeSatisfaction {
    satisfiable,
    unsatisfiable,
};

struct ResolvedByteRange {
    std::uint64_t start = 0;
    std::uint64_t end_inclusive = 0;
    std::uint64_t length = 0;

    friend bool operator==(const ResolvedByteRange&, const ResolvedByteRange&) = default;
};

struct ResolvedByteRanges {
    RangeSatisfaction status = RangeSatisfaction::unsatisfiable;
    std::uint64_t representation_size = 0;
    std::vector<ResolvedByteRange> ranges;
    std::size_t unsatisfiable_count = 0;

    constexpr bool is_satisfiable() const noexcept {
        return status == RangeSatisfaction::satisfiable;
    }

    friend bool operator==(const ResolvedByteRanges&, const ResolvedByteRanges&) = default;
};

struct ContentRange {
    bool is_unsatisfiable = false;
    std::uint64_t first = 0;
    std::uint64_t last = 0;
    std::optional<std::uint64_t> complete_length;

    static constexpr ContentRange satisfied(
        std::uint64_t first_pos,
        std::uint64_t last_pos,
        std::optional<std::uint64_t> total_length = std::nullopt) noexcept {
        return ContentRange{
            .is_unsatisfiable = false,
            .first = first_pos,
            .last = last_pos,
            .complete_length = total_length,
        };
    }

    static constexpr ContentRange unsatisfied(std::uint64_t total_length) noexcept {
        return ContentRange{
            .is_unsatisfiable = true,
            .first = 0,
            .last = 0,
            .complete_length = total_length,
        };
    }

    friend bool operator==(const ContentRange&, const ContentRange&) = default;
};

Result<ByteRangeSet, RangeParseError> parse_range(
    std::string_view header_value,
    RangeOptions options = {});

Result<std::optional<ResolvedByteRange>, RangeResolveError> resolve_range_spec(
    const ByteRangeSpec& spec,
    std::uint64_t representation_size);

Result<ResolvedByteRanges, RangeResolveError> resolve_ranges(
    const ByteRangeSet& range_set,
    std::uint64_t representation_size);

Result<ResolvedByteRanges, RangeParseError> parse_and_resolve_range(
    std::string_view header_value,
    std::uint64_t representation_size,
    RangeOptions options = {});

Result<ContentRange, ContentRangeError> parse_content_range(
    std::string_view header_value,
    std::size_t max_bytes = 8192);

Result<std::string, ContentRangeError> format_content_range(const ContentRange& value);

Result<std::string, ContentRangeError> format_content_range(
    const ResolvedByteRange& range,
    std::optional<std::uint64_t> complete_length);

std::string format_unsatisfied_content_range(std::uint64_t complete_length);

} // namespace cx::http
