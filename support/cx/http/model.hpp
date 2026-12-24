// SPDX-License-Identifier: Apache-2.0
#pragma once

#ifndef CX_HTTP_BUILDING_MODULE
#include <cx/core/model.hpp>
#include <cx/http/exchange.hpp>
#include <cstddef>
#include <cstring>
#include <expected>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#endif

namespace cx::http {

/// Configuration options for HTTP JSON model decoding and encoding.
struct JsonOptions {
    std::size_t max_bytes = 1024u * 1024u;
    cx::model::options model{};
};

/// High-level error categories for HTTP JSON model conversion.
enum class JsonErrorCode {
    media_type,
    size_limit,
    header,
    validation,
};

/// Operation stage where a JSON HTTP bridge failure occurred.
enum class JsonOperation {
    check_content_type,
    check_size,
    validate_json,
    dump_json,
    set_header,
};

/// Diagnostic payload for Content-Type validation failures (without raw payload echoes).
struct JsonMediaTypeError {
    std::string message;
};

/// Diagnostic payload for size bound failures (without raw payload echoes).
struct JsonSizeError {
    std::size_t actual_bytes = 0;
    std::size_t max_bytes = 0;
    std::string message;
};

/// Error returned by decode_json and json_response, preserving model::validation_error and HeaderError.
class JsonError {
public:
    using Cause = std::variant<
        JsonMediaTypeError,
        JsonSizeError,
        HeaderError,
        cx::model::validation_error>;

    [[nodiscard]] static JsonError media_type_failure(
        std::string message,
        JsonOperation op = JsonOperation::check_content_type) {
        return JsonError(JsonMediaTypeError{std::move(message)}, op);
    }

    [[nodiscard]] static JsonError size_failure(
        std::size_t actual_bytes,
        std::size_t max_bytes,
        std::string message,
        JsonOperation op = JsonOperation::check_size) {
        return JsonError(JsonSizeError{actual_bytes, max_bytes, std::move(message)}, op);
    }

    [[nodiscard]] static JsonError header_failure(
        HeaderError error,
        JsonOperation op = JsonOperation::set_header) noexcept {
        return JsonError(error, op);
    }

    [[nodiscard]] static JsonError validation_failure(
        cx::model::validation_error error,
        JsonOperation op = JsonOperation::validate_json) noexcept {
        return JsonError(std::move(error), op);
    }

    [[nodiscard]] constexpr JsonErrorCode kind() const noexcept {
        if (std::holds_alternative<JsonMediaTypeError>(cause_))
            return JsonErrorCode::media_type;
        if (std::holds_alternative<JsonSizeError>(cause_))
            return JsonErrorCode::size_limit;
        if (std::holds_alternative<HeaderError>(cause_))
            return JsonErrorCode::header;
        return JsonErrorCode::validation;
    }

    [[nodiscard]] constexpr JsonOperation operation_id() const noexcept { return operation_; }

    [[nodiscard]] constexpr std::string_view domain() const noexcept { return "cx.http.model"; }

    [[nodiscard]] constexpr std::string_view code() const noexcept {
        switch (kind()) {
        case JsonErrorCode::media_type:
            return "cx.http.model.unsupported_media_type";
        case JsonErrorCode::size_limit:
            return "cx.http.model.size_limit";
        case JsonErrorCode::header:
            return "cx.http.model.header_error";
        case JsonErrorCode::validation:
            return "cx.http.model.validation_failed";
        }
        return "cx.http.model.unknown";
    }

    [[nodiscard]] constexpr std::string_view operation() const noexcept {
        switch (operation_) {
        case JsonOperation::check_content_type:
            return "http::check_content_type";
        case JsonOperation::check_size:
            return "http::check_size";
        case JsonOperation::validate_json:
            return "model::validate_json";
        case JsonOperation::dump_json:
            return "model::dump_json";
        case JsonOperation::set_header:
            return "http::Headers::set";
        }
        return "";
    }

    [[nodiscard]] constexpr std::string_view message() const noexcept {
        if (const auto* mt = std::get_if<JsonMediaTypeError>(&cause_))
            return mt->message;
        if (const auto* sz = std::get_if<JsonSizeError>(&cause_))
            return sz->message;
        if (const auto* hdr = std::get_if<HeaderError>(&cause_)) {
            switch (*hdr) {
            case HeaderError::invalid_name:
                return "Invalid HTTP header name";
            case HeaderError::invalid_value:
                return "Invalid HTTP header value";
            case HeaderError::too_many_fields:
                return "Too many HTTP header fields";
            case HeaderError::too_many_bytes:
                return "HTTP headers exceed byte limit";
            }
            return "HTTP header error";
        }
        return operation_ == JsonOperation::dump_json
            ? "JSON model serialization failed"
            : "JSON model validation failed";
    }

    [[nodiscard]] constexpr const Cause& cause() const noexcept { return cause_; }

    [[nodiscard]] constexpr const JsonMediaTypeError* media_type_error() const noexcept {
        return std::get_if<JsonMediaTypeError>(&cause_);
    }

    [[nodiscard]] constexpr const JsonSizeError* size_error() const noexcept {
        return std::get_if<JsonSizeError>(&cause_);
    }

