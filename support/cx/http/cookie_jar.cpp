// SPDX-License-Identifier: Apache-2.0

#include "cx/http/cookie_jar.hpp"

#include <algorithm>
#include <cctype>
#include <limits>
#include <string>
#include <string_view>

namespace cx::http {
namespace {

std::string lowercase(std::string_view value) {
    std::string result;
    result.reserve(value.size());
    for (unsigned char ch : value) {
        result.push_back(static_cast<char>(std::tolower(ch)));
    }
    return result;
}

bool valid_cookie_name(std::string_view name) {
    if (name.empty()) return false;
    for (unsigned char ch : name) {
        if (ch <= 0x20 || ch >= 0x7f || ch == '(' || ch == ')' || ch == '<' ||
            ch == '>' || ch == '@' || ch == ',' || ch == ';' || ch == ':' ||
            ch == '\\' || ch == '"' || ch == '/' || ch == '[' || ch == ']' ||
            ch == '?' || ch == '=' || ch == '{' || ch == '}') return false;
    }
    return true;
}

bool valid_cookie_value(std::string_view value) {
    for (unsigned char ch : value) {
        // RFC cookie-octet: visible ASCII except DQUOTE, comma, semicolon,
        // and backslash. Empty values are valid.
        if (ch < 0x21 || ch > 0x7e || ch == '"' || ch == ',' || ch == ';' || ch == '\\')
            return false;
    }
    return true;
}

bool valid_domain(std::string_view domain) {
    if (domain.empty() || domain.front() == '.' || domain.back() == '.') return false;
    bool label_start = true;
    for (unsigned char ch : domain) {
        if (ch == '.') {
            if (label_start) return false;
            label_start = true;
            continue;
        }
        if (!(std::isalnum(ch) || ch == '-')) return false;
        if (label_start && ch == '-') return false;
        label_start = false;
    }
    return !label_start && domain.back() != '-';
}

bool domain_matches(std::string_view host, std::string_view domain) {
    if (host == domain) return true;
    return host.size() > domain.size() &&
           host.compare(host.size() - domain.size(), domain.size(), domain) == 0 &&
           host[host.size() - domain.size() - 1] == '.';
}

std::string default_cookie_path(std::string_view request_path) {
    if (request_path.empty() || request_path.front() != '/') return "/";
    const auto last_slash = request_path.rfind('/');
    if (last_slash == 0 || last_slash == std::string_view::npos) return "/";
    return std::string(request_path.substr(0, last_slash));
}

bool path_matches(std::string_view request_path, std::string_view cookie_path) {
    if (request_path == cookie_path) return true;
    if (request_path.size() < cookie_path.size() ||
        request_path.compare(0, cookie_path.size(), cookie_path) != 0) return false;
    return !cookie_path.empty() && cookie_path.back() == '/' ||
           request_path[cookie_path.size()] == '/';
}

bool has_forbidden_path_byte(std::string_view path) {
    for (unsigned char ch : path) {
        if (ch < 0x20 || ch == 0x7f || ch == ';') return true;
    }
    return false;
}

} // namespace

Result<void, CookieError> CookieJar::store(const Url& origin, const SetCookie& cookie,
                                           long long now_seconds) {
    if (!valid_cookie_name(cookie.name)) return std::unexpected(CookieError::invalid_name);
    if (!valid_cookie_value(cookie.value)) return std::unexpected(CookieError::invalid_value);

    const std::string host = lowercase(origin.host());
    if (host.empty()) return std::unexpected(CookieError::invalid_attribute);

    const bool host_only = !cookie.domain.has_value();
    std::string domain = host;
    if (cookie.domain) {
        std::string_view raw = *cookie.domain;
        if (!raw.empty() && raw.front() == '.') raw.remove_prefix(1);
        domain = lowercase(raw);
        if (!valid_domain(domain) || !domain_matches(host, domain))
            return std::unexpected(CookieError::invalid_attribute);
    }

    std::string path;
    if (cookie.path) {
        if (cookie.path->empty() || cookie.path->front() != '/' ||
            has_forbidden_path_byte(*cookie.path))
            return std::unexpected(CookieError::invalid_attribute);
        path = *cookie.path;
    } else {
        path = default_cookie_path(origin.path());
    }

    if (cookie.maxAge && *cookie.maxAge > 0 &&
        now_seconds > std::numeric_limits<long long>::max() - *cookie.maxAge)
        return std::unexpected(CookieError::invalid_attribute);

    auto existing = std::find_if(cookies_.begin(), cookies_.end(), [&](const StoredCookie& item) {
        return item.cookie.name == cookie.name && item.domain == domain && item.path == path;
    });

    if (cookie.maxAge && *cookie.maxAge <= 0) {
        if (existing != cookies_.end()) {
            bytes_ -= existing->bytes;
            cookies_.erase(existing);
        }
        return {};
    }

    const std::size_t item_bytes = cookie.name.size() + cookie.value.size() + domain.size() + path.size();
    const std::size_t old_bytes = existing == cookies_.end() ? 0 : existing->bytes;
    if (item_bytes > options_.max_bytes || bytes_ - old_bytes > options_.max_bytes - item_bytes)
        return std::unexpected(CookieError::too_many_bytes);
    if (existing == cookies_.end() && cookies_.size() >= options_.max_cookies)
        return std::unexpected(CookieError::too_many_cookies);

    StoredCookie replacement;
    replacement.cookie = Cookie{cookie.name, cookie.value};
    replacement.domain = std::move(domain);
    replacement.path = std::move(path);
    replacement.host_only = host_only;
    replacement.secure = cookie.secure;
    if (cookie.maxAge) replacement.expires_at = now_seconds + *cookie.maxAge;
    replacement.creation_order = existing == cookies_.end() ? next_creation_order_++ : existing->creation_order;
    replacement.bytes = item_bytes;

    if (existing == cookies_.end()) {
        cookies_.push_back(std::move(replacement));
    } else {
        *existing = std::move(replacement);
    }
    bytes_ = bytes_ - old_bytes + item_bytes;
    return {};
}

Result<std::string, CookieError> CookieJar::cookie_header(const Url& request,
                                                          long long now_seconds) {
    const std::string host = lowercase(request.host());
    const std::string_view request_path = request.path().empty() ? std::string_view("/") : request.path();

    cookies_.erase(std::remove_if(cookies_.begin(), cookies_.end(), [&](const StoredCookie& item) {
        if (item.expires_at && now_seconds >= *item.expires_at) {
            bytes_ -= item.bytes;
            return true;
        }
        return false;
    }), cookies_.end());

    std::vector<const StoredCookie*> matching;
    for (const auto& item : cookies_) {
        const bool host_ok = item.host_only ? host == item.domain : domain_matches(host, item.domain);
        if (host_ok && path_matches(request_path, item.path) && (!item.secure || request.secure()))
            matching.push_back(&item);
    }
    std::stable_sort(matching.begin(), matching.end(), [](const StoredCookie* left, const StoredCookie* right) {
        if (left->path.size() != right->path.size()) return left->path.size() > right->path.size();
        return left->creation_order < right->creation_order;
    });

    std::string result;
    for (const auto* item : matching) {
        if (!result.empty()) result += "; ";
        result += item->cookie.name;
        result += '=';
        result += item->cookie.value;
    }
    return result;
}

} // namespace cx::http
