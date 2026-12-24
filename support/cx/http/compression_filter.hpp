// SPDX-License-Identifier: Apache-2.0
#pragma once

#ifndef CX_HTTP_BUILDING_MODULE
#include <cx/http/compression.hpp>
#include <cx/http/exchange.hpp>
#include <algorithm>
#include <cstddef>
#include <functional>
#include <iterator>
#include <new>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>
#endif

namespace cx::http {

enum class CodecFailurePolicy {
    fail_response,
    identity_fallback,
};

enum class CompressionFailureKind {
    codec_error,
    client_rejected_identity,
    body_limit_exceeded,
};

struct CompressionFailure {
    CompressionFailureKind kind = CompressionFailureKind::codec_error;
    std::optional<CompressionErrorCode> compression_error;
};

struct CompressionFilterOptions {
    bool enabled = true;
    CompressionOptions codec{};
    std::size_t min_body_bytes = 1;
    bool allow_wildcard = true;
    bool only_if_smaller = false;
    bool reject_unacceptable_identity = false;
    CodecFailurePolicy failure_policy = CodecFailurePolicy::fail_response;
    unsigned failure_status = 500;
    std::string failure_reason = "Internal Server Error";
    std::string failure_body = "compression failed\n";
    std::function<void(const CompressionFailure&)> on_failure{};
};

struct AcceptEncodingDecision {
    bool accept_encoding_present = false;
    bool use_gzip = false;
    bool identity_allowed = true;
    int gzip_q_thousandths = 0;
    int identity_q_thousandths = 1000;
};

struct CompressionFilterOutcome {
    Response response;
    bool compressed = false;
    std::optional<CompressionFailure> failure;
};

namespace {

[[nodiscard]] constexpr char ascii_tolower(char ch) noexcept {
    if (ch >= 'A' && ch <= 'Z') {
        return static_cast<char>(ch - 'A' + 'a');
    }
    return ch;
}

[[nodiscard]] inline bool ascii_iequals(std::string_view lhs, std::string_view rhs) noexcept {
    if (lhs.size() != rhs.size()) {
        return false;
    }
    for (std::size_t i = 0; i < lhs.size(); ++i) {
        if (ascii_tolower(lhs[i]) != ascii_tolower(rhs[i])) {
            return false;
        }
    }
    return true;
}

[[nodiscard]] constexpr bool is_ows(char ch) noexcept {
    return ch == ' ' || ch == '\t';
}

[[nodiscard]] inline std::string_view trim_ows(std::string_view sv) noexcept {
    while (!sv.empty() && is_ows(sv.front())) {
        sv.remove_prefix(1);
    }
    while (!sv.empty() && is_ows(sv.back())) {
        sv.remove_suffix(1);
    }
    return sv;
}

[[nodiscard]] constexpr bool is_tchar(unsigned char ch) noexcept {
    if ((ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') || (ch >= '0' && ch <= '9')) {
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

[[nodiscard]] inline bool is_http_token(std::string_view sv) noexcept {
    if (sv.empty()) {
        return false;
    }
    for (const char ch : sv) {
        if (!is_tchar(static_cast<unsigned char>(ch))) {
            return false;
        }
    }
    return true;
}

[[nodiscard]] inline std::optional<int> parse_qvalue(std::string_view sv) noexcept {
    if (sv.empty() || sv.size() > 5) {
        return std::nullopt;
    }
    if (sv[0] == '0') {
        if (sv.size() == 1) {
            return 0;
        }
        if (sv[1] != '.') {
            return std::nullopt;
        }
        int value = 0;
        int scale = 100;
        for (std::size_t i = 2; i < sv.size(); ++i) {
            if (sv[i] < '0' || sv[i] > '9') {
                return std::nullopt;
            }
            value += (sv[i] - '0') * scale;
            scale /= 10;
        }
        return value;
    }
    if (sv[0] == '1') {
        if (sv.size() == 1) {
            return 1000;
        }
        if (sv[1] != '.') {
            return std::nullopt;
        }
        for (std::size_t i = 2; i < sv.size(); ++i) {
            if (sv[i] != '0') {
                return std::nullopt;
            }
        }
        return 1000;
    }
    return std::nullopt;
}

[[nodiscard]] inline std::vector<std::string> collect_header_values(const Headers& headers,
                                                                    std::string_view name) {
    std::vector<std::string> values;
    for(auto value:headers.all(name)) values.emplace_back(value);
    return values;
}
[[nodiscard]] inline bool has_header(const Headers& headers,std::string_view name) {
    return headers.first(name).has_value();
}
inline void set_header(Headers& headers,std::string name,std::string value) {
    if(!headers.set(name,value)) throw std::runtime_error("compression response header limit");
}
inline void ensure_vary_accept_encoding(Headers& headers) {
    const std::vector<std::string> existing = collect_header_values(headers, "Vary");
    std::vector<std::string> tokens;
    bool has_wildcard = false;
    bool has_accept_encoding = false;

    for (const std::string& header_val : existing) {
        std::string_view rest{header_val};
        while (!rest.empty()) {
            const std::size_t comma = rest.find(',');
            const std::string_view token = trim_ows(rest.substr(0, comma));
            if (comma == std::string_view::npos) {
                rest = {};
            } else {
                rest = rest.substr(comma + 1);
            }
            if (token.empty()) {
                continue;
            }
            if (token == "*") {
                has_wildcard = true;
            } else if (ascii_iequals(token, "Accept-Encoding")) {
                has_accept_encoding = true;
            }
            tokens.emplace_back(token);
        }
    }

    if (has_wildcard || has_accept_encoding) {
        return;
    }

    std::string combined;
    for (const std::string& token : tokens) {
        if (!combined.empty()) {
            combined += ", ";
        }
        combined += token;
    }
    if (!combined.empty()) {
        combined += ", ";
    }
    combined += "Accept-Encoding";
    set_header(headers, "Vary", std::move(combined));
}

template <typename R>
[[nodiscard]] inline bool result_has_value(const R& result) noexcept {
    if constexpr (requires { result.has_value(); }) {
        return result.has_value();
    } else if constexpr (requires { static_cast<bool>(result); }) {
        return static_cast<bool>(result);
    } else {
        return result.ok();
    }
}

template <typename R>
[[nodiscard]] inline auto result_take_value(R&& result) {
    if constexpr (requires { *std::forward<R>(result); }) {
        return *std::forward<R>(result);
    } else {
        return std::forward<R>(result).value();
    }
}

template <typename R>
[[nodiscard]] inline auto result_get_error(const R& result) {
    if constexpr (requires { result.error(); }) {
        return result.error();
    } else {
        return result.err();
    }
}

[[nodiscard]] inline bool is_no_body_status(unsigned status) noexcept {
    return (status >= 100u && status < 200u) || status == 204u || status == 205u || status == 304u;
}

[[nodiscard]] inline Response make_fixed_error_response(std::string_view version,
                                                    unsigned status,
                                                    std::string_view reason,
                                                    std::string_view body_text) {
    Response resp;
    resp.status = status;
    resp.reason = std::string{reason};
    resp.version = version.empty() ? std::string{"HTTP/1.1"} : std::string{version};
    resp.body.reserve(body_text.size());
    for (const char ch : body_text) {
        resp.body.push_back(static_cast<std::byte>(static_cast<unsigned char>(ch)));
    }
    set_header(resp.headers, "Content-Type", "text/plain; charset=utf-8");
    set_header(resp.headers, "Content-Length", std::to_string(resp.body.size()));
    set_header(resp.headers, "Vary", "Accept-Encoding");
    return resp;
}

[[nodiscard]] inline Response make_failure_response(std::string_view version,
                                                const CompressionFilterOptions& options) {
    const unsigned status =
        (options.failure_status >= 500u && options.failure_status <= 599u) ? options.failure_status : 500u;
    const std::string_view reason =
        options.failure_reason.empty() ? std::string_view{"Internal Server Error"} : std::string_view{options.failure_reason};
    return make_fixed_error_response(version, status, reason, options.failure_body);
}

inline void update_min_q(std::optional<int>& target, int q) noexcept {
    if (target.has_value()) {
        target = std::min(*target, q);
    } else {
        target = q;
    }
}

} // namespace

[[nodiscard]] inline AcceptEncodingDecision negotiate_accept_encoding(const Headers& request_headers,
                                                                    bool allow_wildcard = true) {
    AcceptEncodingDecision decision;
    const std::vector<std::string> raw_headers = collect_header_values(request_headers, "Accept-Encoding");
    if (raw_headers.empty()) {
        return decision;
    }

    decision.accept_encoding_present = true;
    std::optional<int> gzip_q;
    std::optional<int> identity_q;
    std::optional<int> wildcard_q;

    for (const std::string& header_val : raw_headers) {
        std::string_view rest{header_val};
        while (!rest.empty()) {
            const std::size_t comma = rest.find(',');
            const std::string_view member = trim_ows(rest.substr(0, comma));
            if (comma == std::string_view::npos) {
                rest = {};
            } else {
                rest = rest.substr(comma + 1);
            }
            if (member.empty()) {
                continue;
            }

            const std::size_t semi = member.find(';');
            const std::string_view coding = trim_ows(member.substr(0, semi));
            if (!is_http_token(coding)) {
                continue;
            }

            int q = 1000;
            bool valid_params = true;
            if (semi != std::string_view::npos) {
                std::string_view params = member.substr(semi + 1);
                bool seen_q = false;
                while (!params.empty()) {
                    const std::size_t next_semi = params.find(';');
                    const std::string_view param = trim_ows(params.substr(0, next_semi));
                    if (next_semi == std::string_view::npos) {
                        params = {};
                    } else {
                        params = params.substr(next_semi + 1);
                    }
                    if (param.empty()) {
                        valid_params = false;
                        break;
                    }
                    const std::size_t eq = param.find('=');
                    if (eq == std::string_view::npos) {
                        valid_params = false;
                        break;
                    }
                    const std::string_view pname = param.substr(0, eq);
                    const std::string_view pval = param.substr(eq + 1);
                    if ((pname == "q" || pname == "Q") && !seen_q) {
                        const std::optional<int> parsed = parse_qvalue(pval);
                        if (!parsed.has_value()) {
                            valid_params = false;
                            break;
                        }
                        q = *parsed;
                        seen_q = true;
                    } else {
                        valid_params = false;
                        break;
                    }
                }
            }

            if (!valid_params) {
                q = 0;
            }

            if (ascii_iequals(coding, "gzip")) {
                update_min_q(gzip_q, q);
            } else if (ascii_iequals(coding, "identity")) {
                update_min_q(identity_q, q);
            } else if (coding == "*") {
                update_min_q(wildcard_q, q);
            }
        }
    }

    int effective_gzip = 0;
    if (gzip_q.has_value()) {
        effective_gzip = *gzip_q;
    } else if (allow_wildcard && wildcard_q.has_value()) {
        effective_gzip = *wildcard_q;
    }

    int effective_identity = 1000;
    if (identity_q.has_value()) {
        effective_identity = *identity_q;
    } else if (wildcard_q.has_value()) {
        effective_identity = *wildcard_q;
    }

    const int explicit_identity_q =
        identity_q.has_value() ? *identity_q : (wildcard_q.has_value() ? *wildcard_q : 0);

    decision.gzip_q_thousandths = effective_gzip;
    decision.identity_q_thousandths = effective_identity;
    decision.identity_allowed = effective_identity > 0;
    decision.use_gzip = effective_gzip > 0 && effective_gzip >= explicit_identity_q;
    return decision;
}

[[nodiscard]] inline CompressionFilterOutcome apply_compression_filter_detailed(
    const Request& request,
    Response response,
    const CompressionFilterOptions& options = {}) {
    if (!options.enabled) {
        return CompressionFilterOutcome{std::move(response), false, std::nullopt};
    }

    if (has_header(response.headers, "Content-Encoding")) {
        return CompressionFilterOutcome{std::move(response), false, std::nullopt};
    }

    const bool informational = response.status >= 100u && response.status < 200u;
    if (informational || response.status == 204u || response.status == 205u) {
        return CompressionFilterOutcome{std::move(response), false, std::nullopt};
    }

    ensure_vary_accept_encoding(response.headers);

    if (request.method == "HEAD" || is_no_body_status(response.status)) {
        return CompressionFilterOutcome{std::move(response), false, std::nullopt};
    }

    const AcceptEncodingDecision decision =
        negotiate_accept_encoding(request.headers, options.allow_wildcard);

    if (!decision.use_gzip) {
        if (options.reject_unacceptable_identity && !decision.identity_allowed) {
            CompressionFailure failure{CompressionFailureKind::client_rejected_identity, std::nullopt};
            if (options.on_failure) {
                options.on_failure(failure);
            }
            return CompressionFilterOutcome{
                make_fixed_error_response(response.version, 406u, "Not Acceptable", "not acceptable\n"),
                false,
                failure,
            };
        }
        return CompressionFilterOutcome{std::move(response), false, std::nullopt};
    }

    if (response.body.size() < options.min_body_bytes) {
        if (options.reject_unacceptable_identity && !decision.identity_allowed) {
            CompressionFailure failure{CompressionFailureKind::client_rejected_identity, std::nullopt};
            if (options.on_failure) {
                options.on_failure(failure);
            }
            return CompressionFilterOutcome{
                make_fixed_error_response(response.version, 406u, "Not Acceptable", "not acceptable\n"),
                false,
                failure,
            };
        }
        return CompressionFilterOutcome{std::move(response), false, std::nullopt};
    }

    std::optional<CompressionFailure> failure;
    std::vector<std::byte> encoded_body;
    bool encoded_ok = false;

    if (response.body.size() > options.codec.max_input) {
        failure = CompressionFailure{
            CompressionFailureKind::body_limit_exceeded,
            CompressionErrorCode::input_limit,
        };
    } else {
        try {
            auto encoded = gzip_encode(Bytes{response.body.data(), response.body.size()}, options.codec);
            if (result_has_value(encoded)) {
                encoded_body = result_take_value(std::move(encoded));
                encoded_ok = true;
            } else {
                const CompressionError err = result_get_error(encoded);
                const CompressionFailureKind kind =
                    (err.code == CompressionErrorCode::input_limit ||
                     err.code == CompressionErrorCode::output_limit)
                        ? CompressionFailureKind::body_limit_exceeded
                        : CompressionFailureKind::codec_error;
                failure = CompressionFailure{kind, err.code};
            }
        } catch (const std::bad_alloc&) {
            throw;
        } catch (...) {
            failure = CompressionFailure{CompressionFailureKind::codec_error, std::nullopt};
        }
    }

    if (!encoded_ok) {
        const bool can_fallback =
            options.failure_policy == CodecFailurePolicy::identity_fallback && decision.identity_allowed;
        if (options.failure_policy == CodecFailurePolicy::identity_fallback && !decision.identity_allowed) {
            failure->kind = CompressionFailureKind::client_rejected_identity;
        }
        if (options.on_failure && failure.has_value()) {
            options.on_failure(*failure);
        }
        if (can_fallback) {
            return CompressionFilterOutcome{std::move(response), false, failure};
        }
        return CompressionFilterOutcome{
            make_failure_response(response.version, options),
            false,
            failure,
        };
    }

    if (options.only_if_smaller && encoded_body.size() >= response.body.size() && decision.identity_allowed) {
        return CompressionFilterOutcome{std::move(response), false, std::nullopt};
    }

    response.body = std::move(encoded_body);
    set_header(response.headers, "Content-Encoding", "gzip");
    set_header(response.headers, "Content-Length", std::to_string(response.body.size()));
    return CompressionFilterOutcome{std::move(response), true, std::nullopt};
}

[[nodiscard]] inline Response apply_compression_filter(const Request& request,
                                                       Response response,
                                                       const CompressionFilterOptions& options = {}) {
    return apply_compression_filter_detailed(request, std::move(response), options).response;
}

[[nodiscard]] inline Handler compression_filter(Handler next, CompressionFilterOptions options = {}) {
    return [next = std::move(next), options = std::move(options)](const Request& request) -> Response {
        if (!next) {
            return make_failure_response(request.version, options);
        }
        Response response = next(request);
        return apply_compression_filter(request, std::move(response), options);
    };
}

} // namespace cx::http
