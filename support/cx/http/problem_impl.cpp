// SPDX-License-Identifier: Apache-2.0

#include "cx/http/problem.hpp"

#include <algorithm>
#include <array>
#include <charconv>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <optional>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

namespace cx::http {
namespace {

bool is_valid_http_status(unsigned status) noexcept {
    return status >= 100u && status <= 599u;
}

bool is_body_allowed_status(unsigned status) noexcept {
    return status >= 200u && status <= 599u && status != 204u && status != 304u;
}

bool is_ascii_case_insensitive_equal(std::string_view lhs, std::string_view rhs) noexcept {
    if (lhs.size() != rhs.size()) {
        return false;
    }
    for (std::size_t i = 0; i < lhs.size(); ++i) {
        auto to_lower = [](unsigned char c) noexcept -> unsigned char {
            return (c >= 'A' && c <= 'Z') ? static_cast<unsigned char>(c - 'A' + 'a') : c;
        };
        if (to_lower(static_cast<unsigned char>(lhs[i])) != to_lower(static_cast<unsigned char>(rhs[i]))) {
            return false;
        }
    }
    return true;
}

bool is_reserved_framing_header(std::string_view name) noexcept {
    return is_ascii_case_insensitive_equal(name, "Content-Type") ||
           is_ascii_case_insensitive_equal(name, "Content-Length") ||
           is_ascii_case_insensitive_equal(name, "Transfer-Encoding");
}

bool is_valid_http_version(std::string_view version) noexcept {
    if (version.empty()) {
        return false;
    }
    for (unsigned char c : version) {
        if (c <= 0x20u || c >= 0x7Fu) {
            return false;
        }
    }
    return true;
}

bool is_valid_reason_phrase(std::string_view reason) noexcept {
    if (!is_valid_utf8(reason)) {
        return false;
    }
    for (unsigned char c : reason) {
        if ((c < 0x20u && c != '\t') || c == 0x7Fu) {
            return false;
        }
    }
    return true;
}

std::optional<ProblemError> validate_text_field(
    std::string_view value,
    std::string_view field_name,
    std::size_t max_field_bytes) {
    if (max_field_bytes > 0 && value.size() > max_field_bytes) {
        return ProblemError{
            ProblemErrorCode::output_too_large,
            std::string(field_name),
            std::nullopt,
        };
    }
    if (!is_valid_utf8(value)) {
        return ProblemError{
            ProblemErrorCode::invalid_utf8,
            std::string(field_name),
            std::nullopt,
        };
    }
    return std::nullopt;
}

std::string indexed_error_field(std::size_t index, std::string_view member) {
    std::string name = "errors[";
    name += std::to_string(index);
    name += "].";
    name += member;
    return name;
}

class BoundedJsonWriter {
public:
    explicit BoundedJsonWriter(std::size_t max_bytes) : max_bytes_(max_bytes) {
        out_.reserve(std::min<std::size_t>(256, max_bytes_));
    }

    bool append_char(char ch) {
        if (out_.size() >= max_bytes_) {
            return false;
        }
        out_.push_back(ch);
        return true;
    }

    bool append_raw(std::string_view sv) {
        if (sv.size() > max_bytes_ - out_.size()) {
            return false;
        }
        out_.append(sv);
        return true;
    }

    bool append_uint(unsigned value) {
        std::array<char, 16> buf{};
        auto [ptr, ec] = std::to_chars(buf.data(), buf.data() + buf.size(), value);
        if (ec != std::errc{}) {
            return false;
        }
        return append_raw(std::string_view(buf.data(), static_cast<std::size_t>(ptr - buf.data())));
    }

