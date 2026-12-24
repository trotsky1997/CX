#pragma once
// SPDX-License-Identifier: Apache-2.0

#ifndef CX_HTTP_BUILDING_MODULE
#include "cx/core/prelude.hpp"
#endif

#include <cstddef>
#include <expected>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace cx::http {

enum class MediaErrorCode {
    empty_input,
    too_many_bytes,
    too_many_params,
    control_char,
    invalid_token,
    invalid_quoted_string,
    unterminated_quoted_string,
    invalid_media_type,
    invalid_disposition_type,
    invalid_parameter,
    duplicate_parameter,
    invalid_ext_value,
    unsupported_ext_param,
    unsupported_charset,
    invalid_percent_encoding,
    invalid_utf8,
    unserializable_value,
};

[[nodiscard]] std::string_view to_string(MediaErrorCode code) noexcept;

struct MediaError {
    MediaErrorCode code = MediaErrorCode::invalid_token;
    std::size_t offset = 0;

    friend bool operator==(const MediaError&, const MediaError&) = default;
};

enum class DuplicateParameterPolicy {
    reject,
    reject_conflicts,
    keep_first,
    keep_last,
    preserve_all,
};

struct MediaParseOptions {
    std::size_t max_bytes = 8192;
    std::size_t max_params = 32;
    DuplicateParameterPolicy duplicate_policy = DuplicateParameterPolicy::reject;
    bool allow_empty_parameters = true;
    bool allow_whitespace_around_equals = false;
    bool allow_htab = true;
    bool decode_ext_params = false;
};

struct ContentDispositionOptions {
    std::size_t max_bytes = 8192;
    std::size_t max_params = 32;
    DuplicateParameterPolicy duplicate_policy = DuplicateParameterPolicy::reject;
    bool allow_empty_parameters = true;
    bool allow_whitespace_around_equals = false;
    bool allow_htab = true;
    bool decode_filename_star = true;
    bool decode_ext_params = true;
};

struct MediaFormatOptions {
    std::size_t max_bytes = 8192;
    bool always_quote_values = false;
    bool quote_filename = true;
    bool allow_htab = true;
};

struct MediaParameter {
    std::string name;
    std::string value;

    friend bool operator==(const MediaParameter&, const MediaParameter&) = default;
};

struct DispositionParameter {
    std::string name;
    std::string value;
    std::optional<std::string> language;
    bool is_ext = false;

    friend bool operator==(const DispositionParameter&, const DispositionParameter&) = default;
};

class MediaType {
public:
    MediaType() = default;

    [[nodiscard]] static Result<MediaType, MediaError> parse(
        std::string_view input, MediaParseOptions options = {});
    [[nodiscard]] static Result<MediaType, MediaError> make(
        std::string_view type,
        std::string_view subtype,
        std::span<const MediaParameter> parameters = {},
        MediaParseOptions options = {});

    [[nodiscard]] bool empty() const noexcept { return type_.empty() || subtype_.empty(); }

    [[nodiscard]] std::string_view type() const& noexcept { return type_; }
    std::string_view type() const&& = delete;

    [[nodiscard]] std::string_view subtype() const& noexcept { return subtype_; }
    std::string_view subtype() const&& = delete;

    [[nodiscard]] std::string essence() const;

    [[nodiscard]] std::optional<std::string_view> structured_syntax_suffix() const& noexcept;
    std::optional<std::string_view> structured_syntax_suffix() const&& = delete;

    [[nodiscard]] std::span<const MediaParameter> parameters() const& noexcept { return parameters_; }
    std::span<const MediaParameter> parameters() const&& = delete;

    [[nodiscard]] std::optional<std::string_view> parameter(std::string_view name) const& noexcept;
    std::optional<std::string_view> parameter(std::string_view name) const&& = delete;

    [[nodiscard]] std::vector<std::string_view> parameters(std::string_view name) const&;
    std::vector<std::string_view> parameters(std::string_view name) const&& = delete;

    [[nodiscard]] std::optional<std::string_view> charset() const& noexcept { return parameter("charset"); }
    std::optional<std::string_view> charset() const&& = delete;

    [[nodiscard]] bool is(std::string_view type, std::string_view subtype) const noexcept;

    Result<void, MediaError> set_type(std::string_view type);
    Result<void, MediaError> set_subtype(std::string_view subtype);
    Result<void, MediaError> add_parameter(
        std::string_view name,
        std::string_view value,
        DuplicateParameterPolicy policy = DuplicateParameterPolicy::reject,
        std::size_t max_params = 32);
    Result<void, MediaError> set_parameter(
        std::string_view name,
        std::string_view value,
        std::size_t max_params = 32);
    std::size_t erase_parameter(std::string_view name);

