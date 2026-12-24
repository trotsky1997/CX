// SPDX-License-Identifier: Apache-2.0

#include <cx/http/tls.hpp>

#include <algorithm>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <expected>
#include <filesystem>
#include <limits>
#include <new>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#if defined(_WIN32) && !defined(NOMINMAX)
#define NOMINMAX
#endif
#include <curl/curl.h>

namespace cx::http {
namespace {

struct CurlGlobalGuard {
    CURLcode init_result;

    CurlGlobalGuard() noexcept : init_result(curl_global_init(CURL_GLOBAL_DEFAULT)) {}

    ~CurlGlobalGuard() {
        if (init_result == CURLE_OK) {
            curl_global_cleanup();
        }
    }

    CurlGlobalGuard(const CurlGlobalGuard&) = delete;
    CurlGlobalGuard& operator=(const CurlGlobalGuard&) = delete;
};

CURLcode ensure_curl_global() noexcept {
    static CurlGlobalGuard guard;
    return guard.init_result;
}

class EasyGuard {
public:
    EasyGuard() noexcept : handle_(curl_easy_init()) {}
    ~EasyGuard() {
        if (handle_ != nullptr) {
            curl_easy_cleanup(handle_);
        }
    }

    EasyGuard(const EasyGuard&) = delete;
    EasyGuard& operator=(const EasyGuard&) = delete;

    [[nodiscard]] CURL* get() const noexcept { return handle_; }

private:
    CURL* handle_ = nullptr;
};

class SlistGuard {
public:
    SlistGuard() noexcept = default;
    ~SlistGuard() {
        if (head_ != nullptr) {
            curl_slist_free_all(head_);
        }
    }

    SlistGuard(const SlistGuard&) = delete;
    SlistGuard& operator=(const SlistGuard&) = delete;

    void append(const char* value) {
        struct curl_slist* next = curl_slist_append(head_, value);
        if (next == nullptr) {
            throw std::bad_alloc();
        }
        head_ = next;
    }

