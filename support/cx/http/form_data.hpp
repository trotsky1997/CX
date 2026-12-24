#pragma once
// SPDX-License-Identifier: Apache-2.0

#ifndef CX_HTTP_BUILDING_MODULE
#include "cx/core/prelude.hpp"
#include "cx/http/exchange.hpp"
#include "cx/http/headers.hpp"
#include "cx/http/media.hpp"
#endif

#include <cstddef>
#include <expected>
#include <functional>
#include <map>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace cx::http {

enum class MultipartError;

enum class FormDataErrorCode {
    missing_content_type,
    duplicate_content_type,
    invalid_content_type,
    unsupported_media_type,
    missing_boundary,
    invalid_boundary,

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
    boundary_collision,

    missing_content_disposition,
    duplicate_content_disposition,
    invalid_content_disposition,
    unsupported_disposition_type,
    missing_field_name,
    empty_field_name,
    field_name_too_large,
    empty_filename,
    duplicate_part_content_type,
    invalid_part_content_type,

    too_many_fields,
    too_many_field_values,
    too_many_files,
    field_too_large,
    file_too_large,
    total_payload_too_large,

    missing_field,
    duplicate_field,
    unexpected_file_field,
    unsupported_charset,
    invalid_utf8,
    nul_byte_not_allowed,
};

[[nodiscard]] std::string_view to_string(FormDataErrorCode code) noexcept;

struct FormDataError {
    FormDataErrorCode code = FormDataErrorCode::invalid_content_type;
    std::optional<std::size_t> part_index;
    std::optional<MediaError> media_error;
    std::optional<MultipartError> multipart_error;
    std::string field_name;

    friend bool operator==(const FormDataError&, const FormDataError&) = default;
};

struct FormDataOptions {
    std::size_t max_total_bytes = 16u * 1024u * 1024u;
    std::size_t max_parts = 128;
    std::size_t max_fields = 128;
    std::size_t max_values_per_field = 64;
    std::size_t max_files = 64;
    std::size_t max_field_name_bytes = 1024;
    std::size_t max_field_bytes = 1024u * 1024u;
    std::size_t max_file_bytes = 16u * 1024u * 1024u;
    std::size_t max_total_payload_bytes = 16u * 1024u * 1024u;
    std::size_t max_part_header_fields = 64;
    std::size_t max_part_header_bytes = 16384;
    std::size_t max_total_header_bytes = 262144;
    bool allow_preamble = true;
    bool allow_epilogue = true;
    bool allow_empty_field_name = false;
    bool allow_empty_filename = true;
    MediaParseOptions media_type{};
    ContentDispositionOptions content_disposition{};
};

struct Utf8TextOptions {
    bool allow_files = true;
    bool reject_nul = false;
};

struct FormDataEntry {
    std::string name;
    // Filenames are raw metadata strings and are never interpreted as filesystem paths.
    std::optional<std::string> filename;
    std::optional<std::string> ascii_filename;
    std::optional<std::string> ext_filename;
    std::optional<std::string> ext_filename_language;
    std::optional<MediaType> content_type;
    Headers headers;
    std::vector<std::byte> body;
    std::size_t part_index = 0;

    [[nodiscard]] bool is_file() const noexcept {
        return filename.has_value() || ascii_filename.has_value() || ext_filename.has_value();
    }

    [[nodiscard]] std::span<const std::byte> bytes() const& noexcept { return body; }
    std::span<const std::byte> bytes() const&& = delete;

    [[nodiscard]] Result<std::string_view, FormDataError> utf8_view(
        const Utf8TextOptions& options = {}) const&;
    Result<std::string_view, FormDataError> utf8_view(
        const Utf8TextOptions& options = {}) const&& = delete;

    [[nodiscard]] Result<std::string, FormDataError> to_utf8(
        const Utf8TextOptions& options = {}) const;
};

struct FormField {
    std::string name;
    std::vector<FormDataEntry> entries;