    [[nodiscard]] Result<std::string, MediaError> serialize(MediaFormatOptions options = {}) const;

    friend bool operator==(const MediaType&, const MediaType&) = default;

private:
    std::string type_;
    std::string subtype_;
    std::vector<MediaParameter> parameters_;
};

class ContentDisposition {
public:
    ContentDisposition() = default;

    [[nodiscard]] static Result<ContentDisposition, MediaError> parse(
        std::string_view input, ContentDispositionOptions options = {});
    [[nodiscard]] static Result<ContentDisposition, MediaError> make(
        std::string_view disposition_type,
        std::span<const DispositionParameter> parameters = {},
        ContentDispositionOptions options = {});

    [[nodiscard]] bool empty() const noexcept { return disposition_type_.empty(); }

    [[nodiscard]] std::string_view disposition_type() const& noexcept { return disposition_type_; }
    std::string_view disposition_type() const&& = delete;

    [[nodiscard]] bool is_inline() const noexcept;
    [[nodiscard]] bool is_attachment() const noexcept;
    [[nodiscard]] bool is_form_data() const noexcept;
    [[nodiscard]] bool is(std::string_view disposition_type) const noexcept;

    [[nodiscard]] std::span<const DispositionParameter> parameters() const& noexcept { return parameters_; }
    std::span<const DispositionParameter> parameters() const&& = delete;

    [[nodiscard]] std::optional<std::string_view> parameter(std::string_view name) const& noexcept;
    std::optional<std::string_view> parameter(std::string_view name) const&& = delete;

    [[nodiscard]] std::vector<std::string_view> parameters(std::string_view name) const&;
    std::vector<std::string_view> parameters(std::string_view name) const&& = delete;

    // Filenames are returned as raw metadata strings and are never interpreted as filesystem paths.
    [[nodiscard]] std::optional<std::string_view> filename() const& noexcept;
    std::optional<std::string_view> filename() const&& = delete;

    [[nodiscard]] std::optional<std::string_view> ascii_filename() const& noexcept;
    std::optional<std::string_view> ascii_filename() const&& = delete;

    [[nodiscard]] std::optional<std::string_view> ext_filename() const& noexcept;
    std::optional<std::string_view> ext_filename() const&& = delete;

    [[nodiscard]] std::optional<std::string_view> ext_filename_language() const& noexcept;
    std::optional<std::string_view> ext_filename_language() const&& = delete;

    [[nodiscard]] std::optional<std::string_view> field_name() const& noexcept { return parameter("name"); }
    std::optional<std::string_view> field_name() const&& = delete;

    Result<void, MediaError> set_disposition_type(std::string_view disposition_type);
    Result<void, MediaError> add_parameter(
        std::string_view name,
        std::string_view value,
        DuplicateParameterPolicy policy = DuplicateParameterPolicy::reject,
        std::size_t max_params = 32);
    Result<void, MediaError> add_ext_parameter(
        std::string_view name,
        std::string_view utf8_value,
        std::string_view language = {},
        DuplicateParameterPolicy policy = DuplicateParameterPolicy::reject,
        std::size_t max_params = 32);
    Result<void, MediaError> set_parameter(
        std::string_view name,
        std::string_view value,
        std::size_t max_params = 32);
    Result<void, MediaError> set_ext_parameter(
        std::string_view name,
        std::string_view utf8_value,
        std::string_view language = {},
        std::size_t max_params = 32);
    Result<void, MediaError> set_filename(std::string_view filename, std::size_t max_params = 32);
    Result<void, MediaError> set_ext_filename(
        std::string_view utf8_filename,
        std::string_view language = {},
        std::size_t max_params = 32);
    std::size_t erase_parameter(std::string_view name);

    [[nodiscard]] Result<std::string, MediaError> serialize(MediaFormatOptions options = {}) const;

    friend bool operator==(const ContentDisposition&, const ContentDisposition&) = default;

private:
    std::string disposition_type_;
    std::vector<DispositionParameter> parameters_;
};

[[nodiscard]] Result<MediaType, MediaError> parse_media_type(
    std::string_view input, MediaParseOptions options = {});
[[nodiscard]] Result<std::string, MediaError> serialize_media_type(
    const MediaType& media_type, MediaFormatOptions options = {});

[[nodiscard]] Result<ContentDisposition, MediaError> parse_content_disposition(
    std::string_view input, ContentDispositionOptions options = {});
[[nodiscard]] Result<std::string, MediaError> serialize_content_disposition(
    const ContentDisposition& disposition, MediaFormatOptions options = {});

} // namespace cx::http
