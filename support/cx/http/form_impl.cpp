// SPDX-License-Identifier: Apache-2.0

#include <cx/http/form.hpp>

#include <cstddef>
#include <expected>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <variant>
#include <vector>

namespace cx::http {
namespace {

constexpr bool is_ows(char ch) noexcept {
    return ch == ' ' || ch == '\t';
}

constexpr bool is_tchar(unsigned char ch) noexcept {
    if ((ch >= '0' && ch <= '9') || (ch >= 'A' && ch <= 'Z') || (ch >= 'a' && ch <= 'z')) {
        return true;
    }
    switch (ch) {
        case '!':
        case '#':
        case '$':
        case '%':
        case '&':
        case '\'':
        case '*':
        case '+':
        case '-':
        case '.':
        case '^':
        case '_':
        case '`':
        case '|':
        case '~':
            return true;
        default:
            return false;
    }
}

constexpr bool is_valid_header_value_byte(unsigned char ch) noexcept {
    return ch == '\t' || (ch >= 0x20u && ch != 0x7fu);
}

constexpr unsigned char ascii_tolower(unsigned char ch) noexcept {
    if (ch >= 'A' && ch <= 'Z') {
        return static_cast<unsigned char>(ch - 'A' + 'a');
    }
    return ch;
}

bool ascii_iequals(std::string_view lhs, std::string_view rhs) noexcept {
    if (lhs.size() != rhs.size()) {
        return false;
    }
    for (std::size_t i = 0; i < lhs.size(); ++i) {
        if (ascii_tolower(static_cast<unsigned char>(lhs[i])) !=
            ascii_tolower(static_cast<unsigned char>(rhs[i]))) {
            return false;
        }
    }
    return true;
}

std::string_view trim_ows(std::string_view value) noexcept {
    while (!value.empty() && is_ows(value.front())) {
        value.remove_prefix(1);
    }
    while (!value.empty() && is_ows(value.back())) {
        value.remove_suffix(1);
    }
    return value;
}

bool is_valid_token(std::string_view token) noexcept {
    if (token.empty()) {
        return false;
    }
    for (unsigned char ch : token) {
        if (!is_tchar(ch)) {
            return false;
        }
    }
    return true;
}

bool is_valid_media_type_syntax(std::string_view media_type) noexcept {
    const std::size_t slash = media_type.find('/');
    if (slash == std::string_view::npos) {
        return false;
    }
    const std::string_view type = media_type.substr(0, slash);
    const std::string_view subtype = media_type.substr(slash + 1);
    return is_valid_token(type) && is_valid_token(subtype);
}

bool parse_quoted_string(std::string_view input, std::size_t& pos, std::string& out) {
    out.clear();
    if (pos >= input.size() || input[pos] != '"') {
        return false;
    }
    ++pos;
    while (pos < input.size()) {
        const unsigned char ch = static_cast<unsigned char>(input[pos]);
        if (ch == '"') {
            ++pos;
            return true;
        }
        if (ch == '\\') {
            ++pos;
            if (pos >= input.size()) {
                return false;
            }
            const unsigned char escaped = static_cast<unsigned char>(input[pos]);
            if (!is_valid_header_value_byte(escaped)) {
                return false;
            }
            out.push_back(static_cast<char>(escaped));
            ++pos;
            continue;
        }
        if (!is_valid_header_value_byte(ch)) {
            return false;
        }
        out.push_back(static_cast<char>(ch));
        ++pos;
    }
    return false;
}

Result<void, FormError> parse_media_parameters(
    std::string_view tail,
    std::string_view media_type,
    const FormOptions& options) {
    bool saw_charset = false;
    std::size_t pos = 0;

    while (pos < tail.size()) {
        while (pos < tail.size() && is_ows(tail[pos])) {
            ++pos;
        }
        if (pos >= tail.size()) {
            break;
        }
        if (tail[pos] != ';') {
            return std::unexpected(FormError{FormMediaError{
                FormMediaErrorCode::invalid_media_type,
                std::string(media_type),
            }});
        }
        ++pos;
        while (pos < tail.size() && is_ows(tail[pos])) {
            ++pos;
        }
        if (pos >= tail.size()) {
            break;
        }
        if (tail[pos] == ';') {
            continue;
        }

        const std::size_t name_start = pos;
        while (pos < tail.size() && is_tchar(static_cast<unsigned char>(tail[pos]))) {
            ++pos;
        }
        const std::string_view param_name = tail.substr(name_start, pos - name_start);
        if (param_name.empty()) {
            return std::unexpected(FormError{FormMediaError{
                FormMediaErrorCode::invalid_parameter,
                std::string(tail.substr(pos)),
            }});
        }
        if (pos >= tail.size() || tail[pos] != '=') {
            return std::unexpected(FormError{FormMediaError{
                FormMediaErrorCode::invalid_parameter,
                std::string(param_name),
            }});
        }
        ++pos;
        if (pos >= tail.size()) {
            return std::unexpected(FormError{FormMediaError{
                FormMediaErrorCode::invalid_parameter,
                std::string(param_name),
            }});
        }

        std::string param_value;
        if (tail[pos] == '"') {
            if (!parse_quoted_string(tail, pos, param_value)) {
                return std::unexpected(FormError{FormMediaError{
                    FormMediaErrorCode::invalid_parameter,
                    std::string(param_name),
                }});
            }
        } else {
            const std::size_t value_start = pos;
            while (pos < tail.size() && is_tchar(static_cast<unsigned char>(tail[pos]))) {
                ++pos;
            }
            const std::string_view token_value = tail.substr(value_start, pos - value_start);
            if (token_value.empty()) {
                return std::unexpected(FormError{FormMediaError{
                    FormMediaErrorCode::invalid_parameter,
                    std::string(param_name),
                }});
            }
            param_value.assign(token_value);
        }

        if (pos < tail.size() && !is_ows(tail[pos]) && tail[pos] != ';') {
            return std::unexpected(FormError{FormMediaError{
                FormMediaErrorCode::invalid_parameter,
                std::string(param_name),
            }});
        }

        if (ascii_iequals(param_name, "charset")) {
            if (saw_charset) {
                return std::unexpected(FormError{FormMediaError{
                    FormMediaErrorCode::duplicate_charset,
                    std::move(param_value),
                }});
            }
            saw_charset = true;
            if (!ascii_iequals(param_value, "utf-8")) {
                return std::unexpected(FormError{FormMediaError{
                    FormMediaErrorCode::unsupported_charset,
                    std::move(param_value),
                }});
            }
        } else if (!options.allow_extra_media_parameters) {
            return std::unexpected(FormError{FormMediaError{
                FormMediaErrorCode::invalid_parameter,
                std::string(param_name),
            }});
        }
    }

    return {};
}

std::string bytes_to_owned_string(std::span<const std::byte> bytes) {
    std::string out;
    out.reserve(bytes.size());
    for (std::byte byte : bytes) {
        out.push_back(static_cast<char>(std::to_integer<unsigned char>(byte)));
    }
    return out;
}

std::vector<std::byte> string_to_owned_bytes(std::string_view text) {
    std::vector<std::byte> out;
    out.reserve(text.size());
    for (unsigned char ch : text) {
        out.push_back(static_cast<std::byte>(ch));
    }
    return out;
}

Result<Form, FormError> wrap_query_result(Result<Query, QueryError> result) {
    if (!result) {
        return std::unexpected(FormError{result.error()});
    }
    return Form(std::move(*result));
}

std::string_view query_error_name(QueryError code) noexcept {
    switch (code) {
        case QueryError::invalid_percent_encoding:
            return "invalid_percent_encoding";
        case QueryError::invalid_utf8:
            return "invalid_utf8";
        case QueryError::nul_byte:
            return "nul_byte";
        case QueryError::input_too_large:
            return "input_too_large";
        case QueryError::too_many_fields:
            return "too_many_fields";
        case QueryError::decoded_budget_exceeded:
            return "decoded_budget_exceeded";
        case QueryError::output_budget_exceeded:
            return "output_budget_exceeded";
    }
    return "unknown_query_error";
}

} // namespace

Form::Form(Query query) noexcept : query_(std::move(query)) {}

Form::Form(std::vector<FormEntry> entries) noexcept : query_(std::move(entries)) {}

Result<Form, FormError> Form::parse(TextView input, const FormOptions& options) {
    const std::string_view utf8 = input.utf8();
    if (utf8.size() > options.max_input_bytes) {
        return std::unexpected(FormError{FormSizeError{
            FormSizeErrorCode::input_too_large,
            utf8.size(),
            options.max_input_bytes,
        }});
    }
    return wrap_query_result(Query::parse(input, to_query_options(options)));
}

Result<Form, FormError> Form::parse_utf8(std::string_view input, const FormOptions& options) {
    if (input.size() > options.max_input_bytes) {
        return std::unexpected(FormError{FormSizeError{
            FormSizeErrorCode::input_too_large,
            input.size(),
            options.max_input_bytes,
        }});
    }
    return wrap_query_result(Query::parse_utf8(input, to_query_options(options)));
}

Result<Form, FormError> Form::parse_bytes(std::string_view input, const FormOptions& options) {
    if (input.size() > options.max_input_bytes) {
        return std::unexpected(FormError{FormSizeError{
            FormSizeErrorCode::input_too_large,
            input.size(),
            options.max_input_bytes,
        }});
    }
    return wrap_query_result(Query::parse_bytes(input, to_query_options(options)));
}

Result<Form, FormError> Form::parse_body(
    std::span<const std::byte> body,
    std::optional<std::string_view> content_type,
    const FormOptions& options) {
    return decode_form_body(body, content_type, options);
}

Result<Form, FormError> Form::parse_body(
    std::string_view body,
    std::optional<std::string_view> content_type,
    const FormOptions& options) {
    return decode_form_body(body, content_type, options);
}

Result<std::string, FormError> Form::encode(const FormOptions& options) const {
    if (query_.size() > options.max_fields) {
        return std::unexpected(FormError{FormSizeError{
            FormSizeErrorCode::too_many_fields,
            query_.size(),
            options.max_fields,
        }});
    }
    auto encoded = query_.encode(to_query_options(options));
    if (!encoded) {
        return std::unexpected(FormError{encoded.error()});
    }
    if (encoded->size() > options.max_output_bytes) {
        return std::unexpected(FormError{FormSizeError{
            FormSizeErrorCode::output_too_large,
            encoded->size(),
            options.max_output_bytes,
        }});
    }
    return encoded;
}

Result<Text, FormError> Form::encode_text(const FormOptions& options) const {
    if (query_.size() > options.max_fields) {
        return std::unexpected(FormError{FormSizeError{
            FormSizeErrorCode::too_many_fields,
            query_.size(),
            options.max_fields,
        }});
    }
    auto encoded = query_.encode_text(to_query_options(options));
    if (!encoded) {
        return std::unexpected(FormError{encoded.error()});
    }
    const std::string_view utf8 = encoded->utf8();
    if (utf8.size() > options.max_output_bytes) {
        return std::unexpected(FormError{FormSizeError{
            FormSizeErrorCode::output_too_large,
            utf8.size(),
            options.max_output_bytes,
        }});
    }
    return encoded;
}

Result<std::vector<std::byte>, FormError> Form::encode_body(const FormOptions& options) const {
    return encode_form_body(*this, options);
}

Query Form::into_query() && noexcept {
    return std::move(query_);
}

const FormEntry* Form::entry(std::size_t index) const& noexcept {
    return query_.entry(index);
}

bool Form::contains(std::string_view key) const noexcept {
    return query_.contains(key);
}

std::size_t Form::count(std::string_view key) const noexcept {
    return query_.count(key);
}

const FormEntry* Form::find_first(std::string_view key) const& noexcept {
    return query_.find_first(key);
}

std::optional<std::string_view> Form::first_value(std::string_view key) const& noexcept {
    return query_.first_value(key);
}

std::vector<std::optional<std::string_view>> Form::all_values(std::string_view key) const& {
    return query_.all_values(key);
}

Result<std::optional<Text>, QueryError> Form::first_text(std::string_view key) const {
    return query_.first_text(key);
}

Result<std::vector<std::optional<Text>>, QueryError> Form::all_texts(std::string_view key) const {
    return query_.all_texts(key);
}

Result<void, QueryError> Form::append(TextView key, std::optional<TextView> value) {
    return query_.append(key, value);
}

Result<void, QueryError> Form::append_utf8(std::string_view key, std::optional<std::string_view> value) {
    return query_.append_utf8(key, value);
}

void Form::append_bytes(std::string_view key, std::optional<std::string_view> value) {
    query_.append_bytes(key, value);
}

Result<void, QueryError> Form::set(TextView key, std::optional<TextView> value) {
    return query_.set(key, value);
}

Result<void, QueryError> Form::set_utf8(std::string_view key, std::optional<std::string_view> value) {
    return query_.set_utf8(key, value);
}

void Form::set_bytes(std::string_view key, std::optional<std::string_view> value) {
    query_.set_bytes(key, value);
}

std::size_t Form::remove(std::string_view key) noexcept {
    return query_.remove(key);
}

QueryOptions to_query_options(const FormOptions& options) noexcept {
    QueryOptions query_options;
    query_options.plus_as_space = options.plus_as_space;
    query_options.strip_leading_question_mark = options.strip_leading_question_mark;
    query_options.skip_empty_segments = options.skip_empty_segments;
    query_options.max_input_bytes = options.max_input_bytes;
    query_options.max_fields = options.max_fields;
    query_options.max_decoded_bytes = options.max_decoded_bytes;
    query_options.max_output_bytes = options.max_output_bytes;
    return query_options;
}

std::string_view form_content_type(bool with_utf8_charset) noexcept {
    return with_utf8_charset ? kFormUrlEncodedContentType : kFormUrlEncodedMediaType;
}

Result<void, FormError> validate_form_content_type(
    std::optional<std::string_view> content_type,
    const FormOptions& options) {
    if (!content_type.has_value()) {
        return std::unexpected(FormError{FormHeaderError{
            FormHeaderErrorCode::missing_content_type,
            "missing Content-Type header",
        }});
    }
    if (content_type->size() > options.max_header_bytes) {
        return std::unexpected(FormError{FormSizeError{
            FormSizeErrorCode::header_too_large,
            content_type->size(),
            options.max_header_bytes,
        }});
    }
    for (unsigned char ch : *content_type) {
        if (!is_valid_header_value_byte(ch)) {
            return std::unexpected(FormError{FormHeaderError{
                FormHeaderErrorCode::invalid_header_value,
                "Content-Type contains invalid control character",
            }});
        }
    }

    const std::string_view trimmed = trim_ows(*content_type);
    if (trimmed.empty()) {
        return std::unexpected(FormError{FormHeaderError{
            FormHeaderErrorCode::empty_content_type,
            "Content-Type header is empty",
        }});
    }

    std::size_t media_end = 0;
    while (media_end < trimmed.size() && !is_ows(trimmed[media_end]) && trimmed[media_end] != ';') {
        ++media_end;
    }
    const std::string_view media_type = trimmed.substr(0, media_end);
    if (!is_valid_media_type_syntax(media_type)) {
        return std::unexpected(FormError{FormMediaError{
            FormMediaErrorCode::invalid_media_type,
            std::string(media_type),
        }});
    }
    if (!ascii_iequals(media_type, kFormUrlEncodedMediaType)) {
        return std::unexpected(FormError{FormMediaError{
            FormMediaErrorCode::unsupported_media_type,
            std::string(media_type),
        }});
    }

    return parse_media_parameters(trimmed.substr(media_end), media_type, options);
}

Result<void, FormError> validate_form_headers(
    std::span<const FormHeaderView> headers,
    const FormOptions& options) {
    std::optional<std::string_view> content_type;
    for (const FormHeaderView& header : headers) {
        if (!is_valid_token(header.name)) {
            return std::unexpected(FormError{FormHeaderError{
                FormHeaderErrorCode::invalid_header_name,
                std::string(header.name),
            }});
        }
        if (ascii_iequals(header.name, "content-type")) {
            if (content_type.has_value()) {
                return std::unexpected(FormError{FormHeaderError{
                    FormHeaderErrorCode::duplicate_content_type,
                    "duplicate Content-Type header",
                }});
            }
            content_type = header.value;
        }
    }
    return validate_form_content_type(content_type, options);
}

Result<Form, FormError> decode_form_body(
    std::span<const std::byte> body,
    std::optional<std::string_view> content_type,
    const FormOptions& options) {
    auto valid = validate_form_content_type(content_type, options);
    if (!valid) {
        return std::unexpected(valid.error());
    }
    if (body.size() > options.max_input_bytes) {
        return std::unexpected(FormError{FormSizeError{
            FormSizeErrorCode::input_too_large,
            body.size(),
            options.max_input_bytes,
        }});
    }
    const std::string owned_body = bytes_to_owned_string(body);
    return wrap_query_result(Query::parse_utf8(owned_body, to_query_options(options)));
}

Result<Form, FormError> decode_form_body(
    std::string_view body,
    std::optional<std::string_view> content_type,
    const FormOptions& options) {
    auto valid = validate_form_content_type(content_type, options);
    if (!valid) {
        return std::unexpected(valid.error());
    }
    if (body.size() > options.max_input_bytes) {
        return std::unexpected(FormError{FormSizeError{
            FormSizeErrorCode::input_too_large,
            body.size(),
            options.max_input_bytes,
        }});
    }
    return wrap_query_result(Query::parse_utf8(body, to_query_options(options)));
}

Result<Form, FormError> decode_form_request(
    const Request& request,
    std::optional<std::string_view> content_type,
    const FormOptions& options) {
    return decode_form_body(request.body, content_type, options);
}

Result<Form, FormError> decode_form_request(
    const Request& request,
    std::span<const FormHeaderView> headers,
    const FormOptions& options) {
    auto valid = validate_form_headers(headers, options);
    if (!valid) {
        return std::unexpected(valid.error());
    }
    if (request.body.size() > options.max_input_bytes) {
        return std::unexpected(FormError{FormSizeError{
            FormSizeErrorCode::input_too_large,
            request.body.size(),
            options.max_input_bytes,
        }});
    }
    const std::string owned_body = bytes_to_owned_string(request.body);
    return wrap_query_result(Query::parse_utf8(owned_body, to_query_options(options)));
}

Result<std::vector<std::byte>, FormError> encode_form_body(
    const Form& form,
    const FormOptions& options) {
    return encode_form_body(form.query(), options);
}

Result<std::vector<std::byte>, FormError> encode_form_body(
    const Query& query,
    const FormOptions& options) {
    if (query.size() > options.max_fields) {
        return std::unexpected(FormError{FormSizeError{
            FormSizeErrorCode::too_many_fields,
            query.size(),
            options.max_fields,
        }});
    }
    auto encoded = query.encode(to_query_options(options));
    if (!encoded) {
        return std::unexpected(FormError{encoded.error()});
    }
    if (encoded->size() > options.max_output_bytes) {
        return std::unexpected(FormError{FormSizeError{
            FormSizeErrorCode::output_too_large,
            encoded->size(),
            options.max_output_bytes,
        }});
    }
    return string_to_owned_bytes(*encoded);
}

Result<EncodedFormBody, FormError> encode_form_body_with_header(
    const Form& form,
    const FormOptions& options) {
    return encode_form_body_with_header(form.query(), options);
}

Result<EncodedFormBody, FormError> encode_form_body_with_header(
    const Query& query,
    const FormOptions& options) {
    auto body = encode_form_body(query, options);
    if (!body) {
        return std::unexpected(body.error());
    }
    return EncodedFormBody{
        std::string(form_content_type(options.emit_utf8_charset)),
        std::move(*body),
    };
}

Result<std::string, FormError> encode_form_response(
    Response& response,
    const Form& form,
    const FormOptions& options) {
    return encode_form_response(response, form.query(), options);
}

Result<std::string, FormError> encode_form_response(
    Response& response,
    const Query& query,
    const FormOptions& options) {
    auto body = encode_form_body(query, options);
    if (!body) {
        return std::unexpected(body.error());
    }
    response.body = std::move(*body);
    return std::string(form_content_type(options.emit_utf8_charset));
}

std::string_view to_string(FormHeaderErrorCode code) noexcept {
    switch (code) {
        case FormHeaderErrorCode::missing_content_type:
            return "missing_content_type";
        case FormHeaderErrorCode::duplicate_content_type:
            return "duplicate_content_type";
        case FormHeaderErrorCode::empty_content_type:
            return "empty_content_type";
        case FormHeaderErrorCode::invalid_header_name:
            return "invalid_header_name";
        case FormHeaderErrorCode::invalid_header_value:
            return "invalid_header_value";
    }
    return "unknown_header_error";
}

std::string_view to_string(FormMediaErrorCode code) noexcept {
    switch (code) {
        case FormMediaErrorCode::invalid_media_type:
            return "invalid_media_type";
        case FormMediaErrorCode::unsupported_media_type:
            return "unsupported_media_type";
        case FormMediaErrorCode::invalid_parameter:
            return "invalid_parameter";
        case FormMediaErrorCode::unsupported_charset:
            return "unsupported_charset";
        case FormMediaErrorCode::duplicate_charset:
            return "duplicate_charset";
    }
    return "unknown_media_error";
}

std::string_view to_string(FormSizeErrorCode code) noexcept {
    switch (code) {
        case FormSizeErrorCode::header_too_large:
            return "header_too_large";
        case FormSizeErrorCode::input_too_large:
            return "input_too_large";
        case FormSizeErrorCode::output_too_large:
            return "output_too_large";
        case FormSizeErrorCode::too_many_fields:
            return "too_many_fields";
    }
    return "unknown_size_error";
}

std::string describe(const FormError& error) {
    return std::visit(
        [](const auto& err) -> std::string {
            using T = std::decay_t<decltype(err)>;
            if constexpr (std::is_same_v<T, FormHeaderError>) {
                std::string msg(to_string(err.code));
                if (!err.detail.empty()) {
                    msg += ": ";
                    msg += err.detail;
                }
                return msg;
            } else if constexpr (std::is_same_v<T, FormMediaError>) {
                std::string msg(to_string(err.code));
                if (!err.detail.empty()) {
                    msg += ": ";
                    msg += err.detail;
                }
                return msg;
            } else if constexpr (std::is_same_v<T, FormSizeError>) {
                return std::string(to_string(err.code)) + ": actual=" +
                    std::to_string(err.actual) + ", limit=" + std::to_string(err.limit);
            } else {
                return std::string("query_error: ") + std::string(query_error_name(err));
            }
        },
        error);
}

} // namespace cx::http