    [[nodiscard]] constexpr const HeaderError* header_error() const noexcept {
        return std::get_if<HeaderError>(&cause_);
    }

    [[nodiscard]] constexpr const cx::model::validation_error* validation_error() const noexcept {
        return std::get_if<cx::model::validation_error>(&cause_);
    }

private:
    JsonError(Cause cause, JsonOperation op) noexcept
        : cause_(std::move(cause)), operation_(op) {}

    Cause cause_;
    JsonOperation operation_;
};

namespace detail {

[[nodiscard]] constexpr bool is_ows(char ch) noexcept {
    return ch == ' ' || ch == '\t';
}

[[nodiscard]] constexpr std::string_view trim_ows(std::string_view sv) noexcept {
    while (!sv.empty() && is_ows(sv.front())) {
        sv.remove_prefix(1);
    }
    while (!sv.empty() && is_ows(sv.back())) {
        sv.remove_suffix(1);
    }
    return sv;
}

[[nodiscard]] constexpr char ascii_tolower(char ch) noexcept {
    const auto uch = static_cast<unsigned char>(ch);
    if (uch >= static_cast<unsigned char>('A') && uch <= static_cast<unsigned char>('Z')) {
        return static_cast<char>(uch + (static_cast<unsigned char>('a') - static_cast<unsigned char>('A')));
    }
    return ch;
}

[[nodiscard]] constexpr bool iequals_ascii(std::string_view a, std::string_view b) noexcept {
    if (a.size() != b.size()) {
        return false;
    }
    for (std::size_t i = 0; i < a.size(); ++i) {
        if (ascii_tolower(a[i]) != ascii_tolower(b[i])) {
            return false;
        }
    }
    return true;
}

[[nodiscard]] inline Result<void, JsonError> validate_json_content_type(std::string_view header_value) {
    const std::size_t first_semi = header_value.find(';');
    const std::string_view media_type = trim_ows(header_value.substr(0, first_semi));
    if (!iequals_ascii(media_type, "application/json")) {
        return std::unexpected(JsonError::media_type_failure(
            "Unsupported Content-Type media type; expected application/json"));
    }

    bool seen_charset = false;
    std::size_t semi = first_semi;
    while (semi != std::string_view::npos) {
        std::size_t pos = semi + 1;
        while (pos < header_value.size() && is_ows(header_value[pos])) {
            ++pos;
        }
        if (pos >= header_value.size()) {
            return std::unexpected(JsonError::media_type_failure(
                "Malformed Content-Type parameter"));
        }

        const std::size_t eq = header_value.find('=', pos);
        if (eq == std::string_view::npos) {
            return std::unexpected(JsonError::media_type_failure(
                "Malformed Content-Type parameter"));
        }
        const std::size_t next_semi_before_eq = header_value.find(';', pos);
        if (next_semi_before_eq != std::string_view::npos && next_semi_before_eq < eq) {
            return std::unexpected(JsonError::media_type_failure(
                "Malformed Content-Type parameter"));
        }

        const std::string_view name = header_value.substr(pos, eq - pos);
        if (name.empty()) {
            return std::unexpected(JsonError::media_type_failure(
                "Malformed Content-Type parameter"));
        }

        const std::size_t val_pos = eq + 1;
        if (val_pos >= header_value.size()) {
            return std::unexpected(JsonError::media_type_failure(
                "Malformed Content-Type parameter value"));
        }

        std::string param_value;
        if (header_value[val_pos] == '"') {
            std::size_t i = val_pos + 1;
            bool closed = false;
            while (i < header_value.size()) {
                const char ch = header_value[i++];
                if (ch == '"') {
                    closed = true;
                    break;
                }
                if (ch == '\\') {
                    if (i >= header_value.size()) {
                        return std::unexpected(JsonError::media_type_failure(
                            "Malformed quoted Content-Type parameter"));
                    }
                    const unsigned char next = static_cast<unsigned char>(header_value[i++]);
                    if ((next < 0x20u && next != static_cast<unsigned char>('\t')) || next == 0x7Fu) {
                        return std::unexpected(JsonError::media_type_failure(
                            "Malformed quoted Content-Type parameter"));
                    }
                    param_value.push_back(static_cast<char>(next));
                } else {
                    const unsigned char uch = static_cast<unsigned char>(ch);
                    if ((uch < 0x20u && uch != static_cast<unsigned char>('\t')) || uch == 0x7Fu) {
                        return std::unexpected(JsonError::media_type_failure(
                            "Malformed quoted Content-Type parameter"));
                    }
                    param_value.push_back(ch);
                }
            }
            if (!closed) {
                return std::unexpected(JsonError::media_type_failure(
                    "Unterminated quoted Content-Type parameter"));
            }
            while (i < header_value.size() && is_ows(header_value[i])) {
                ++i;
            }
            if (i < header_value.size() && header_value[i] != ';') {
                return std::unexpected(JsonError::media_type_failure(
                    "Malformed Content-Type parameter"));
            }
            semi = (i < header_value.size()) ? i : std::string_view::npos;
        } else {
            if (is_ows(header_value[val_pos])) {
                return std::unexpected(JsonError::media_type_failure(
                    "Malformed Content-Type parameter value"));
            }
            const std::size_t next_semi = header_value.find(';', val_pos);
            const std::string_view raw_val = trim_ows(
                next_semi == std::string_view::npos
                    ? header_value.substr(val_pos)
                    : header_value.substr(val_pos, next_semi - val_pos));
            if (raw_val.empty()) {
                return std::unexpected(JsonError::media_type_failure(
                    "Malformed Content-Type parameter value"));
            }
            for (const char ch : raw_val) {
                if (is_ows(ch) || ch == '"') {
                    return std::unexpected(JsonError::media_type_failure(
                        "Malformed Content-Type parameter value"));
                }
            }
            param_value.assign(raw_val);
            semi = next_semi;
        }

        if (!iequals_ascii(name, "charset")) {
            return std::unexpected(JsonError::media_type_failure(
                "Unsupported Content-Type parameter; only optional charset=utf-8 is supported"));
        }
        if (seen_charset) {
            return std::unexpected(JsonError::media_type_failure(
                "Duplicate charset parameter in Content-Type"));
        }
        seen_charset = true;
        if (!iequals_ascii(param_value, "utf-8")) {
            return std::unexpected(JsonError::media_type_failure(
                "Unsupported Content-Type charset; expected utf-8"));
        }
    }

    return {};
}

[[nodiscard]] constexpr std::string_view reason_phrase(unsigned status) noexcept {
    switch (status) {
    case 200: return "OK";
    case 201: return "Created";
    case 202: return "Accepted";
    case 204: return "No Content";
    case 400: return "Bad Request";
    case 401: return "Unauthorized";
    case 403: return "Forbidden";
    case 404: return "Not Found";
    case 405: return "Method Not Allowed";
    case 409: return "Conflict";
    case 413: return "Content Too Large";
    case 415: return "Unsupported Media Type";
    case 422: return "Unprocessable Content";
    case 429: return "Too Many Requests";
    case 500: return "Internal Server Error";
    case 502: return "Bad Gateway";
    case 503: return "Service Unavailable";
    default: return "";
    }
}

} // namespace detail

/// Validates request Content-Type and byte bound, then decodes and validates Model via cx::model::validate_json.
template <class Model>
[[nodiscard]] inline Result<Model, JsonError>
decode_json(const Request& request, JsonOptions options = {}) {
    const auto content_types = request.headers.all("content-type");
    if (content_types.empty()) {
        return std::unexpected(JsonError::media_type_failure(
            "Missing Content-Type header; expected application/json"));
    }
    if (content_types.size() > 1) {
        return std::unexpected(JsonError::media_type_failure(
            "Multiple Content-Type headers are not allowed"));
    }
    if (auto media_check = detail::validate_json_content_type(content_types.front()); !media_check) {
        return std::unexpected(std::move(media_check.error()));
    }

    if (request.body.size() > options.max_bytes) {
        return std::unexpected(JsonError::size_failure(
            request.body.size(),
            options.max_bytes,
            "JSON request body exceeds max_bytes",
            JsonOperation::check_size));
    }

    const std::string_view payload = request.body.empty()
        ? std::string_view{}
        : std::string_view(reinterpret_cast<const char*>(request.body.data()), request.body.size());

    cx::model::options model_options = options.model;
    model_options.max_bytes = options.max_bytes;

    auto parsed = cx::model::validate_json<Model>(payload, model_options);
    if (!parsed) {
        return std::unexpected(JsonError::validation_failure(
            std::move(parsed.error()),
            JsonOperation::validate_json));
    }
    return std::move(*parsed);
}

/// Serializes Model via cx::model::dump_json and builds an HTTP Response with JSON Content-Type and Content-Length.
template <class Model>
[[nodiscard]] inline Result<Response, JsonError>
json_response(const Model& value, unsigned status = 200, JsonOptions options = {}) {
    cx::model::options model_options = options.model;
    model_options.max_bytes = options.max_bytes;

    auto dumped = cx::model::dump_json<Model>(value, model_options);
    if (!dumped) {
        return std::unexpected(JsonError::validation_failure(
            std::move(dumped.error()),
            JsonOperation::dump_json));
    }

    if (dumped->size() > options.max_bytes) {
        return std::unexpected(JsonError::size_failure(
            dumped->size(),
            options.max_bytes,
            "Serialized JSON response exceeds max_bytes",
            JsonOperation::check_size));
    }

    Response response;
    response.status = status;
    response.reason = std::string(detail::reason_phrase(status));
    response.version = "HTTP/1.1";

    if (auto res = response.headers.set("Content-Type", "application/json; charset=utf-8"); !res) {
        return std::unexpected(JsonError::header_failure(res.error()));
    }
    if (auto res = response.headers.set("Content-Length", std::to_string(dumped->size())); !res) {
        return std::unexpected(JsonError::header_failure(res.error()));
    }

    response.body.resize(dumped->size());
    if (!dumped->empty()) {
        std::memcpy(response.body.data(), dumped->data(), dumped->size());
    }

    return response;
}

} // namespace cx::http
