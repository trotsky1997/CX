// SPDX-License-Identifier: Apache-2.0
#pragma once

#ifndef CX_HTTP_BUILDING_MODULE
#include <cx/fs/ref.hpp>
#include <cx/http/exchange.hpp>
#include <cx/http/file.hpp>
#include <cx/http/headers.hpp>
#include <cx/http/range.hpp>
#endif

#include <cstddef>
#include <cstdint>
#include <expected>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

namespace cx::http {

// Explicit policy when a request supplies more than one byte-range-spec
// or more than one Range header field.
enum class MultiRangePolicy {
    reject,
    ignore_to_full_response,
};

enum class RangeFilePolicyError {
    multiple_ranges_unsupported,
    multiple_range_headers_unsupported,
};

// Explicit options for building an ordinary GET single-range HTTP Response
// from a caller-selected fs::FileRef by composing parse_range/resolve_ranges
// with bounded file_response materialization.
struct RangeFileOptions {
    std::string content_type = "application/octet-stream";
    io::ReadOptions read{};
    RangeOptions range{};
    MultiRangePolicy multiple_ranges = MultiRangePolicy::reject;
    bool advertise_accept_ranges = false;
};

// Losslessly preserves filesystem content, HTTP header, range parse/resolve,
// Content-Range formatting, and multi-range policy errors.
using RangeFileError = std::variant<
    fs::ContentError,
    HeaderError,
    RangeParseError,
    RangeResolveError,
    ContentRangeError,
    RangeFilePolicyError>;

namespace detail {

[[nodiscard]] inline RangeFileError to_range_file_error(FileResponseError&& err) {
    return std::visit(
        [](auto&& inner) -> RangeFileError {
            return RangeFileError(std::forward<decltype(inner)>(inner));
        },
        std::move(err));
}

[[nodiscard]] inline Result<void, RangeFileError>
maybe_set_accept_ranges(Response& response, bool advertise) {
    if (!advertise) {
        return {};
    }
    if (auto err = set_header(response.headers, "Accept-Ranges", "bytes"); !err) {
        return std::unexpected(
            RangeFileError(std::in_place_type<HeaderError>, std::move(err.error())));
    }
    return {};
}

[[nodiscard]] inline Result<Response, RangeFileError>
full_file_response(const fs::FileRef& file, RangeFileOptions options) {
    FileResponseOptions file_opts;
    file_opts.status = 200;
    file_opts.reason = "OK";
    file_opts.content_type = std::move(options.content_type);
    file_opts.read = options.read;

    auto response = file_response(file, std::move(file_opts));
    if (!response) {
        return std::unexpected(to_range_file_error(std::move(response.error())));
    }

    if (auto err = maybe_set_accept_ranges(*response, options.advertise_accept_ranges); !err) {
        return std::unexpected(std::move(err.error()));
    }

    // The failure above has already been converted to RangeFileError.
    return std::move(*response);
}

} // namespace detail

// Builds an ordinary GET response for a caller-selected fs::FileRef using an
// optional raw Range header value:
// - absent => 200 OK via bounded file_response
// - single satisfiable bytes range => 206 Partial Content with Content-Range
// - unsatisfiable bytes range => 416 Range Not Satisfiable with bytes */size
// - multiple ranges => handled per options.multiple_ranges (default reject)
[[nodiscard]] inline Result<Response, RangeFileError> range_file_response(
    const fs::FileRef& file,
    std::optional<std::string_view> range_header,
    RangeFileOptions options = {}) {
    if (!range_header.has_value()) {
        return detail::full_file_response(file, std::move(options));
    }

    auto parsed = parse_range(*range_header, options.range);
    if (!parsed) {
        return std::unexpected(
            RangeFileError(std::in_place_type<RangeParseError>, parsed.error()));
    }

    if (parsed->specs.size() > 1) {
        switch (options.multiple_ranges) {
        case MultiRangePolicy::reject:
            return std::unexpected(RangeFileError(
                std::in_place_type<RangeFilePolicyError>,
                RangeFilePolicyError::multiple_ranges_unsupported));
        case MultiRangePolicy::ignore_to_full_response:
            return detail::full_file_response(file, std::move(options));
        }
    }

    FileResponseOptions file_opts;
    file_opts.status = 200;
    file_opts.reason = "OK";
    file_opts.content_type = std::move(options.content_type);
    file_opts.read = options.read;

    auto base = file_response(file, std::move(file_opts));
    if (!base) {
        return std::unexpected(detail::to_range_file_error(std::move(base.error())));
    }

    const auto representation_size = static_cast<std::uint64_t>(base->body.size());
    auto resolved = resolve_ranges(*parsed, representation_size);
    if (!resolved) {
        return std::unexpected(
            RangeFileError(std::in_place_type<RangeResolveError>, resolved.error()));
    }

    if (!resolved->is_satisfiable()) {
        base->status = 416;
        base->reason = "Range Not Satisfiable";
        base->body.clear();
        if constexpr (requires { base->headers.erase("Content-Type"); }) {
            base->headers.erase("Content-Type");
        }

        const std::string content_range = format_unsatisfied_content_range(representation_size);
        if (auto err = detail::set_header(base->headers, "Content-Range", content_range); !err) {
            return std::unexpected(
                RangeFileError(std::in_place_type<HeaderError>, std::move(err.error())));
        }
        if (auto err = detail::set_header(base->headers, "Content-Length", "0"); !err) {
            return std::unexpected(
                RangeFileError(std::in_place_type<HeaderError>, std::move(err.error())));
        }
        if (auto err = detail::maybe_set_accept_ranges(*base, options.advertise_accept_ranges);
            !err) {
            return std::unexpected(std::move(err.error()));
        }
        return std::move(*base);
    }

    if (resolved->ranges.size() != 1) {
        return std::unexpected(RangeFileError(
            std::in_place_type<RangeFilePolicyError>,
            RangeFilePolicyError::multiple_ranges_unsupported));
    }

    const ResolvedByteRange& slice = resolved->ranges.front();
    if (slice.start > representation_size || slice.length > representation_size - slice.start ||
        slice.end_inclusive < slice.start ||
        slice.length != (slice.end_inclusive - slice.start) + 1) {
        return std::unexpected(
            RangeFileError(std::in_place_type<RangeResolveError>, RangeResolveError::invalid_range));
    }

    auto content_range = format_content_range(slice, representation_size);
    if (!content_range) {
        return std::unexpected(
            RangeFileError(std::in_place_type<ContentRangeError>, content_range.error()));
    }

    const auto offset = static_cast<std::size_t>(slice.start);
    const auto count = static_cast<std::size_t>(slice.length);
    std::vector<std::byte> sliced_body(
        base->body.begin() + static_cast<std::ptrdiff_t>(offset),
        base->body.begin() + static_cast<std::ptrdiff_t>(offset + count));

    base->status = 206;
    base->reason = "Partial Content";
    base->body = std::move(sliced_body);

    if (auto err = detail::set_header(base->headers, "Content-Range", *content_range); !err) {
        return std::unexpected(
            RangeFileError(std::in_place_type<HeaderError>, std::move(err.error())));
    }

    const std::string content_length = std::to_string(base->body.size());
    if (auto err = detail::set_header(base->headers, "Content-Length", content_length); !err) {
        return std::unexpected(
            RangeFileError(std::in_place_type<HeaderError>, std::move(err.error())));
    }

    if (auto err = detail::maybe_set_accept_ranges(*base, options.advertise_accept_ranges); !err) {
        return std::unexpected(std::move(err.error()));
    }

    return std::move(*base);
}

// Convenience overload that extracts the "Range" header from request_headers.
// Multiple "Range" header fields are handled explicitly via options.multiple_ranges.
[[nodiscard]] inline Result<Response, RangeFileError> range_file_response(
    const fs::FileRef& file,
    const Headers& request_headers,
    RangeFileOptions options = {}) {
    const auto ranges = request_headers.all("Range");
    if (ranges.empty()) {
        return detail::full_file_response(file, std::move(options));
    }
    if (ranges.size() > 1) {
        switch (options.multiple_ranges) {
        case MultiRangePolicy::reject:
            return std::unexpected(RangeFileError(
                std::in_place_type<RangeFilePolicyError>,
                RangeFilePolicyError::multiple_range_headers_unsupported));
        case MultiRangePolicy::ignore_to_full_response:
            return detail::full_file_response(file, std::move(options));
        }
    }
    return range_file_response(
        file, std::optional<std::string_view>{ranges.front()}, std::move(options));
}

// Convenience overload when no Range header is supplied.
[[nodiscard]] inline Result<Response, RangeFileError> range_file_response(
    const fs::FileRef& file,
    RangeFileOptions options = {}) {
    return detail::full_file_response(file, std::move(options));
}

} // namespace cx::http
