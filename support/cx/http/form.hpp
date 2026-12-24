// SPDX-License-Identifier: Apache-2.0
#pragma once

#ifndef CX_HTTP_BUILDING_MODULE
#include <cx/core/prelude.hpp>
#include <cx/http/exchange.hpp>
#include <cx/http/query.hpp>

#include <cstddef>
#include <expected>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <variant>
#include <vector>
#endif

namespace cx::http {

inline constexpr std::string_view kFormUrlEncodedMediaType = "application/x-www-form-urlencoded";
inline constexpr std::string_view kFormUrlEncodedContentType = "application/x-www-form-urlencoded; charset=utf-8";

using FormEntry = QueryEntry;

enum class FormHeaderErrorCode {
    missing_content_type,
    duplicate_content_type,
    empty_content_type,
    invalid_header_name,
    invalid_header_value,
};

struct FormHeaderError {
    FormHeaderErrorCode code;
    std::string detail;

    friend bool operator==(const FormHeaderError&, const FormHeaderError&) = default;
};

enum class FormMediaErrorCode {
    invalid_media_type,
    unsupported_media_type,
    invalid_parameter,
    unsupported_charset,
    duplicate_charset,
};

struct FormMediaError {
    FormMediaErrorCode code;
    std::string detail;

    friend bool operator==(const FormMediaError&, const FormMediaError&) = default;
};

enum class FormSizeErrorCode {
    header_too_large,
    input_too_large,
    output_too_large,
    too_many_fields,
};

struct FormSizeError {
    FormSizeErrorCode code;
    std::size_t actual = 0;
    std::size_t limit = 0;

    friend bool operator==(const FormSizeError&, const FormSizeError&) = default;
};

using FormError = std::variant<
    FormHeaderError,
    FormMediaError,
    FormSizeError,
    QueryError
>;

struct FormOptions {
    bool plus_as_space = true;
    bool strip_leading_question_mark = false;
    bool skip_empty_segments = true;
    bool emit_utf8_charset = true;
    bool allow_extra_media_parameters = false;
    std::size_t max_header_bytes = 4u * 1024u;
    std::size_t max_input_bytes = 64u * 1024u;
    std::size_t max_fields = 256u;
    std::size_t max_decoded_bytes = 64u * 1024u;
    std::size_t max_output_bytes = 64u * 1024u;
};

struct FormHeaderView {
    std::string_view name;
    std::string_view value;
};

struct EncodedFormBody {
    std::string content_type;
    std::vector<std::byte> body;

    friend bool operator==(const EncodedFormBody&, const EncodedFormBody&) = default;
};

class Form {
public:
    Form() = default;
    explicit Form(Query query) noexcept;
    explicit Form(std::vector<FormEntry> entries) noexcept;

    static Result<Form, FormError> parse(TextView input, const FormOptions& options = {});
    static Result<Form, FormError> parse_utf8(std::string_view input, const FormOptions& options = {});
    static Result<Form, FormError> parse_bytes(std::string_view input, const FormOptions& options = {});

    static Result<Form, FormError> parse_body(
        std::span<const std::byte> body,
        std::optional<std::string_view> content_type,
        const FormOptions& options = {});
    static Result<Form, FormError> parse_body(
        std::string_view body,
        std::optional<std::string_view> content_type,
        const FormOptions& options = {});

    Result<std::string, FormError> encode(const FormOptions& options = {}) const;
    Result<Text, FormError> encode_text(const FormOptions& options = {}) const;
    Result<std::vector<std::byte>, FormError> encode_body(const FormOptions& options = {}) const;

    const Query& query() const& noexcept { return query_; }
    Query& query() & noexcept { return query_; }
    Query into_query() && noexcept;

    bool empty() const noexcept { return query_.empty(); }
    std::size_t size() const noexcept { return query_.size(); }
    void clear() noexcept { query_.clear(); }

    const std::vector<FormEntry>& entries() const& noexcept { return query_.entries(); }
    const std::vector<FormEntry>& entries() const&& = delete;

    const FormEntry* entry(std::size_t index) const& noexcept;
    const FormEntry* entry(std::size_t index) const&& = delete;

    bool contains(std::string_view key) const noexcept;
    std::size_t count(std::string_view key) const noexcept;

    const FormEntry* find_first(std::string_view key) const& noexcept;
    const FormEntry* find_first(std::string_view key) const&& = delete;

    std::optional<std::string_view> first_value(std::string_view key) const& noexcept;
    std::optional<std::string_view> first_value(std::string_view key) const&& = delete;

    std::vector<std::optional<std::string_view>> all_values(std::string_view key) const&;
    std::vector<std::optional<std::string_view>> all_values(std::string_view key) const&& = delete;

    Result<std::optional<Text>, QueryError> first_text(std::string_view key) const;
    Result<std::vector<std::optional<Text>>, QueryError> all_texts(std::string_view key) const;

    Result<void, QueryError> append(TextView key, std::optional<TextView> value = std::nullopt);
    Result<void, QueryError> append_utf8(std::string_view key, std::optional<std::string_view> value = std::nullopt);
    void append_bytes(std::string_view key, std::optional<std::string_view> value = std::nullopt);

    Result<void, QueryError> set(TextView key, std::optional<TextView> value = std::nullopt);
    Result<void, QueryError> set_utf8(std::string_view key, std::optional<std::string_view> value = std::nullopt);
    void set_bytes(std::string_view key, std::optional<std::string_view> value = std::nullopt);

    std::size_t remove(std::string_view key) noexcept;

    friend bool operator==(const Form&, const Form&) = default;

private:
    Query query_;
};

QueryOptions to_query_options(const FormOptions& options = {}) noexcept;
std::string_view form_content_type(bool with_utf8_charset = true) noexcept;

Result<void, FormError> validate_form_content_type(
    std::optional<std::string_view> content_type,
    const FormOptions& options = {});

Result<void, FormError> validate_form_headers(
    std::span<const FormHeaderView> headers,
    const FormOptions& options = {});

Result<Form, FormError> decode_form_body(
    std::span<const std::byte> body,
    std::optional<std::string_view> content_type,
    const FormOptions& options = {});

Result<Form, FormError> decode_form_body(
    std::string_view body,
    std::optional<std::string_view> content_type,
    const FormOptions& options = {});

Result<Form, FormError> decode_form_request(
    const Request& request,
    std::optional<std::string_view> content_type,
    const FormOptions& options = {});

Result<Form, FormError> decode_form_request(
    const Request& request,
    std::span<const FormHeaderView> headers,
    const FormOptions& options = {});

Result<std::vector<std::byte>, FormError> encode_form_body(
    const Form& form,
    const FormOptions& options = {});

Result<std::vector<std::byte>, FormError> encode_form_body(
    const Query& query,
    const FormOptions& options = {});

Result<EncodedFormBody, FormError> encode_form_body_with_header(
    const Form& form,
    const FormOptions& options = {});

Result<EncodedFormBody, FormError> encode_form_body_with_header(
    const Query& query,
    const FormOptions& options = {});

Result<std::string, FormError> encode_form_response(
    Response& response,
    const Form& form,
    const FormOptions& options = {});

Result<std::string, FormError> encode_form_response(
    Response& response,
    const Query& query,
    const FormOptions& options = {});

std::string_view to_string(FormHeaderErrorCode code) noexcept;
std::string_view to_string(FormMediaErrorCode code) noexcept;
std::string_view to_string(FormSizeErrorCode code) noexcept;
std::string describe(const FormError& error);

} // namespace cx::http