    [[nodiscard]] bool empty() const noexcept { return entries.empty(); }
    [[nodiscard]] std::size_t size() const noexcept { return entries.size(); }
};

class FormData {
public:
    FormData() = default;

    [[nodiscard]] bool empty() const noexcept { return part_locations_.empty(); }
    [[nodiscard]] std::size_t part_count() const noexcept { return part_locations_.size(); }
    [[nodiscard]] std::size_t field_count() const noexcept { return fields_.size(); }
    [[nodiscard]] std::size_t file_count() const noexcept { return file_count_; }
    [[nodiscard]] std::size_t total_payload_bytes() const noexcept { return total_payload_bytes_; }

    [[nodiscard]] std::string_view boundary() const& noexcept { return boundary_; }
    std::string_view boundary() const&& = delete;

    [[nodiscard]] bool contains(std::string_view name) const noexcept;

    [[nodiscard]] std::span<const FormField> fields() const& noexcept { return fields_; }
    std::span<const FormField> fields() const&& = delete;

    [[nodiscard]] const FormField* field(std::string_view name) const& noexcept;
    const FormField* field(std::string_view name) const&& = delete;

    [[nodiscard]] std::span<const FormDataEntry> values(std::string_view name) const& noexcept;
    std::span<const FormDataEntry> values(std::string_view name) const&& = delete;

    [[nodiscard]] const FormDataEntry* first(std::string_view name) const& noexcept;
    const FormDataEntry* first(std::string_view name) const&& = delete;

    [[nodiscard]] Result<const FormDataEntry*, FormDataError> only(
        std::string_view name) const&;
    Result<const FormDataEntry*, FormDataError> only(std::string_view name) const&& = delete;

    [[nodiscard]] Result<std::string_view, FormDataError> only_text(
        std::string_view name,
        const Utf8TextOptions& options = {}) const&;
    Result<std::string_view, FormDataError> only_text(
        std::string_view name,
        const Utf8TextOptions& options = {}) const&& = delete;

    [[nodiscard]] Result<std::vector<std::string_view>, FormDataError> text_values(
        std::string_view name,
        const Utf8TextOptions& options = {}) const&;
    Result<std::vector<std::string_view>, FormDataError> text_values(
        std::string_view name,
        const Utf8TextOptions& options = {}) const&& = delete;

    [[nodiscard]] std::vector<const FormDataEntry*> files() const&;
    std::vector<const FormDataEntry*> files() const&& = delete;

    [[nodiscard]] std::vector<const FormDataEntry*> files(std::string_view name) const&;
    std::vector<const FormDataEntry*> files(std::string_view name) const&& = delete;

    [[nodiscard]] std::vector<const FormDataEntry*> ordered_entries() const&;
    std::vector<const FormDataEntry*> ordered_entries() const&& = delete;

    [[nodiscard]] const FormDataEntry* entry_at_part(std::size_t part_index) const& noexcept;
    const FormDataEntry* entry_at_part(std::size_t part_index) const&& = delete;

private:
    friend Result<FormData, FormDataError> parse_form_data(
        std::string_view content_type,
        std::span<const std::byte> body,
        FormDataOptions options);

    std::string boundary_;
    std::vector<FormField> fields_;
    std::map<std::string, std::size_t, std::less<>> field_index_;
    std::vector<std::pair<std::size_t, std::size_t>> part_locations_;
    std::size_t total_payload_bytes_ = 0;
    std::size_t file_count_ = 0;
};

[[nodiscard]] Result<FormData, FormDataError> parse_form_data(
    const Request& request,
    FormDataOptions options = {});

[[nodiscard]] Result<FormData, FormDataError> parse_form_data(
    const Headers& headers,
    std::span<const std::byte> body,
    FormDataOptions options = {});

[[nodiscard]] Result<FormData, FormDataError> parse_form_data(
    std::string_view content_type,
    std::span<const std::byte> body,
    FormDataOptions options = {});

} // namespace cx::http
