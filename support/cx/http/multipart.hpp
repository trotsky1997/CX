#pragma once
// SPDX-License-Identifier: Apache-2.0

#ifndef CX_HTTP_BUILDING_MODULE
#include "cx/core/prelude.hpp"
#include "cx/http/headers.hpp"
#endif

#include <cstddef>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace cx::http {

struct Part {
    Headers headers;
    std::vector<std::byte> body;
};

enum class MultipartError {
    invalid_boundary,
    invalid_content_type,
    input_too_large,
    output_too_large,
    too_many_parts,
    missing_initial_boundary,
    missing_closing_boundary,
    unexpected_eof,
    invalid_line_ending,
    invalid_header_name,
    invalid_header_value,
    invalid_header_syntax,
    too_many_part_headers,
    part_header_too_large,
    total_headers_too_large,
    part_body_too_large,
    total_body_too_large,
    preamble_not_allowed,
    epilogue_not_allowed,
    invalid_content_disposition,
    boundary_collision,
};

struct MultipartOptions {
    std::size_t max_total_bytes = 16 * 1024 * 1024;
    std::size_t max_parts = 128;
    std::size_t max_part_header_fields = 64;
    std::size_t max_part_header_bytes = 16384;
    std::size_t max_total_header_bytes = 262144;
    std::size_t max_part_body_bytes = 16 * 1024 * 1024;
    std::size_t max_total_body_bytes = 16 * 1024 * 1024;
    bool allow_preamble = true;
    bool allow_epilogue = true;
    bool require_content_disposition = false;
};

struct ContentDispositionParameter {
    std::string name;
    std::string value;
};

struct MultipartContentDisposition {
    std::string type;
    std::optional<std::string> name;
    std::optional<std::string> filename;
    std::vector<ContentDispositionParameter> parameters;
};

[[nodiscard]] bool is_valid_boundary(std::string_view boundary) noexcept;
Result<void, MultipartError> validate_boundary(std::string_view boundary) noexcept;
Result<std::string, MultipartError> extract_boundary(std::string_view content_type);
Result<std::string, MultipartError> format_content_type(std::string_view boundary);

Result<MultipartContentDisposition, MultipartError> parse_multipart_content_disposition(std::string_view value);
Result<std::optional<MultipartContentDisposition>, MultipartError> part_content_disposition(const Part& part);
Result<std::string, MultipartError> format_multipart_content_disposition(const MultipartContentDisposition& disposition);
Result<void, MultipartError> set_content_disposition(Part& part, const MultipartContentDisposition& disposition);

Result<std::vector<Part>, MultipartError> parse_multipart(
    std::span<const std::byte> body,
    std::string_view boundary,
    MultipartOptions options = {});

Result<std::vector<std::byte>, MultipartError> serialize_multipart(
    std::span<const Part> parts,
    std::string_view boundary,
    MultipartOptions options = {});

} // namespace cx::http