    bool append_json_string(std::string_view text) {
        constexpr std::string_view kHex = "0123456789abcdef";
        if (!append_char('"')) {
            return false;
        }
        for (unsigned char uc : text) {
            switch (uc) {
                case '"':
                    if (!append_raw("\\\"")) {
                        return false;
                    }
                    break;
                case '\\':
                    if (!append_raw("\\\\")) {
                        return false;
                    }
                    break;
                case '\b':
                    if (!append_raw("\\b")) {
                        return false;
                    }
                    break;
                case '\f':
                    if (!append_raw("\\f")) {
                        return false;
                    }
                    break;
                case '\n':
                    if (!append_raw("\\n")) {
                        return false;
                    }
                    break;
                case '\r':
                    if (!append_raw("\\r")) {
                        return false;
                    }
                    break;
                case '\t':
                    if (!append_raw("\\t")) {
                        return false;
                    }
                    break;
                default:
                    if (uc < 0x20u) {
                        const std::array<char, 6> esc{
                            '\\',
                            'u',
                            '0',
                            '0',
                            kHex[(uc >> 4u) & 0x0Fu],
                            kHex[uc & 0x0Fu],
                        };
                        if (!append_raw(std::string_view(esc.data(), esc.size()))) {
                            return false;
                        }
                    } else {
                        if (!append_char(static_cast<char>(uc))) {
                            return false;
                        }
                    }
                    break;
            }
        }
        return append_char('"');
    }

    bool write_key(std::string_view key, bool& need_comma) {
        if (need_comma && !append_char(',')) {
            return false;
        }
        need_comma = true;
        return append_json_string(key) && append_char(':');
    }

    bool write_string_member(std::string_view key, std::string_view value, bool& need_comma) {
        return write_key(key, need_comma) && append_json_string(value);
    }

    bool write_uint_member(std::string_view key, unsigned value, bool& need_comma) {
        return write_key(key, need_comma) && append_uint(value);
    }

