// SPDX-License-Identifier: Apache-2.0

#include <cx/http/tls_stream.hpp>

#include <curl/curl.h>

#include <algorithm>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <expected>
#include <filesystem>
#include <functional>
#include <limits>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

namespace cx::http {
namespace {

struct CurlGlobalGuard {
    CURLcode init_code = CURLE_FAILED_INIT;

    CurlGlobalGuard() noexcept : init_code(curl_global_init(CURL_GLOBAL_DEFAULT)) {}

    ~CurlGlobalGuard() {
        if (init_code == CURLE_OK) {
            curl_global_cleanup();
        }
    }

    CurlGlobalGuard(const CurlGlobalGuard&) = delete;
    CurlGlobalGuard& operator=(const CurlGlobalGuard&) = delete;
};

[[nodiscard]] CURLcode ensure_curl_global_init() noexcept {
    static const CurlGlobalGuard guard;
    return guard.init_code;
}

struct CurlEasyDeleter {
    void operator()(CURL* handle) const noexcept {
        if (handle != nullptr) {
            curl_easy_cleanup(handle);
        }
    }
};

using CurlEasyPtr = std::unique_ptr<CURL, CurlEasyDeleter>;

struct CurlSlistDeleter {
    void operator()(curl_slist* list) const noexcept {
        if (list != nullptr) {
            curl_slist_free_all(list);
        }
    }
};

using CurlSlistPtr = std::unique_ptr<curl_slist, CurlSlistDeleter>;

[[nodiscard]] bool append_slist(CurlSlistPtr& list, const std::string& line) noexcept {
    curl_slist* next = curl_slist_append(list.get(), line.c_str());
    if (next == nullptr) {
        return false;
    }
    list.release();
    list.reset(next);
    return true;
}

[[nodiscard]] char ascii_tolower(char ch) noexcept {
    if (ch >= 'A' && ch <= 'Z') {
        return static_cast<char>(ch - 'A' + 'a');
    }
    return ch;
}

[[nodiscard]] bool ascii_iequals(std::string_view a, std::string_view b) noexcept {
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

[[nodiscard]] bool is_ascii_digit(char ch) noexcept {
    return ch >= '0' && ch <= '9';
}

[[nodiscard]] bool is_ascii_alpha(char ch) noexcept {
    return (ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z');
}

[[nodiscard]] bool is_valid_tchar(char ch) noexcept {
    if (is_ascii_alpha(ch) || is_ascii_digit(ch)) {
        return true;
    }
    switch (ch) {
        case '!': case '#': case '$': case '%': case '&': case '\'':
        case '*': case '+': case '-': case '.': case '^': case '_':
        case '`': case '|': case '~':
            return true;
        default:
            return false;
    }
}

[[nodiscard]] bool is_valid_token(std::string_view token) noexcept {
    if (token.empty()) {
        return false;
    }
    for (char ch : token) {
        if (!is_valid_tchar(ch)) {
            return false;
        }
    }
    return true;
}

[[nodiscard]] bool has_control_chars(std::string_view text, bool allow_tab) noexcept {
    for (char ch : text) {
        const auto byte = static_cast<unsigned char>(ch);
        if (byte == 0x7Fu) {
            return true;
        }
        if (byte < 0x20u) {
            if (allow_tab && ch == '\t') {
                continue;
            }
            return true;
        }
    }
    return false;
}

[[nodiscard]] std::string_view trim_ows(std::string_view text) noexcept {
    while (!text.empty() && (text.front() == ' ' || text.front() == '\t')) {
        text.remove_prefix(1);
    }
    while (!text.empty() && (text.back() == ' ' || text.back() == '\t')) {
        text.remove_suffix(1);
    }
    return text;
}

[[nodiscard]] bool is_valid_port(std::string_view port_str) noexcept {
    if (port_str.empty() || port_str.size() > 5) {
        return false;
    }
    unsigned long value = 0;
    for (char ch : port_str) {
        if (!is_ascii_digit(ch)) {
            return false;
        }
        value = value * 10u + static_cast<unsigned long>(ch - '0');
    }
    return value >= 1u && value <= 65535u;
}

[[nodiscard]] Result<std::string, StreamError> validate_https_url(std::string_view url) {
    if (url.empty()) {
        return std::unexpected(StreamError{
            StreamErrorCode::invalid_url, "validate_url", "URL must not be empty", 0, {}});
    }
    if (has_control_chars(url, false)) {
        return std::unexpected(StreamError{
            StreamErrorCode::invalid_url, "validate_url", "URL contains control characters", 0, {}});
    }
    for (char ch : url) {
        if (ch == ' ' || ch == '\t') {
            return std::unexpected(StreamError{
                StreamErrorCode::invalid_url, "validate_url", "URL contains whitespace", 0, {}});
        }
    }

    constexpr std::string_view https_prefix = "https://";
    if (url.size() <= https_prefix.size() ||
        !ascii_iequals(url.substr(0, 5), "https") ||
        url.substr(5, 3) != "://") {
        return std::unexpected(StreamError{
            StreamErrorCode::invalid_url, "validate_url", "only https:// URLs are permitted", 0, {}});
    }

    const std::string_view rest = url.substr(https_prefix.size());
    const std::size_t path_pos = rest.find_first_of("/?#");
    const std::string_view authority = (path_pos == std::string_view::npos) ? rest : rest.substr(0, path_pos);

    if (authority.empty()) {
        return std::unexpected(StreamError{
            StreamErrorCode::invalid_url, "validate_url", "URL authority is missing", 0, {}});
    }
    if (authority.find('@') != std::string_view::npos) {
        return std::unexpected(StreamError{
            StreamErrorCode::invalid_url, "validate_url", "embedded userinfo in URL is not permitted", 0, {}});
    }

    if (authority.front() == '[') {
        const std::size_t close_pos = authority.find(']');
        if (close_pos == std::string_view::npos || close_pos <= 1) {
            return std::unexpected(StreamError{
                StreamErrorCode::invalid_url, "validate_url", "invalid bracketed host in URL", 0, {}});
        }
        const std::string_view tail = authority.substr(close_pos + 1);
        if (!tail.empty()) {
            if (tail.front() != ':' || !is_valid_port(tail.substr(1))) {
                return std::unexpected(StreamError{
                    StreamErrorCode::invalid_url, "validate_url", "invalid port in URL", 0, {}});
            }
        }
    } else {
        const std::size_t colon_pos = authority.find(':');
        if (colon_pos != std::string_view::npos) {
            const std::string_view host = authority.substr(0, colon_pos);
            const std::string_view port = authority.substr(colon_pos + 1);
            if (host.empty() || !is_valid_port(port)) {
                return std::unexpected(StreamError{
                    StreamErrorCode::invalid_url, "validate_url", "invalid host or port in URL", 0, {}});
            }
        }
    }

    std::string normalized(https_prefix);
    normalized.append(rest);
    return normalized;
}

[[nodiscard]] std::string path_to_utf8(const std::filesystem::path& path) {
    const std::u8string u8 = path.u8string();
    return std::string(reinterpret_cast<const char*>(u8.data()), u8.size());
}

[[nodiscard]] StreamError map_header_error(HeaderError err) {
    switch (err) {
        case HeaderError::too_many_fields:
            return StreamError{StreamErrorCode::header_limit, "header", "response header count exceeds limit", 0, {}};
        case HeaderError::too_many_bytes:
            return StreamError{StreamErrorCode::header_limit, "header", "response header bytes exceed limit", 0, {}};
        case HeaderError::invalid_name:
            return StreamError{StreamErrorCode::invalid_response, "header", "invalid response header name", 0, {}};
        case HeaderError::invalid_value:
            return StreamError{StreamErrorCode::invalid_response, "header", "invalid response header value", 0, {}};
    }
    return StreamError{StreamErrorCode::invalid_response, "header", "response header error", 0, {}};
}

[[nodiscard]] StreamError map_curl_error(CURLcode rc, bool follow_redirects) {
    const char* raw_msg = curl_easy_strerror(rc);
    std::string msg = (raw_msg != nullptr) ? std::string(raw_msg) : std::string("libcurl transfer failed");
    const int native = static_cast<int>(rc);

    switch (rc) {
        case CURLE_OPERATION_TIMEDOUT:
            return StreamError{StreamErrorCode::timeout, "perform", std::move(msg), native, {}};
        case CURLE_COULDNT_RESOLVE_PROXY:
        case CURLE_COULDNT_RESOLVE_HOST:
        case CURLE_COULDNT_CONNECT:
            return StreamError{StreamErrorCode::connect, "perform", std::move(msg), native, {}};
        case CURLE_URL_MALFORMAT:
            return StreamError{StreamErrorCode::invalid_url, "perform", std::move(msg), native, {}};
        case CURLE_TOO_MANY_REDIRECTS:
            return StreamError{StreamErrorCode::too_many_redirects, "perform", std::move(msg), native, {}};
        case CURLE_UNSUPPORTED_PROTOCOL:
            return StreamError{
                follow_redirects ? StreamErrorCode::redirect_blocked : StreamErrorCode::unsupported,
                "perform",
                std::move(msg),
                native,
                {}};
        case CURLE_PEER_FAILED_VERIFICATION:
        case CURLE_SSL_CONNECT_ERROR:
        case CURLE_SSL_CERTPROBLEM:
        case CURLE_SSL_CIPHER:
        case CURLE_SSL_CACERT_BADFILE:
        case CURLE_SSL_PINNEDPUBKEYNOTMATCH:
        case CURLE_SSL_ISSUER_ERROR:
        case CURLE_SSL_INVALIDCERTSTATUS:
            return StreamError{StreamErrorCode::tls_verify, "tls", std::move(msg), native, {}};
        default:
            return StreamError{StreamErrorCode::transfer, "perform", std::move(msg), native, {}};
    }
}

struct StreamState {
    const TlsStreamOptions& options;
    StreamWriteCallback& on_chunk;
    StreamHeadCallback& on_head;

    StreamResponseHead head;
    bool in_header_block = false;
    bool current_head_complete = false;
    bool has_head = false;
    bool head_dispatched = false;

    std::size_t max_total_header_bytes = 0;
    std::size_t total_header_bytes = 0;
    std::uint64_t body_bytes = 0;
    std::uint64_t body_chunks = 0;

    std::optional<StreamError> error;
    std::exception_ptr exception;

    StreamState(const TlsStreamOptions& opts,
                StreamWriteCallback& write_cb,
                StreamHeadCallback& head_cb,
                std::size_t max_total_hdr_bytes)
        : options(opts),
          on_chunk(write_cb),
          on_head(head_cb),
          head{0, {}, {}, Headers(opts.response_headers)},
          max_total_header_bytes(max_total_hdr_bytes) {}

    [[nodiscard]] bool aborted() const noexcept {
        return error.has_value() || exception != nullptr;
    }

    void set_error(StreamError err) {
        if (!aborted()) {
            error = std::move(err);
        }
    }

    void set_exception(std::exception_ptr ex) noexcept {
        if (!aborted()) {
            exception = std::move(ex);
        }
    }
};

[[nodiscard]] bool parse_status_line(std::string_view line,
                                     HeaderOptions header_opts,
                                     StreamResponseHead& out_head,
                                     StreamError& out_error) {
    constexpr std::string_view http_prefix = "HTTP/";
    if (!line.starts_with(http_prefix)) {
        out_error = StreamError{StreamErrorCode::invalid_response, "header", "malformed HTTP status line", 0, {}};
        return false;
    }

    const std::size_t sp1 = line.find(' ');
    if (sp1 == std::string_view::npos || sp1 <= http_prefix.size()) {
        out_error = StreamError{StreamErrorCode::invalid_response, "header", "malformed HTTP status line version", 0, {}};
        return false;
    }

    const std::string_view version = line.substr(0, sp1);
    if (has_control_chars(version, false)) {
        out_error = StreamError{StreamErrorCode::invalid_response, "header", "invalid HTTP version in status line", 0, {}};
        return false;
    }

    std::string_view rest = line.substr(sp1 + 1);
    if (rest.size() < 3 || !is_ascii_digit(rest[0]) || !is_ascii_digit(rest[1]) || !is_ascii_digit(rest[2])) {
        out_error = StreamError{StreamErrorCode::invalid_response, "header", "invalid HTTP status code", 0, {}};
        return false;
    }

    const unsigned status = static_cast<unsigned>((rest[0] - '0') * 100 +
                                                  (rest[1] - '0') * 10 +
                                                  (rest[2] - '0'));
    if (status < 100u || status > 599u) {
        out_error = StreamError{StreamErrorCode::invalid_response, "header", "HTTP status code out of range", 0, {}};
        return false;
    }

    rest.remove_prefix(3);
    std::string_view reason;
    if (!rest.empty()) {
        if (rest.front() != ' ') {
            out_error = StreamError{StreamErrorCode::invalid_response, "header", "malformed HTTP status code separator", 0, {}};
            return false;
        }
        reason = rest.substr(1);
        if (has_control_chars(reason, true)) {
            out_error = StreamError{StreamErrorCode::invalid_response, "header", "invalid HTTP reason phrase", 0, {}};
            return false;
        }
    }

    out_head = StreamResponseHead{
        status,
        std::string(reason),
        std::string(version),
        Headers(header_opts),
    };
    return true;
}

[[nodiscard]] bool handle_header_line(StreamState& state, std::string_view raw_line) {
    if (state.aborted()) {
        return false;
    }

    if (raw_line.size() > state.max_total_header_bytes ||
        state.total_header_bytes > state.max_total_header_bytes - raw_line.size()) {
        state.set_error(StreamError{
            StreamErrorCode::header_limit, "header", "total response header bytes exceed budget", 0, {}});
        return false;
    }
    state.total_header_bytes += raw_line.size();

    std::string_view line = raw_line;
    if (!line.empty() && line.back() == '\n') {
        line.remove_suffix(1);
    }
    if (!line.empty() && line.back() == '\r') {
        line.remove_suffix(1);
    }

    if (!state.in_header_block) {
        if (state.current_head_complete && !line.starts_with("HTTP/")) {
            if (line.empty()) {
                return true;
            }
            if (raw_line.size() > state.options.max_header_line_bytes) {
                state.set_error(StreamError{
                    StreamErrorCode::header_limit, "header", "response trailer line exceeds limit", 0, {}});
                return false;
            }
            const std::size_t colon = line.find(':');
            if (colon == std::string_view::npos || !is_valid_token(line.substr(0, colon))) {
                state.set_error(StreamError{
                    StreamErrorCode::invalid_response, "header", "malformed response trailer line", 0, {}});
                return false;
            }
            if (has_control_chars(line.substr(colon + 1), true)) {
                state.set_error(StreamError{
                    StreamErrorCode::invalid_response, "header", "invalid response trailer value", 0, {}});
                return false;
            }
            return true;
        }

        if (raw_line.size() > state.options.max_status_line_bytes) {
            state.set_error(StreamError{
                StreamErrorCode::header_limit, "header", "response status line exceeds limit", 0, {}});
            return false;
        }
        StreamError parse_err;
        if (!parse_status_line(line, state.options.response_headers, state.head, parse_err)) {
            state.set_error(std::move(parse_err));
            return false;
        }
        state.in_header_block = true;
        state.current_head_complete = false;
        state.has_head = false;
        return true;
    }

    if (line.empty()) {
        state.in_header_block = false;
        if (state.head.status >= 100u && state.head.status < 200u) {
            state.current_head_complete = false;
            state.has_head = false;
        } else {
            state.current_head_complete = true;
            state.has_head = true;
        }
        return true;
    }

    if (raw_line.size() > state.options.max_header_line_bytes) {
        state.set_error(StreamError{
            StreamErrorCode::header_limit, "header", "response header line exceeds limit", 0, {}});
        return false;
    }

    const std::size_t colon = line.find(':');
    if (colon == std::string_view::npos || colon == 0) {
        state.set_error(StreamError{
            StreamErrorCode::invalid_response, "header", "malformed response header line", 0, {}});
        return false;
    }

    const std::string_view name = line.substr(0, colon);
    const std::string_view value = trim_ows(line.substr(colon + 1));
    const Result<void, HeaderError> appended = state.head.headers.append(name, value);
    if (!appended) {
        state.set_error(map_header_error(appended.error()));
        return false;
    }
    return true;
}

[[nodiscard]] bool dispatch_head_if_needed(StreamState& state) {
    if (!state.has_head) {
        state.set_error(StreamError{
            StreamErrorCode::invalid_response, "head", "missing HTTP response status line", 0, {}});
        return false;
    }
    if (state.on_head && !state.head_dispatched) {
        Result<void, StreamError> head_res = state.on_head(state.head);
        state.head_dispatched = true;
        if (!head_res) {
            state.set_error(std::move(head_res.error()));
            return false;
        }
    }
    return true;
}

[[nodiscard]] bool handle_write_chunk(StreamState& state, const char* ptr, std::size_t total) {
    if (state.aborted()) {
        return false;
    }
    if (total == 0) {
        return true;
    }
    if (total > state.options.max_write_bytes) {
        state.set_error(StreamError{
            StreamErrorCode::body_limit, "write", "response chunk exceeds max_write_bytes", 0, {}});
        return false;
    }

    const std::uint64_t chunk_u64 = static_cast<std::uint64_t>(total);
    const std::uint64_t max_body_u64 = static_cast<std::uint64_t>(state.options.max_response_bytes);
    if (chunk_u64 > max_body_u64 || state.body_bytes > max_body_u64 - chunk_u64) {
        state.set_error(StreamError{
            StreamErrorCode::body_limit, "write", "response body exceeds max_response_bytes", 0, {}});
        return false;
    }

    if (!dispatch_head_if_needed(state)) {
        return false;
    }

    const std::span<const std::byte> chunk(reinterpret_cast<const std::byte*>(ptr), total);
    Result<void, StreamError> sink_res = state.on_chunk(chunk);
    if (!sink_res) {
        state.set_error(std::move(sink_res.error()));
        return false;
    }

    state.body_bytes += chunk_u64;
    state.body_chunks += 1;
    return true;
}

static std::size_t curl_header_callback(char* buffer,
                                        std::size_t size,
                                        std::size_t nitems,
                                        void* userdata) noexcept {
    auto* state = static_cast<StreamState*>(userdata);
    if (state == nullptr) {
        return 0;
    }
    if (size != 0 && nitems > std::numeric_limits<std::size_t>::max() / size) {
        state->set_error(StreamError{
            StreamErrorCode::header_limit, "header", "header callback size overflow", 0, {}});
        return 0;
    }
    const std::size_t total = size * nitems;
    if (total == 0) {
        return state->aborted() ? 1 : 0;
    }
    if (buffer == nullptr) {
        state->set_error(StreamError{
            StreamErrorCode::invalid_response, "header", "null header buffer from libcurl", 0, {}});
        return 0;
    }

    try {
        if (!handle_header_line(*state, std::string_view(buffer, total))) {
            return 0;
        }
        return total;
    } catch (...) {
        state->set_exception(std::current_exception());
        return 0;
    }
}

static std::size_t curl_write_callback(char* ptr,
                                       std::size_t size,
                                       std::size_t nmemb,
                                       void* userdata) noexcept {
    auto* state = static_cast<StreamState*>(userdata);
    if (state == nullptr) {
        return 0;
    }
    if (size != 0 && nmemb > std::numeric_limits<std::size_t>::max() / size) {
        state->set_error(StreamError{
            StreamErrorCode::body_limit, "write", "write callback size overflow", 0, {}});
        return 0;
    }
    const std::size_t total = size * nmemb;
    if (total == 0) {
        return state->aborted() ? 1 : 0;
    }
    if (ptr == nullptr) {
        state->set_error(StreamError{
            StreamErrorCode::transfer, "write", "null body buffer from libcurl", 0, {}});
        return 0;
    }

    try {
        if (!handle_write_chunk(*state, ptr, total)) {
            return 0;
        }
        return total;
    } catch (...) {
        state->set_exception(std::current_exception());
        return 0;
    }
}

[[nodiscard]] std::optional<StreamError> validate_options_and_request(const Request& request,
                                                                      const TlsStreamOptions& options,
                                                                      const StreamWriteCallback& on_chunk) {
    if (!on_chunk) {
        return StreamError{StreamErrorCode::invalid_request, "validate", "stream write callback is required", 0, {}};
    }
    if (!is_valid_token(request.method) || ascii_iequals(request.method, "CONNECT")) {
        return StreamError{StreamErrorCode::invalid_request, "validate", "invalid HTTP request method", 0, {}};
    }
    if (request.body.size() > options.max_request_bytes) {
        return StreamError{StreamErrorCode::invalid_request, "validate", "request body exceeds max_request_bytes", 0, {}};
    }
    if (request.body.size() > static_cast<std::size_t>(std::numeric_limits<curl_off_t>::max())) {
        return StreamError{StreamErrorCode::invalid_request, "validate", "request body exceeds curl_off_t limit", 0, {}};
    }

    for (const Header& hdr : request.headers.entries()) {
        if (!is_valid_token(hdr.name) || has_control_chars(hdr.value, true)) {
            return StreamError{StreamErrorCode::invalid_request, "validate", "invalid request header", 0, {}};
        }
    }

    if (options.tls.connect_timeout <= std::chrono::milliseconds{0} ||
        options.tls.connect_timeout > max_tls_timeout_cap) {
        return StreamError{StreamErrorCode::invalid_request, "validate", "connect_timeout out of range", 0, {}};
    }
    if (options.tls.total_timeout <= std::chrono::milliseconds{0} ||
        options.tls.total_timeout > max_tls_timeout_cap) {
        return StreamError{StreamErrorCode::invalid_request, "validate", "total_timeout out of range", 0, {}};
    }
    if (options.tls.follow_redirects && options.tls.max_redirects > max_tls_redirects_cap) {
        return StreamError{StreamErrorCode::invalid_request, "validate", "max_redirects exceeds cap", 0, {}};
    }
    if (options.tls.proxy.has_value()) {
        if (options.tls.proxy->empty() || has_control_chars(*options.tls.proxy, false)) {
            return StreamError{StreamErrorCode::invalid_request, "validate", "invalid proxy option", 0, {}};
        }
    }
    if (options.max_write_bytes == 0 ||
        options.max_status_line_bytes == 0 ||
        options.max_header_line_bytes == 0) {
        return StreamError{StreamErrorCode::invalid_request, "validate", "stream size budget must be positive", 0, {}};
    }
    return std::nullopt;
}

[[nodiscard]] std::size_t compute_total_header_budget(const TlsStreamOptions& options) noexcept {
    const std::size_t per_hop = std::max<std::size_t>(options.response_headers.max_bytes, 65536u);
    const std::size_t hops = options.tls.follow_redirects
        ? (std::min<std::size_t>(options.tls.max_redirects, max_tls_redirects_cap) + 4u)
        : 4u;
    if (per_hop > std::numeric_limits<std::size_t>::max() / hops) {
        return std::numeric_limits<std::size_t>::max();
    }
    return per_hop * hops;
}

} // namespace

bool tls_stream_supported() noexcept {
    if (ensure_curl_global_init() != CURLE_OK) {
        return false;
    }
    const curl_version_info_data* info = curl_version_info(CURLVERSION_NOW);
    return info != nullptr && (info->features & CURL_VERSION_SSL) != 0;
}

Result<StreamReport, StreamError> request_tls_stream(
    std::string_view url,
    Request request,
    StreamWriteCallback on_chunk,
    TlsStreamOptions options,
    StreamHeadCallback on_head) {
    if (const CURLcode init_rc = ensure_curl_global_init(); init_rc != CURLE_OK) {
        return std::unexpected(StreamError{
            StreamErrorCode::unsupported, "curl_global_init", "libcurl initialization failed", static_cast<int>(init_rc), {}});
    }

    const curl_version_info_data* ver_info = curl_version_info(CURLVERSION_NOW);
    if (ver_info == nullptr || (ver_info->features & CURL_VERSION_SSL) == 0) {
        return std::unexpected(StreamError{
            StreamErrorCode::unsupported, "tls_check", "libcurl SSL support is unavailable", 0, {}});
    }

    if (auto opt_err = validate_options_and_request(request, options, on_chunk)) {
        return std::unexpected(std::move(*opt_err));
    }

    Result<std::string, StreamError> validated_url = validate_https_url(url);
    if (!validated_url) {
        return std::unexpected(std::move(validated_url.error()));
    }

    std::string ca_bundle_utf8;
    if (options.tls.ca_bundle.has_value()) {
        ca_bundle_utf8 = path_to_utf8(*options.tls.ca_bundle);
        if (ca_bundle_utf8.empty() || ca_bundle_utf8.find('\0') != std::string::npos) {
            return std::unexpected(StreamError{
                StreamErrorCode::tls_config, "ca_bundle", "invalid CA bundle path", 0, {}});
        }
        std::error_code ec;
        const bool file_exists = std::filesystem::exists(*options.tls.ca_bundle, ec);
        if (ec || !file_exists) {
            return std::unexpected(StreamError{
                StreamErrorCode::tls_config, "ca_bundle", "CA bundle file does not exist", 0, {}});
        }
        const bool is_dir = std::filesystem::is_directory(*options.tls.ca_bundle, ec);
        if (ec || is_dir) {
            return std::unexpected(StreamError{
                StreamErrorCode::tls_config, "ca_bundle", "CA bundle path must not be a directory", 0, {}});
        }
    }

    CurlSlistPtr header_list;
    for (const Header& hdr : request.headers.entries()) {
        std::string line = hdr.value.empty()
            ? (hdr.name + ";")
            : (hdr.name + ": " + hdr.value);
        if (!append_slist(header_list, line)) {
            return std::unexpected(StreamError{
                StreamErrorCode::invalid_request, "headers", "failed to allocate curl header list", 0, {}});
        }
    }

    CurlEasyPtr easy(curl_easy_init());
    if (!easy) {
        return std::unexpected(StreamError{
            StreamErrorCode::unsupported, "curl_easy_init", "failed to create curl easy handle", 0, {}});
    }

#define CX_CURL_SETOPT(opt, val, err_code, op_name, err_msg)                           \
    do {                                                                               \
        const CURLcode set_rc = curl_easy_setopt(easy.get(), (opt), (val));            \
        if (set_rc != CURLE_OK) {                                                      \
            return std::unexpected(StreamError{                                        \
                (err_code), (op_name), (err_msg), static_cast<int>(set_rc), {}});      \
        }                                                                              \
    } while (false)

    CX_CURL_SETOPT(CURLOPT_NOSIGNAL, 1L, StreamErrorCode::tls_config, "setopt", "failed to set NOSIGNAL");
    CX_CURL_SETOPT(CURLOPT_URL, validated_url->c_str(), StreamErrorCode::invalid_url, "setopt", "failed to set URL");

#if defined(LIBCURL_VERSION_NUM) && LIBCURL_VERSION_NUM >= 0x075500
    CX_CURL_SETOPT(CURLOPT_PROTOCOLS_STR, "https", StreamErrorCode::tls_config, "setopt", "failed to restrict protocols to HTTPS");
    CX_CURL_SETOPT(CURLOPT_REDIR_PROTOCOLS_STR, "https", StreamErrorCode::tls_config, "setopt", "failed to restrict redirect protocols to HTTPS");
#else
    CX_CURL_SETOPT(CURLOPT_PROTOCOLS, static_cast<long>(CURLPROTO_HTTPS), StreamErrorCode::tls_config, "setopt", "failed to restrict protocols to HTTPS");
    CX_CURL_SETOPT(CURLOPT_REDIR_PROTOCOLS, static_cast<long>(CURLPROTO_HTTPS), StreamErrorCode::tls_config, "setopt", "failed to restrict redirect protocols to HTTPS");
#endif

#if defined(LIBCURL_VERSION_NUM) && LIBCURL_VERSION_NUM >= 0x074000
    CX_CURL_SETOPT(CURLOPT_HTTP09_ALLOWED, 0L, StreamErrorCode::tls_config, "setopt", "failed to disable HTTP/0.9");
#endif

    CX_CURL_SETOPT(CURLOPT_SSL_VERIFYPEER, 1L, StreamErrorCode::tls_config, "setopt", "failed to enable TLS peer verification");
    CX_CURL_SETOPT(CURLOPT_SSL_VERIFYHOST, 2L, StreamErrorCode::tls_config, "setopt", "failed to enable TLS hostname verification");
    CX_CURL_SETOPT(CURLOPT_SSLVERSION, static_cast<long>(CURL_SSLVERSION_TLSv1_2), StreamErrorCode::tls_config, "setopt", "failed to enforce minimum TLS 1.2");

    if (!ca_bundle_utf8.empty()) {
        CX_CURL_SETOPT(CURLOPT_CAINFO, ca_bundle_utf8.c_str(), StreamErrorCode::tls_config, "setopt", "failed to configure CA bundle");
        CX_CURL_SETOPT(CURLOPT_CAPATH, static_cast<const char*>(nullptr), StreamErrorCode::tls_config, "setopt", "failed to clear CAPATH");
    }

    CX_CURL_SETOPT(CURLOPT_CONNECTTIMEOUT_MS, static_cast<long>(options.tls.connect_timeout.count()), StreamErrorCode::invalid_request, "setopt", "failed to set connect timeout");
    CX_CURL_SETOPT(CURLOPT_TIMEOUT_MS, static_cast<long>(options.tls.total_timeout.count()), StreamErrorCode::invalid_request, "setopt", "failed to set total timeout");

    if (options.tls.follow_redirects) {
        CX_CURL_SETOPT(CURLOPT_FOLLOWLOCATION, 1L, StreamErrorCode::tls_config, "setopt", "failed to enable redirects");
        CX_CURL_SETOPT(CURLOPT_MAXREDIRS, static_cast<long>(options.tls.max_redirects), StreamErrorCode::tls_config, "setopt", "failed to set max redirects");
    } else {
        CX_CURL_SETOPT(CURLOPT_FOLLOWLOCATION, 0L, StreamErrorCode::tls_config, "setopt", "failed to disable redirects");
        CX_CURL_SETOPT(CURLOPT_MAXREDIRS, 0L, StreamErrorCode::tls_config, "setopt", "failed to set max redirects to zero");
    }

    if (options.tls.proxy.has_value()) {
        CX_CURL_SETOPT(CURLOPT_PROXY, options.tls.proxy->c_str(), StreamErrorCode::tls_config, "setopt", "failed to set proxy");
#if defined(LIBCURL_VERSION_NUM) && LIBCURL_VERSION_NUM >= 0x073400
        CX_CURL_SETOPT(CURLOPT_PROXY_SSL_VERIFYPEER, 1L, StreamErrorCode::tls_config, "setopt", "failed to enable proxy TLS peer verification");
        CX_CURL_SETOPT(CURLOPT_PROXY_SSL_VERIFYHOST, 2L, StreamErrorCode::tls_config, "setopt", "failed to enable proxy TLS hostname verification");
#endif
    } else if (!options.tls.allow_env_proxy) {
        CX_CURL_SETOPT(CURLOPT_PROXY, "", StreamErrorCode::tls_config, "setopt", "failed to disable proxy");
        CX_CURL_SETOPT(CURLOPT_NOPROXY, "*", StreamErrorCode::tls_config, "setopt", "failed to disable env proxy");
    }

    if (request.method == "GET" && request.body.empty()) {
        CX_CURL_SETOPT(CURLOPT_HTTPGET, 1L, StreamErrorCode::invalid_request, "setopt", "failed to configure GET");
    } else if (request.method == "HEAD" && request.body.empty()) {
        CX_CURL_SETOPT(CURLOPT_NOBODY, 1L, StreamErrorCode::invalid_request, "setopt", "failed to configure HEAD");
    } else if (request.method == "POST") {
        CX_CURL_SETOPT(CURLOPT_POST, 1L, StreamErrorCode::invalid_request, "setopt", "failed to configure POST");
        const void* body_ptr = request.body.empty() ? static_cast<const void*>("") : static_cast<const void*>(request.body.data());
        CX_CURL_SETOPT(CURLOPT_POSTFIELDS, body_ptr, StreamErrorCode::invalid_request, "setopt", "failed to set POST body");
        CX_CURL_SETOPT(CURLOPT_POSTFIELDSIZE_LARGE, static_cast<curl_off_t>(request.body.size()), StreamErrorCode::invalid_request, "setopt", "failed to set POST body size");
    } else {
        CX_CURL_SETOPT(CURLOPT_CUSTOMREQUEST, request.method.c_str(), StreamErrorCode::invalid_request, "setopt", "failed to set HTTP method");
        if (!request.body.empty()) {
            CX_CURL_SETOPT(CURLOPT_POSTFIELDS, static_cast<const void*>(request.body.data()), StreamErrorCode::invalid_request, "setopt", "failed to set request body");
            CX_CURL_SETOPT(CURLOPT_POSTFIELDSIZE_LARGE, static_cast<curl_off_t>(request.body.size()), StreamErrorCode::invalid_request, "setopt", "failed to set request body size");
        }
    }

    if (header_list) {
        CX_CURL_SETOPT(CURLOPT_HTTPHEADER, header_list.get(), StreamErrorCode::invalid_request, "setopt", "failed to set request headers");
    }

    const long desired_buffer = std::clamp<long>(
        static_cast<long>(std::min<std::size_t>(options.max_write_bytes, static_cast<std::size_t>(CURL_MAX_WRITE_SIZE))),
        1024L,
        static_cast<long>(CURL_MAX_WRITE_SIZE));
    CX_CURL_SETOPT(CURLOPT_BUFFERSIZE, desired_buffer, StreamErrorCode::invalid_request, "setopt", "failed to set stream buffer size");

    StreamState state(options, on_chunk, on_head, compute_total_header_budget(options));

    CX_CURL_SETOPT(CURLOPT_HEADERFUNCTION, &curl_header_callback, StreamErrorCode::transfer, "setopt", "failed to set header callback");
    CX_CURL_SETOPT(CURLOPT_HEADERDATA, static_cast<void*>(&state), StreamErrorCode::transfer, "setopt", "failed to set header userdata");
    CX_CURL_SETOPT(CURLOPT_WRITEFUNCTION, &curl_write_callback, StreamErrorCode::transfer, "setopt", "failed to set write callback");
    CX_CURL_SETOPT(CURLOPT_WRITEDATA, static_cast<void*>(&state), StreamErrorCode::transfer, "setopt", "failed to set write userdata");

#undef CX_CURL_SETOPT

    const CURLcode perform_rc = curl_easy_perform(easy.get());

    if (state.exception != nullptr) {
        return std::unexpected(StreamError{
            StreamErrorCode::sink_exception,
            "sink",
            "sink callback threw an exception",
            static_cast<int>(perform_rc),
            std::move(state.exception)});
    }
    if (state.error.has_value()) {
        return std::unexpected(std::move(*state.error));
    }
    if (perform_rc != CURLE_OK) {
        return std::unexpected(map_curl_error(perform_rc, options.tls.follow_redirects));
    }

#if defined(LIBCURL_VERSION_NUM) && LIBCURL_VERSION_NUM >= 0x073400
    char* effective_scheme = nullptr;
    if (curl_easy_getinfo(easy.get(), CURLINFO_SCHEME, &effective_scheme) == CURLE_OK) {
        if (effective_scheme == nullptr || !ascii_iequals(effective_scheme, "https")) {
            return std::unexpected(StreamError{
                StreamErrorCode::redirect_blocked, "verify", "non-HTTPS effective transfer scheme rejected", 0, {}});
        }
    }
#endif

    long ssl_verify_result = 0;
    if (curl_easy_getinfo(easy.get(), CURLINFO_SSL_VERIFYRESULT, &ssl_verify_result) != CURLE_OK ||
        ssl_verify_result != 0L) {
        return std::unexpected(StreamError{
            StreamErrorCode::tls_verify, "verify", "TLS peer certificate verification failed", static_cast<int>(ssl_verify_result), {}});
    }

    try {
        if (!dispatch_head_if_needed(state)) {
            if (state.error.has_value()) {
                return std::unexpected(std::move(*state.error));
            }
            return std::unexpected(StreamError{
                StreamErrorCode::invalid_response, "head", "response head dispatch failed", 0, {}});
        }
    } catch (...) {
        return std::unexpected(StreamError{
            StreamErrorCode::sink_exception, "head", "head callback threw an exception", 0, std::current_exception()});
    }

    long redirect_count = 0;
    (void)curl_easy_getinfo(easy.get(), CURLINFO_REDIRECT_COUNT, &redirect_count);
    if (redirect_count < 0) {
        redirect_count = 0;
    }

    return StreamReport{
        std::move(state.head),
        state.body_bytes,
        state.body_chunks,
        state.total_header_bytes,
        static_cast<unsigned>(redirect_count),
    };
}

} // namespace cx::http