    [[nodiscard]] struct curl_slist* get() const noexcept { return head_; }

private:
    struct curl_slist* head_ = nullptr;
};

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

bool is_valid_token(std::string_view sv) noexcept {
    if (sv.empty()) {
        return false;
    }
    for (unsigned char ch : sv) {
        if (!is_tchar(ch)) {
            return false;
        }
    }
    return true;
}

bool has_ctl_or_nul(std::string_view sv) noexcept {
    for (unsigned char ch : sv) {
        if (ch == '\0' || ch == '\r' || ch == '\n' || (ch < 0x20 && ch != '\t') || ch == 0x7f) {
            return true;
        }
    }
    return false;
}

bool equals_ascii_icase(std::string_view a, std::string_view b) noexcept {
    if (a.size() != b.size()) {
        return false;
    }
    for (std::size_t i = 0; i < a.size(); ++i) {
        auto lower = [](unsigned char ch) noexcept -> unsigned char {
            return (ch >= 'A' && ch <= 'Z') ? static_cast<unsigned char>(ch + ('a' - 'A')) : ch;
        };
        if (lower(static_cast<unsigned char>(a[i])) != lower(static_cast<unsigned char>(b[i]))) {
            return false;
        }
    }
    return true;
}

std::string_view trim_ows(std::string_view sv) noexcept {
    while (!sv.empty() && (sv.front() == ' ' || sv.front() == '\t')) {
        sv.remove_prefix(1);
    }
    while (!sv.empty() && (sv.back() == ' ' || sv.back() == '\t')) {
        sv.remove_suffix(1);
    }
    return sv;
}

std::string path_to_utf8(const std::filesystem::path& path) {
    const std::u8string u8 = path.u8string();
    return std::string(reinterpret_cast<const char*>(u8.data()), u8.size());
}

bool safe_mul_size(std::size_t a, std::size_t b, std::size_t& out) noexcept {
    if (a == 0 || b == 0) {
        out = 0;
        return true;
    }
    if (a > (std::numeric_limits<std::size_t>::max)() / b) {
        return false;
    }
    out = a * b;
    return true;
}

Result<std::string, ExchangeError> build_https_url(const Url& url, std::string_view request_target) {
    if (!url.secure() || !equals_ascii_icase(url.scheme(), "https")) {
        return std::unexpected(ExchangeError{ExchangeErrorCode::invalid_request, "request_tls.scheme", 0});
    }

    const std::string_view host = url.host();
    if (host.empty() || url.port() == 0 || has_ctl_or_nul(host)) {
        return std::unexpected(ExchangeError{ExchangeErrorCode::invalid_request, "request_tls.host", 0});
    }
    for (unsigned char ch : host) {
        if (ch == ' ' || ch == '\t' || ch == '/' || ch == '?' || ch == '#' || ch == '@') {
            return std::unexpected(ExchangeError{ExchangeErrorCode::invalid_request, "request_tls.host", 0});
        }
    }

    const std::string url_target = url.request_target();
    std::string_view effective_target = request_target;
    if (effective_target.empty() || (effective_target == "/" && !url_target.empty() && url_target != "/")) {
        effective_target = url_target.empty() ? std::string_view("/") : std::string_view(url_target);
    }

    if (effective_target.empty() || effective_target.front() != '/' || has_ctl_or_nul(effective_target)) {
        return std::unexpected(ExchangeError{ExchangeErrorCode::invalid_request, "request_tls.target", 0});
    }
    for (unsigned char ch : effective_target) {
        if (ch == ' ' || ch == '\t' || ch == '#') {
            return std::unexpected(ExchangeError{ExchangeErrorCode::invalid_request, "request_tls.target", 0});
        }
    }

    std::string full = "https://";
    const bool needs_brackets = host.find(':') != std::string_view::npos && host.front() != '[';
    if (needs_brackets) {
        full.push_back('[');
    }
    full.append(host);
    if (needs_brackets) {
        full.push_back(']');
    }
    if (url.explicit_port() || url.port() != 443) {
        full.push_back(':');
        full.append(std::to_string(url.port()));
    }
    full.append(effective_target);
    return full;
}

struct RequestBodyCursor {
    std::span<const std::byte> data;
    std::size_t offset = 0;
};

std::size_t read_body_callback(char* ptr, std::size_t size, std::size_t nmemb, void* userdata) noexcept {
    std::size_t max_copy = 0;
    if (!safe_mul_size(size, nmemb, max_copy) || max_copy == 0) {
        return 0;
    }
    auto* cursor = static_cast<RequestBodyCursor*>(userdata);
    if (cursor == nullptr || cursor->offset >= cursor->data.size()) {
        return 0;
    }
    const std::size_t remaining = cursor->data.size() - cursor->offset;
    const std::size_t to_copy = (std::min)(max_copy, remaining);
    if (to_copy > 0) {
        std::memcpy(ptr, cursor->data.data() + cursor->offset, to_copy);
        cursor->offset += to_copy;
    }
    return to_copy;
}

int seek_body_callback(void* userdata, curl_off_t offset, int origin) noexcept {
    if (origin != SEEK_SET || offset < 0) {
        return CURL_SEEKFUNC_FAIL;
    }
    auto* cursor = static_cast<RequestBodyCursor*>(userdata);
    if (cursor == nullptr) {
        return CURL_SEEKFUNC_FAIL;
    }
    const auto uoffset = static_cast<std::uint64_t>(offset);
    if (uoffset > cursor->data.size()) {
        return CURL_SEEKFUNC_FAIL;
    }
    cursor->offset = static_cast<std::size_t>(uoffset);
    return CURL_SEEKFUNC_OK;
}

struct ResponseCollector {
    Response response;
    HeaderOptions header_options;
    std::size_t max_response_bytes = 0;
    std::size_t max_status_line_bytes = 0;
    std::size_t max_total_header_bytes = 0;
    std::size_t total_header_bytes = 0;
    std::string line_buffer;
    bool saw_status_line = false;
    bool in_header_block = false;
    bool saw_final_status = false;
    std::optional<ExchangeError> error;
};

bool parse_status_line(std::string_view line, Response& out, HeaderOptions header_options) {
    if (!line.starts_with("HTTP/")) {
        return false;
    }
    const std::size_t sp1 = line.find(' ');
    if (sp1 == std::string_view::npos || sp1 <= 5) {
        return false;
    }
    const std::string_view version = line.substr(0, sp1);
    if (has_ctl_or_nul(version)) {
        return false;
    }

    const std::string_view rest = line.substr(sp1 + 1);
    if (rest.size() < 3) {
        return false;
    }
    unsigned status = 0;
    for (std::size_t i = 0; i < 3; ++i) {
        const unsigned char ch = static_cast<unsigned char>(rest[i]);
        if (ch < '0' || ch > '9') {
            return false;
        }
        status = status * 10u + static_cast<unsigned>(ch - '0');
    }
    if (status < 100 || status > 599) {
        return false;
    }

    std::string_view reason;
    if (rest.size() > 3) {
        if (rest[3] != ' ') {
            return false;
        }
        reason = rest.substr(4);
        if (has_ctl_or_nul(reason)) {
            return false;
        }
    }

    out.version.assign(version);
    out.status = status;
    out.reason.assign(reason);
    out.headers = Headers(header_options);
    return true;
}

bool process_header_line(ResponseCollector& ctx, std::string_view line) {
    if (!line.empty() && line.back() == '\r') {
        line.remove_suffix(1);
    }

    if (line.empty()) {
        ctx.in_header_block = false;
        if (ctx.saw_status_line && ctx.response.status >= 200) {
            ctx.saw_final_status = true;
        }
        return true;
    }

    if (line.starts_with("HTTP/")) {
        if (!parse_status_line(line, ctx.response, ctx.header_options)) {
            ctx.error = ExchangeError{ExchangeErrorCode::head, "request_tls.status_line", 0};
            return false;
        }
        ctx.saw_status_line = true;
        ctx.in_header_block = true;
        if (ctx.response.status < 200) {
            ctx.saw_final_status = false;
        }
        return true;
    }

    if (!ctx.saw_status_line) {
        ctx.error = ExchangeError{ExchangeErrorCode::head, "request_tls.header_order", 0};
        return false;
    }

    const std::size_t colon = line.find(':');
    if (colon == std::string_view::npos) {
        ctx.error = ExchangeError{ExchangeErrorCode::head, "request_tls.header_syntax", 0};
        return false;
    }

    const std::string_view name = line.substr(0, colon);
    const std::string_view value = trim_ows(line.substr(colon + 1));
    const auto appended = ctx.response.headers.append(name, value);
    if (!appended) {
        switch (appended.error()) {
        case HeaderError::too_many_fields:
        case HeaderError::too_many_bytes:
            ctx.error = ExchangeError{ExchangeErrorCode::limit, "request_tls.response_headers", 0};
            break;
        case HeaderError::invalid_name:
        case HeaderError::invalid_value:
            ctx.error = ExchangeError{ExchangeErrorCode::head, "request_tls.response_headers", 0};
            break;
        }
        return false;
    }
    return true;
}

std::size_t write_header_callback(char* ptr, std::size_t size, std::size_t nmemb, void* userdata) {
    std::size_t bytes = 0;
    if (!safe_mul_size(size, nmemb, bytes)) {
        return 0;
    }
    auto* ctx = static_cast<ResponseCollector*>(userdata);
    if (ctx == nullptr) {
        return 0;
    }
    if (bytes == 0) {
        return 0;
    }
    if (bytes > ctx->max_total_header_bytes - ctx->total_header_bytes) {
        ctx->error = ExchangeError{ExchangeErrorCode::limit, "request_tls.total_headers", 0};
        return 0;
    }
    ctx->total_header_bytes += bytes;

    std::string_view chunk(ptr, bytes);
    while (!chunk.empty()) {
        const std::size_t nl = chunk.find('\n');
        const std::size_t piece_len = (nl == std::string_view::npos) ? chunk.size() : nl;
        if (piece_len > ctx->max_status_line_bytes - ctx->line_buffer.size()) {
            ctx->error = ExchangeError{ExchangeErrorCode::limit, "request_tls.header_line", 0};
            return 0;
        }
        ctx->line_buffer.append(chunk.substr(0, piece_len));
        if (nl == std::string_view::npos) {
            break;
        }
        if (!process_header_line(*ctx, ctx->line_buffer)) {
            return 0;
        }
        ctx->line_buffer.clear();
        chunk.remove_prefix(nl + 1);
    }
    return bytes;
}

std::size_t write_body_callback(char* ptr, std::size_t size, std::size_t nmemb, void* userdata) {
    std::size_t bytes = 0;
    if (!safe_mul_size(size, nmemb, bytes)) {
        return 0;
    }
    if (bytes == 0) {
        return 0;
    }
    auto* ctx = static_cast<ResponseCollector*>(userdata);
    if (ctx == nullptr) {
        return 0;
    }
    if (!ctx->saw_final_status) {
        ctx->error = ExchangeError{ExchangeErrorCode::head, "request_tls.body_before_final_headers", 0};
        return 0;
    }
    if (bytes > ctx->max_response_bytes - ctx->response.body.size()) {
        ctx->error = ExchangeError{ExchangeErrorCode::limit, "request_tls.response_body", 0};
        return 0;
    }
    const auto* begin = reinterpret_cast<const std::byte*>(ptr);
    ctx->response.body.insert(ctx->response.body.end(), begin, begin + bytes);
    return bytes;
}

ExchangeError map_curl_error(CURLcode code, const char* operation, bool saw_any_header) noexcept {
    const int native = static_cast<int>(code);
    switch (code) {
    case CURLE_UNSUPPORTED_PROTOCOL:
    case CURLE_NOT_BUILT_IN:
        return {ExchangeErrorCode::unsupported_tls, operation, native};
    case CURLE_URL_MALFORMAT:
        return {ExchangeErrorCode::invalid_request, operation, native};
    case CURLE_COULDNT_RESOLVE_HOST:
    case CURLE_COULDNT_RESOLVE_PROXY:
        return {ExchangeErrorCode::resolve, operation, native};
    case CURLE_COULDNT_CONNECT:
    case CURLE_SSL_CONNECT_ERROR:
    case CURLE_SSL_CERTPROBLEM:
    case CURLE_SSL_CIPHER:
    case CURLE_PEER_FAILED_VERIFICATION:
    case CURLE_SSL_CACERT_BADFILE:
    case CURLE_SSL_ISSUER_ERROR:
        return {ExchangeErrorCode::connect, operation, native};
    case CURLE_OPERATION_TIMEDOUT:
        return {saw_any_header ? ExchangeErrorCode::read : ExchangeErrorCode::connect, operation, native};
    case CURLE_SEND_ERROR:
    case CURLE_READ_ERROR:
        return {ExchangeErrorCode::write, operation, native};
    case CURLE_RECV_ERROR:
    case CURLE_BAD_CONTENT_ENCODING:
        return {ExchangeErrorCode::read, operation, native};
    case CURLE_WEIRD_SERVER_REPLY:
        return {ExchangeErrorCode::head, operation, native};
    case CURLE_WRITE_ERROR:
        return {ExchangeErrorCode::body, operation, native};
    case CURLE_GOT_NOTHING:
    case CURLE_PARTIAL_FILE:
        return {ExchangeErrorCode::early_eof, operation, native};
    case CURLE_TOO_MANY_REDIRECTS:
    case CURLE_FILESIZE_EXCEEDED:
    case CURLE_OUT_OF_MEMORY:
        return {ExchangeErrorCode::limit, operation, native};
    default:
        return {ExchangeErrorCode::connect, operation, native};
    }
}

std::optional<std::string_view> http_version_string(long curl_http_version) noexcept {
    switch (curl_http_version) {
    case CURL_HTTP_VERSION_1_0:
        return std::string_view("HTTP/1.0");
    case CURL_HTTP_VERSION_1_1:
        return std::string_view("HTTP/1.1");
    case CURL_HTTP_VERSION_2_0:
#if LIBCURL_VERSION_NUM >= 0x072f00
    case CURL_HTTP_VERSION_2TLS:
#endif
#if LIBCURL_VERSION_NUM >= 0x073100
    case CURL_HTTP_VERSION_2_PRIOR_KNOWLEDGE:
#endif
        return std::string_view("HTTP/2");
#if LIBCURL_VERSION_NUM >= 0x074200
    case CURL_HTTP_VERSION_3:
#endif
#if LIBCURL_VERSION_NUM >= 0x075800
    case CURL_HTTP_VERSION_3ONLY:
#endif
#if LIBCURL_VERSION_NUM >= 0x074200
        return std::string_view("HTTP/3");
#endif
    default:
        return std::nullopt;
    }
}

template <typename T>
std::optional<ExchangeError> setopt_checked(CURL* easy, CURLoption opt, T value, const char* op) noexcept {
    const CURLcode rc = curl_easy_setopt(easy, opt, value);
    if (rc != CURLE_OK) {
        return map_curl_error(rc, op, false);
    }
    return std::nullopt;
}

} // namespace

bool tls_supported() noexcept {
    return ensure_curl_global() == CURLE_OK;
}

Result<Response, ExchangeError> request_tls(const Url& url,
                                            Request request,
                                            TlsClientOptions options) {
    const CURLcode global_rc = ensure_curl_global();
    if (global_rc != CURLE_OK) {
        return std::unexpected(ExchangeError{
            ExchangeErrorCode::unsupported_tls,
            "curl_global_init",
            static_cast<int>(global_rc),
        });
    }

    if (!is_valid_token(request.method)) {
        return std::unexpected(ExchangeError{ExchangeErrorCode::invalid_request, "request_tls.method", 0});
    }
    if (equals_ascii_icase(request.method, "HEAD") && !request.body.empty()) {
        return std::unexpected(ExchangeError{ExchangeErrorCode::invalid_request, "request_tls.head_body", 0});
    }
    if (request.body.size() > options.client.max_request_bytes) {
        return std::unexpected(ExchangeError{ExchangeErrorCode::limit, "request_tls.request_body", 0});
    }
    if (request.body.size() > static_cast<std::size_t>((std::numeric_limits<curl_off_t>::max)())) {
        return std::unexpected(ExchangeError{ExchangeErrorCode::limit, "request_tls.request_body", 0});
    }

    if (options.tls.connect_timeout <= std::chrono::milliseconds::zero() ||
        options.tls.connect_timeout > max_tls_timeout_cap) {
        return std::unexpected(ExchangeError{ExchangeErrorCode::invalid_request, "request_tls.connect_timeout", 0});
    }
    if (options.tls.total_timeout <= std::chrono::milliseconds::zero() ||
        options.tls.total_timeout > max_tls_timeout_cap) {
        return std::unexpected(ExchangeError{ExchangeErrorCode::invalid_request, "request_tls.total_timeout", 0});
    }
    if (options.tls.follow_redirects && options.tls.max_redirects > max_tls_redirects_cap) {
        return std::unexpected(ExchangeError{ExchangeErrorCode::limit, "request_tls.max_redirects", 0});
    }
    if (options.max_status_line_bytes == 0) {
        return std::unexpected(
            ExchangeError{ExchangeErrorCode::invalid_request, "request_tls.max_status_line_bytes", 0});
    }

    std::optional<std::string> ca_bundle_utf8;
    if (options.tls.ca_bundle.has_value()) {
        if (options.tls.ca_bundle->empty()) {
            return std::unexpected(ExchangeError{ExchangeErrorCode::invalid_request, "request_tls.ca_bundle", 0});
        }
        std::string utf8 = path_to_utf8(*options.tls.ca_bundle);
        if (utf8.empty() || has_ctl_or_nul(utf8)) {
            return std::unexpected(ExchangeError{ExchangeErrorCode::invalid_request, "request_tls.ca_bundle", 0});
        }
        ca_bundle_utf8 = std::move(utf8);
    }

    if (options.tls.proxy.has_value()) {
        if (options.tls.proxy->empty() || has_ctl_or_nul(*options.tls.proxy)) {
            return std::unexpected(ExchangeError{ExchangeErrorCode::invalid_request, "request_tls.proxy", 0});
        }
    }

    auto built_url = build_https_url(url, request.target);
    if (!built_url) {
        return std::unexpected(built_url.error());
    }

    SlistGuard header_list;
    for (const Header& h : request.headers.entries()) {
        if (!is_valid_token(h.name) || has_ctl_or_nul(h.value)) {
            return std::unexpected(ExchangeError{ExchangeErrorCode::invalid_request, "request_tls.request_headers", 0});
        }
        std::string line;
        line.reserve(h.name.size() + h.value.size() + 2);
        line.append(h.name);
        if (h.value.empty()) {
            line.push_back(';');
        } else {
            line.append(": ");
            line.append(h.value);
        }
        header_list.append(line.c_str());
    }

    EasyGuard easy;
    if (easy.get() == nullptr) {
        return std::unexpected(ExchangeError{ExchangeErrorCode::unsupported_tls, "curl_easy_init", 0});
    }

    if (auto err = setopt_checked(easy.get(), CURLOPT_NOSIGNAL, 1L, "curl_easy_setopt.nosignal")) {
        return std::unexpected(*err);
    }
    if (auto err = setopt_checked(easy.get(), CURLOPT_URL, built_url->c_str(), "curl_easy_setopt.url")) {
        return std::unexpected(*err);
    }
    if (auto err = setopt_checked(easy.get(), CURLOPT_SSL_VERIFYPEER, 1L, "curl_easy_setopt.ssl_verifypeer")) {
        return std::unexpected(*err);
    }
    if (auto err = setopt_checked(easy.get(), CURLOPT_SSL_VERIFYHOST, 2L, "curl_easy_setopt.ssl_verifyhost")) {
        return std::unexpected(*err);
    }
    if (auto err = setopt_checked(easy.get(), CURLOPT_SSLVERSION, static_cast<long>(CURL_SSLVERSION_TLSv1_2),
                                  "curl_easy_setopt.sslversion")) {
        return std::unexpected(*err);
    }

#if LIBCURL_VERSION_NUM >= 0x075500
    if (auto err = setopt_checked(easy.get(), CURLOPT_PROTOCOLS_STR, "https", "curl_easy_setopt.protocols")) {
        return std::unexpected(*err);
    }
    if (auto err =
            setopt_checked(easy.get(), CURLOPT_REDIR_PROTOCOLS_STR, "https", "curl_easy_setopt.redir_protocols")) {
        return std::unexpected(*err);
    }
#else
    if (auto err = setopt_checked(easy.get(), CURLOPT_PROTOCOLS, static_cast<long>(CURLPROTO_HTTPS),
                                  "curl_easy_setopt.protocols")) {
        return std::unexpected(*err);
    }
    if (auto err = setopt_checked(easy.get(), CURLOPT_REDIR_PROTOCOLS, static_cast<long>(CURLPROTO_HTTPS),
                                  "curl_easy_setopt.redir_protocols")) {
        return std::unexpected(*err);
    }
#endif

    if (ca_bundle_utf8.has_value()) {
        if (auto err =
                setopt_checked(easy.get(), CURLOPT_CAINFO, ca_bundle_utf8->c_str(), "curl_easy_setopt.ca_bundle")) {
            return std::unexpected(*err);
        }
    }

    const long follow_flag = options.tls.follow_redirects ? 1L : 0L;
    const long max_redirs = options.tls.follow_redirects ? static_cast<long>(options.tls.max_redirects) : 0L;
    if (auto err = setopt_checked(easy.get(), CURLOPT_FOLLOWLOCATION, follow_flag, "curl_easy_setopt.followlocation")) {
        return std::unexpected(*err);
    }
    if (auto err = setopt_checked(easy.get(), CURLOPT_MAXREDIRS, max_redirs, "curl_easy_setopt.maxredirs")) {
        return std::unexpected(*err);
    }

    if (options.tls.proxy.has_value()) {
        if (auto err =
                setopt_checked(easy.get(), CURLOPT_PROXY, options.tls.proxy->c_str(), "curl_easy_setopt.proxy")) {
            return std::unexpected(*err);
        }
    } else if (!options.tls.allow_env_proxy) {
        if (auto err = setopt_checked(easy.get(), CURLOPT_PROXY, "", "curl_easy_setopt.disable_proxy")) {
            return std::unexpected(*err);
        }
    }

    if (auto err = setopt_checked(easy.get(), CURLOPT_CONNECTTIMEOUT_MS,
                                  static_cast<long>(options.tls.connect_timeout.count()),
                                  "curl_easy_setopt.connect_timeout")) {
        return std::unexpected(*err);
    }
    if (auto err = setopt_checked(easy.get(), CURLOPT_TIMEOUT_MS,
                                  static_cast<long>(options.tls.total_timeout.count()),
                                  "curl_easy_setopt.total_timeout")) {
        return std::unexpected(*err);
    }

    if (header_list.get() != nullptr) {
        if (auto err =
                setopt_checked(easy.get(), CURLOPT_HTTPHEADER, header_list.get(), "curl_easy_setopt.httpheader")) {
            return std::unexpected(*err);
        }
    }

    RequestBodyCursor body_cursor{request.body, 0};
    const bool is_head = equals_ascii_icase(request.method, "HEAD");
    const bool is_get = equals_ascii_icase(request.method, "GET");
    const bool needs_content_length_zero =
        equals_ascii_icase(request.method, "POST") || equals_ascii_icase(request.method, "PUT") ||
        equals_ascii_icase(request.method, "PATCH");

    if (is_head) {
        if (auto err = setopt_checked(easy.get(), CURLOPT_NOBODY, 1L, "curl_easy_setopt.nobody")) {
            return std::unexpected(*err);
        }
    } else if (!request.body.empty() || needs_content_length_zero) {
        if (auto err = setopt_checked(easy.get(), CURLOPT_UPLOAD, 1L, "curl_easy_setopt.upload")) {
            return std::unexpected(*err);
        }
        if (auto err = setopt_checked(easy.get(), CURLOPT_INFILESIZE_LARGE,
                                      static_cast<curl_off_t>(request.body.size()),
                                      "curl_easy_setopt.infilesize")) {
            return std::unexpected(*err);
        }
        if (auto err = setopt_checked(easy.get(), CURLOPT_READFUNCTION, &read_body_callback,
                                      "curl_easy_setopt.readfunction")) {
            return std::unexpected(*err);
        }
        if (auto err = setopt_checked(easy.get(), CURLOPT_READDATA, &body_cursor, "curl_easy_setopt.readdata")) {
            return std::unexpected(*err);
        }
        if (auto err = setopt_checked(easy.get(), CURLOPT_SEEKFUNCTION, &seek_body_callback,
                                      "curl_easy_setopt.seekfunction")) {
            return std::unexpected(*err);
        }
        if (auto err = setopt_checked(easy.get(), CURLOPT_SEEKDATA, &body_cursor, "curl_easy_setopt.seekdata")) {
            return std::unexpected(*err);
        }
        if (auto err = setopt_checked(easy.get(), CURLOPT_CUSTOMREQUEST, request.method.c_str(),
                                      "curl_easy_setopt.customrequest")) {
            return std::unexpected(*err);
        }
    } else if (is_get) {
        if (auto err = setopt_checked(easy.get(), CURLOPT_HTTPGET, 1L, "curl_easy_setopt.httpget")) {
            return std::unexpected(*err);
        }
    } else {
        if (auto err = setopt_checked(easy.get(), CURLOPT_HTTPGET, 1L, "curl_easy_setopt.httpget")) {
            return std::unexpected(*err);
        }
        if (auto err = setopt_checked(easy.get(), CURLOPT_CUSTOMREQUEST, request.method.c_str(),
                                      "curl_easy_setopt.customrequest")) {
            return std::unexpected(*err);
        }
    }

    const std::size_t hop_count =
        1u + (options.tls.follow_redirects ? options.tls.max_redirects : 0u) + 8u;
    const std::size_t base_header_cap = (std::max)(options.response_headers.max_bytes, std::size_t{65536});
    std::size_t max_total_header_bytes = 0;
    if (!safe_mul_size(base_header_cap, hop_count, max_total_header_bytes)) {
        max_total_header_bytes = (std::numeric_limits<std::size_t>::max)();
    }

    ResponseCollector collector{
        .response = Response{200, "OK", "HTTP/1.1", Headers(options.response_headers), {}},
        .header_options = options.response_headers,
        .max_response_bytes = options.max_response_bytes,
        .max_status_line_bytes = options.max_status_line_bytes,
        .max_total_header_bytes = max_total_header_bytes,
    };

    if (auto err = setopt_checked(easy.get(), CURLOPT_HEADERFUNCTION, &write_header_callback,
                                  "curl_easy_setopt.headerfunction")) {
        return std::unexpected(*err);
    }
    if (auto err = setopt_checked(easy.get(), CURLOPT_HEADERDATA, &collector, "curl_easy_setopt.headerdata")) {
        return std::unexpected(*err);
    }
    if (auto err = setopt_checked(easy.get(), CURLOPT_WRITEFUNCTION, &write_body_callback,
                                  "curl_easy_setopt.writefunction")) {
        return std::unexpected(*err);
    }
    if (auto err = setopt_checked(easy.get(), CURLOPT_WRITEDATA, &collector, "curl_easy_setopt.writedata")) {
        return std::unexpected(*err);
    }

    const CURLcode perf_rc = curl_easy_perform(easy.get());
    if (collector.error.has_value()) {
        return std::unexpected(*collector.error);
    }
    if (perf_rc != CURLE_OK) {
        return std::unexpected(map_curl_error(perf_rc, "curl_easy_perform", collector.saw_status_line));
    }
    if (!collector.line_buffer.empty()) {
        return std::unexpected(ExchangeError{ExchangeErrorCode::early_eof, "request_tls.header_eof", 0});
    }
    if (!collector.saw_final_status) {
        return std::unexpected(ExchangeError{ExchangeErrorCode::early_eof, "request_tls.final_status", 0});
    }

#if LIBCURL_VERSION_NUM >= 0x073200
    long actual_http_version = 0;
    if (curl_easy_getinfo(easy.get(), CURLINFO_HTTP_VERSION, &actual_http_version) == CURLE_OK) {
        if (auto version_str = http_version_string(actual_http_version)) {
            collector.response.version.assign(*version_str);
        }
    }
#endif

    return std::move(collector.response);
}

} // namespace cx::http