    std::string take() && {
        return std::move(out_);
    }

private:
    std::string out_;
    std::size_t max_bytes_ = 0;
};

} // namespace

std::string_view default_reason_phrase(unsigned status) noexcept {
    switch (status) {
        case 100: return "Continue";
        case 101: return "Switching Protocols";
        case 200: return "OK";
        case 201: return "Created";
        case 202: return "Accepted";
        case 204: return "No Content";
        case 301: return "Moved Permanently";
        case 302: return "Found";
        case 303: return "See Other";
        case 304: return "Not Modified";
        case 307: return "Temporary Redirect";
        case 308: return "Permanent Redirect";
        case 400: return "Bad Request";
        case 401: return "Unauthorized";
        case 402: return "Payment Required";
        case 403: return "Forbidden";
        case 404: return "Not Found";
        case 405: return "Method Not Allowed";
        case 406: return "Not Acceptable";
        case 408: return "Request Timeout";
        case 409: return "Conflict";
        case 410: return "Gone";
        case 411: return "Length Required";
        case 412: return "Precondition Failed";
        case 413: return "Content Too Large";
        case 414: return "URI Too Long";
        case 415: return "Unsupported Media Type";
        case 416: return "Range Not Satisfiable";
        case 417: return "Expectation Failed";
        case 421: return "Misdirected Request";
        case 422: return "Unprocessable Content";
        case 423: return "Locked";
        case 424: return "Failed Dependency";
        case 426: return "Upgrade Required";
        case 428: return "Precondition Required";
        case 429: return "Too Many Requests";
        case 431: return "Request Header Fields Too Large";
        case 451: return "Unavailable For Legal Reasons";
        case 500: return "Internal Server Error";
        case 501: return "Not Implemented";
        case 502: return "Bad Gateway";
        case 503: return "Service Unavailable";
        case 504: return "Gateway Timeout";
        case 505: return "HTTP Version Not Supported";
        case 507: return "Insufficient Storage";
        case 511: return "Network Authentication Required";
        default: return {};
    }
}

bool is_valid_utf8(std::string_view text) noexcept {
    const std::size_t n = text.size();
    std::size_t i = 0;
    while (i < n) {
        const auto b0 = static_cast<unsigned char>(text[i]);
        if (b0 <= 0x7Fu) {
            ++i;
            continue;
        }
        if (b0 >= 0xC2u && b0 <= 0xDFu) {
            if (i + 1 >= n) {
                return false;
            }
            const auto b1 = static_cast<unsigned char>(text[i + 1]);
            if (b1 < 0x80u || b1 > 0xBFu) {
                return false;
            }
            i += 2;
            continue;
        }
        if (b0 >= 0xE0u && b0 <= 0xEFu) {
            if (i + 2 >= n) {
                return false;
            }
            const auto b1 = static_cast<unsigned char>(text[i + 1]);
            const auto b2 = static_cast<unsigned char>(text[i + 2]);
            if (b2 < 0x80u || b2 > 0xBFu) {
                return false;
            }
            if (b0 == 0xE0u) {
                if (b1 < 0xA0u || b1 > 0xBFu) {
                    return false;
                }
            } else if (b0 == 0xEDu) {
                if (b1 < 0x80u || b1 > 0x9Fu) {
                    return false;
                }
            } else if (b1 < 0x80u || b1 > 0xBFu) {
                return false;
            }
            i += 3;
            continue;
        }
        if (b0 >= 0xF0u && b0 <= 0xF4u) {
            if (i + 3 >= n) {
                return false;
            }
            const auto b1 = static_cast<unsigned char>(text[i + 1]);
            const auto b2 = static_cast<unsigned char>(text[i + 2]);
            const auto b3 = static_cast<unsigned char>(text[i + 3]);
            if (b2 < 0x80u || b2 > 0xBFu || b3 < 0x80u || b3 > 0xBFu) {
                return false;
            }
            if (b0 == 0xF0u) {
                if (b1 < 0x90u || b1 > 0xBFu) {
                    return false;
                }
            } else if (b0 == 0xF4u) {
                if (b1 < 0x80u || b1 > 0x8Fu) {
                    return false;
                }
            } else if (b1 < 0x80u || b1 > 0xBFu) {
                return false;
            }
            i += 4;
            continue;
        }
        return false;
    }
    return true;
}

Result<std::string, ProblemError> serialize_problem_json(
    const Problem& problem,
    const ProblemSerializeOptions& options) {
    if (!is_valid_http_status(problem.status) ||
        (options.require_error_status && problem.status < 400u)) {
        return std::unexpected(ProblemError{
            ProblemErrorCode::invalid_status,
            "status",
            std::nullopt,
        });
    }
    if (problem.errors.size() > options.max_errors) {
        return std::unexpected(ProblemError{
            ProblemErrorCode::too_many_errors,
            "errors",
            std::nullopt,
        });
    }

    if (auto err = validate_text_field(problem.type, "type", options.max_field_bytes)) {
        return std::unexpected(std::move(*err));
    }
    if (auto err = validate_text_field(problem.title, "title", options.max_field_bytes)) {
        return std::unexpected(std::move(*err));
    }
    if (auto err = validate_text_field(problem.detail, "detail", options.max_field_bytes)) {
        return std::unexpected(std::move(*err));
    }
    if (auto err = validate_text_field(problem.instance, "instance", options.max_field_bytes)) {
        return std::unexpected(std::move(*err));
    }

    for (std::size_t i = 0; i < problem.errors.size(); ++i) {
        const auto& item = problem.errors[i];
        if (auto err = validate_text_field(item.path, indexed_error_field(i, "path"), options.max_field_bytes)) {
            return std::unexpected(std::move(*err));
        }
        if (auto err = validate_text_field(item.code, indexed_error_field(i, "code"), options.max_field_bytes)) {
            return std::unexpected(std::move(*err));
        }
        if (auto err = validate_text_field(item.message, indexed_error_field(i, "message"), options.max_field_bytes)) {
            return std::unexpected(std::move(*err));
        }
    }

    BoundedJsonWriter writer(options.max_bytes);
    if (!writer.append_char('{')) {
        return std::unexpected(ProblemError{ProblemErrorCode::output_too_large, "body", std::nullopt});
    }

    bool need_comma = false;
    if (!problem.type.empty()) {
        if (!writer.write_string_member("type", problem.type, need_comma)) {
            return std::unexpected(ProblemError{ProblemErrorCode::output_too_large, "type", std::nullopt});
        }
    }

    std::string_view effective_title = problem.title;
    if (effective_title.empty() && (problem.type.empty() || problem.type == "about:blank")) {
        effective_title = default_reason_phrase(problem.status);
    }
    if (!effective_title.empty()) {
        if (!writer.write_string_member("title", effective_title, need_comma)) {
            return std::unexpected(ProblemError{ProblemErrorCode::output_too_large, "title", std::nullopt});
        }
    }

    if (!writer.write_uint_member("status", problem.status, need_comma)) {
        return std::unexpected(ProblemError{ProblemErrorCode::output_too_large, "status", std::nullopt});
    }

    if (!problem.detail.empty()) {
        if (!writer.write_string_member("detail", problem.detail, need_comma)) {
            return std::unexpected(ProblemError{ProblemErrorCode::output_too_large, "detail", std::nullopt});
        }
    }

    if (!problem.instance.empty()) {
        if (!writer.write_string_member("instance", problem.instance, need_comma)) {
            return std::unexpected(ProblemError{ProblemErrorCode::output_too_large, "instance", std::nullopt});
        }
    }

    if (!problem.errors.empty() || options.emit_empty_errors) {
        if (!writer.write_key("errors", need_comma) || !writer.append_char('[')) {
            return std::unexpected(ProblemError{ProblemErrorCode::output_too_large, "errors", std::nullopt});
        }
        for (std::size_t i = 0; i < problem.errors.size(); ++i) {
            if (i > 0 && !writer.append_char(',')) {
                return std::unexpected(ProblemError{ProblemErrorCode::output_too_large, "errors", std::nullopt});
            }
            if (!writer.append_char('{')) {
                return std::unexpected(ProblemError{ProblemErrorCode::output_too_large, "errors", std::nullopt});
            }
            const auto& item = problem.errors[i];
            bool item_comma = false;
            if (!writer.write_string_member("path", item.path, item_comma)) {
                return std::unexpected(ProblemError{
                    ProblemErrorCode::output_too_large,
                    indexed_error_field(i, "path"),
                    std::nullopt,
                });
            }
            if (!writer.write_string_member("code", item.code, item_comma)) {
                return std::unexpected(ProblemError{
                    ProblemErrorCode::output_too_large,
                    indexed_error_field(i, "code"),
                    std::nullopt,
                });
            }
            if (!writer.write_string_member("message", item.message, item_comma)) {
                return std::unexpected(ProblemError{
                    ProblemErrorCode::output_too_large,
                    indexed_error_field(i, "message"),
                    std::nullopt,
                });
            }
            if (!writer.append_char('}')) {
                return std::unexpected(ProblemError{ProblemErrorCode::output_too_large, "errors", std::nullopt});
            }
        }
        if (!writer.append_char(']')) {
            return std::unexpected(ProblemError{ProblemErrorCode::output_too_large, "errors", std::nullopt});
        }
    }

    if (!writer.append_char('}')) {
        return std::unexpected(ProblemError{ProblemErrorCode::output_too_large, "body", std::nullopt});
    }

    return std::move(writer).take();
}

Result<Response, ProblemError> build_problem_response(
    const Problem& problem,
    const ProblemResponseOptions& options) {
    if (!is_body_allowed_status(problem.status) ||
        (options.serialize.require_error_status && problem.status < 400u)) {
        return std::unexpected(ProblemError{
            ProblemErrorCode::invalid_status,
            "status",
            std::nullopt,
        });
    }

    if (!is_valid_http_version(options.version)) {
        return std::unexpected(ProblemError{
            ProblemErrorCode::invalid_header_input,
            "version",
            std::nullopt,
        });
    }

    std::string reason_phrase = options.reason;
    if (reason_phrase.empty()) {
        const std::string_view fallback = default_reason_phrase(problem.status);
        reason_phrase = fallback.empty() ? std::string("Error") : std::string(fallback);
    } else if (!is_valid_reason_phrase(reason_phrase)) {
        return std::unexpected(ProblemError{
            ProblemErrorCode::invalid_header_input,
            "reason",
            std::nullopt,
        });
    }

    auto json_result = serialize_problem_json(problem, options.serialize);
    if (!json_result) {
        return std::unexpected(std::move(json_result.error()));
    }

    const std::string& json = *json_result;
    std::vector<std::byte> body;
    body.reserve(json.size());
    for (char ch : json) {
        body.push_back(static_cast<std::byte>(static_cast<unsigned char>(ch)));
    }

    Headers headers(options.header_options);
    for (const auto& extra : options.extra_headers) {
        if (is_reserved_framing_header(extra.name)) {
            return std::unexpected(ProblemError{
                ProblemErrorCode::invalid_header_input,
                "extra_headers",
                std::nullopt,
            });
        }
        auto appended = headers.append(extra.name, extra.value);
        if (!appended) {
            return std::unexpected(ProblemError{
                ProblemErrorCode::header_error,
                "extra_headers",
                appended.error(),
            });
        }
    }

    auto ct_res = headers.set("Content-Type", kProblemMediaType);
    if (!ct_res) {
        return std::unexpected(ProblemError{
            ProblemErrorCode::header_error,
            "Content-Type",
            ct_res.error(),
        });
    }

    const std::string content_length = std::to_string(body.size());
    auto cl_res = headers.set("Content-Length", content_length);
    if (!cl_res) {
        return std::unexpected(ProblemError{
            ProblemErrorCode::header_error,
            "Content-Length",
            cl_res.error(),
        });
    }

    Response response;
    response.status = problem.status;
    response.reason = std::move(reason_phrase);
    response.version = options.version;
    response.headers = std::move(headers);
    response.body = std::move(body);
    return response;
}

ProblemBuilder::ProblemBuilder(
    unsigned status,
    std::string title,
    std::string type) {
    problem_.status = status;
    problem_.title = std::move(title);
    problem_.type = std::move(type);
}

ProblemBuilder& ProblemBuilder::status(unsigned value) {
    problem_.status = value;
    return *this;
}

ProblemBuilder& ProblemBuilder::type(std::string value) {
    problem_.type = std::move(value);
    return *this;
}

ProblemBuilder& ProblemBuilder::title(std::string value) {
    problem_.title = std::move(value);
    return *this;
}

ProblemBuilder& ProblemBuilder::detail(std::string value) {
    problem_.detail = std::move(value);
    return *this;
}

ProblemBuilder& ProblemBuilder::instance(std::string value) {
    problem_.instance = std::move(value);
    return *this;
}

ProblemBuilder& ProblemBuilder::add_error(
    std::string path,
    std::string code,
    std::string message) {
    problem_.errors.push_back(ProblemFieldError{
        std::move(path),
        std::move(code),
        std::move(message),
    });
    return *this;
}

ProblemBuilder& ProblemBuilder::add_error(ProblemFieldError error) {
    problem_.errors.push_back(std::move(error));
    return *this;
}

ProblemBuilder& ProblemBuilder::max_bytes(std::size_t limit) {
    options_.serialize.max_bytes = limit;
    return *this;
}

ProblemBuilder& ProblemBuilder::max_errors(std::size_t limit) {
    options_.serialize.max_errors = limit;
    return *this;
}

ProblemBuilder& ProblemBuilder::max_field_bytes(std::size_t limit) {
    options_.serialize.max_field_bytes = limit;
    return *this;
}

ProblemBuilder& ProblemBuilder::require_error_status(bool enabled) {
    options_.serialize.require_error_status = enabled;
    return *this;
}

ProblemBuilder& ProblemBuilder::emit_empty_errors(bool enabled) {
    options_.serialize.emit_empty_errors = enabled;
    return *this;
}

ProblemBuilder& ProblemBuilder::header_options(HeaderOptions options) {
    options_.header_options = options;
    return *this;
}

ProblemBuilder& ProblemBuilder::header(std::string name, std::string value) {
    options_.extra_headers.push_back(Header{std::move(name), std::move(value)});
    return *this;
}

ProblemBuilder& ProblemBuilder::version(std::string value) {
    options_.version = std::move(value);
    return *this;
}

ProblemBuilder& ProblemBuilder::reason(std::string value) {
    options_.reason = std::move(value);
    return *this;
}

Result<std::string, ProblemError> ProblemBuilder::build_json() const {
    return serialize_problem_json(problem_, options_.serialize);
}

Result<Response, ProblemError> ProblemBuilder::build_response() const {
    return build_problem_response(problem_, options_);
}

} // namespace cx::http
