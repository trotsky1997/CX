// SPDX-License-Identifier: Apache-2.0
#pragma once

#ifndef CX_HTTP_BUILDING_MODULE
#include <cx/http/exchange.hpp>
#include <algorithm>
#include <cstddef>
#include <expected>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>
#endif

namespace cx::http {

struct MountOptions {
    std::size_t max_prefix_bytes = 4096;
    std::size_t max_prefix_segments = 64;
    std::size_t max_mounts = 256;
};

enum class MountErrorCode {
    empty_prefix,
    non_root_prefix,
    malformed_prefix,
    empty_handler,
    duplicate_prefix,
    limit,
};

struct MountError {
    MountErrorCode code;
    std::string detail;
};

struct VirtualHostOptions {
    std::size_t max_hosts = 128;
    std::size_t max_host_bytes = 253;
    bool strip_port = true;
};

enum class VirtualHostErrorCode {
    empty_host,
    malformed_host,
    empty_handler,
    duplicate_host,
    limit,
};

struct VirtualHostError {
    VirtualHostErrorCode code;
    std::string detail;
};

namespace detail {

template <typename T, typename E>
inline Result<T, E> make_error(E err) {
#ifdef __cpp_lib_expected
    if constexpr (requires { Result<T, E>(std::unexpected<E>(std::move(err))); }) {
        return Result<T, E>(std::unexpected<E>(std::move(err)));
    } else
#endif
    if constexpr (requires { Result<T, E>::err(std::move(err)); }) {
        return Result<T, E>::err(std::move(err));
    } else if constexpr (requires { Result<T, E>::error(std::move(err)); }) {
        return Result<T, E>::error(std::move(err));
    } else {
        return Result<T, E>(std::move(err));
    }
}

template <typename T, typename E>
inline Result<T, E> make_ok(T value) {
    if constexpr (requires { Result<T, E>::ok(std::move(value)); }) {
        return Result<T, E>::ok(std::move(value));
    } else if constexpr (requires { Result<T, E>(std::in_place, std::move(value)); }) {
        return Result<T, E>(std::in_place, std::move(value));
    } else {
        return Result<T, E>(std::move(value));
    }
}

template <typename E>
inline Result<void, E> make_ok_void() {
    if constexpr (requires { Result<void, E>::ok(); }) {
        return Result<void, E>::ok();
    } else {
        return Result<void, E>();
    }
}

inline Response make_status_response(
    const Request& req,
    unsigned status,
    std::string_view reason) {
    Response resp;
    resp.status = status;
    resp.reason = std::string(reason);
    resp.version = req.version.empty() ? std::string("HTTP/1.1") : req.version;
    return resp;
}

inline std::optional<MountError> validate_prefix(
    std::string_view prefix,
    const MountOptions& options) {
    if (prefix.empty()) {
        return MountError{MountErrorCode::empty_prefix, "mount prefix cannot be empty"};
    }
    if (prefix.front() != '/') {
        return MountError{MountErrorCode::non_root_prefix, "mount prefix must start with '/'"};
    }
    if (prefix.size() > options.max_prefix_bytes) {
        return MountError{MountErrorCode::limit, "mount prefix exceeds max_prefix_bytes"};
    }

    for (char c : prefix) {
        const auto uc = static_cast<unsigned char>(c);
        if (uc < 0x20u || uc == 0x7Fu) {
            return MountError{
                MountErrorCode::malformed_prefix,
                "mount prefix contains control character"};
        }
        if (uc == 0x20u || uc >= 0x80u || c == '?' || c == '#' || c == '\\') {
            return MountError{
                MountErrorCode::malformed_prefix,
                "mount prefix contains disallowed character"};
        }
    }

    if (prefix.size() == 1) {
        return std::nullopt;
    }

    if (prefix.back() == '/') {
        return MountError{
            MountErrorCode::malformed_prefix,
            "non-root mount prefix must not end with '/'"};
    }

    std::size_t segments = 0;
    std::size_t pos = 1;
    while (pos <= prefix.size()) {
        const std::size_t slash = prefix.find('/', pos);
        const std::size_t end = (slash == std::string_view::npos) ? prefix.size() : slash;
        const std::string_view seg = prefix.substr(pos, end - pos);
        if (seg.empty()) {
            return MountError{
                MountErrorCode::malformed_prefix,
                "mount prefix contains empty segment"};
        }
        if (seg == "." || seg == "..") {
            return MountError{
                MountErrorCode::malformed_prefix,
                "mount prefix contains dot segment"};
        }
        ++segments;
        if (segments > options.max_prefix_segments) {
            return MountError{
                MountErrorCode::limit,
                "mount prefix exceeds max_prefix_segments"};
        }
        if (slash == std::string_view::npos) {
            break;
        }
        pos = slash + 1;
    }

    return std::nullopt;
}

inline std::optional<std::string> strip_prefix_target(
    std::string_view prefix,
    std::string_view raw_target) {
    if (raw_target.empty() || raw_target.front() != '/') {
        return std::nullopt;
    }

    const std::size_t qpos = raw_target.find('?');
    const std::string_view path =
        (qpos == std::string_view::npos) ? raw_target : raw_target.substr(0, qpos);
    const std::string_view query =
        (qpos == std::string_view::npos) ? std::string_view{} : raw_target.substr(qpos);

    if (prefix.size() == 1) {
        std::string out;
        out.reserve(path.size() + query.size());
        out.append(path);
        out.append(query);
        return out;
    }

    if (path.size() < prefix.size() || path.compare(0, prefix.size(), prefix) != 0) {
        return std::nullopt;
    }

    if (path.size() == prefix.size()) {
        std::string out;
        out.reserve(1 + query.size());
        out.push_back('/');
        out.append(query);
        return out;
    }

    if (path[prefix.size()] != '/') {
        return std::nullopt;
    }

    const std::string_view remainder = path.substr(prefix.size());
    std::string out;
    out.reserve(remainder.size() + query.size());
    out.append(remainder);
    out.append(query);
    return out;
}

inline Request forward_request(const Request& req, std::string stripped_target) {
    Request forwarded;
    forwarded.method = req.method;
    forwarded.target = std::move(stripped_target);
    forwarded.version = req.version;
    forwarded.headers = req.headers;
    forwarded.body = req.body;
    return forwarded;
}

struct MountEntry {
    std::string prefix;
    Handler handler;
};

inline Response dispatch_mount_entries(
    const std::vector<MountEntry>& entries,
    const Request& request) {
    for (const auto& entry : entries) {
        if (auto stripped = strip_prefix_target(entry.prefix, request.target)) {
            Request forwarded = forward_request(request, std::move(*stripped));
            return entry.handler(forwarded);
        }
    }
    return make_status_response(request, 404, "Not Found");
}

inline bool is_valid_port(std::string_view port) noexcept {
    if (port.empty() || port.size() > 5) {
        return false;
    }
    unsigned long value = 0;
    for (char c : port) {
        if (c < '0' || c > '9') {
            return false;
        }
        value = value * 10ul + static_cast<unsigned long>(c - '0');
    }
    return value >= 1ul && value <= 65535ul;
}

inline std::optional<VirtualHostError> normalize_host(
    std::string_view host,
    const VirtualHostOptions& options,
    std::string& out_normalized) {
    if (host.empty()) {
        return VirtualHostError{VirtualHostErrorCode::empty_host, "host cannot be empty"};
    }
    if (host.size() > options.max_host_bytes) {
        return VirtualHostError{VirtualHostErrorCode::limit, "host exceeds max_host_bytes"};
    }

    for (char c : host) {
        const auto uc = static_cast<unsigned char>(c);
        if (uc <= 0x20u || uc >= 0x7Fu || c == '/' || c == '?' || c == '#' || c == '\\' || c == '@') {
            return VirtualHostError{
                VirtualHostErrorCode::malformed_host,
                "host contains disallowed character"};
        }
    }

    std::string_view host_part = host;
    if (host.front() == '[') {
        const std::size_t close = host.find(']');
        if (close == std::string_view::npos || close <= 1) {
            return VirtualHostError{
                VirtualHostErrorCode::malformed_host,
                "malformed bracketed host"};
        }
        const std::string_view inside = host.substr(1, close - 1);
        if (inside.find('[') != std::string_view::npos) {
            return VirtualHostError{
                VirtualHostErrorCode::malformed_host,
                "nested bracket in host"};
        }
        const std::string_view rest = host.substr(close + 1);
        if (!rest.empty()) {
            if (rest.front() != ':' || !is_valid_port(rest.substr(1))) {
                return VirtualHostError{
                    VirtualHostErrorCode::malformed_host,
                    "invalid port suffix on bracketed host"};
            }
            if (options.strip_port) {
                host_part = host.substr(0, close + 1);
            }
        }
    } else {
        if (host.find('[') != std::string_view::npos || host.find(']') != std::string_view::npos) {
            return VirtualHostError{
                VirtualHostErrorCode::malformed_host,
                "unexpected bracket in host"};
        }
        const std::size_t colon = host.find(':');
        if (colon != std::string_view::npos) {
            if (colon == 0 || host.find(':', colon + 1) != std::string_view::npos) {
                return VirtualHostError{
                    VirtualHostErrorCode::malformed_host,
                    "malformed host:port syntax"};
            }
            if (!is_valid_port(host.substr(colon + 1))) {
                return VirtualHostError{
                    VirtualHostErrorCode::malformed_host,
                    "invalid port in host"};
            }
            if (options.strip_port) {
                host_part = host.substr(0, colon);
            }
        }
    }

    out_normalized.clear();
    out_normalized.reserve(host_part.size());
    for (char c : host_part) {
        if (c >= 'A' && c <= 'Z') {
            out_normalized.push_back(static_cast<char>(c - 'A' + 'a'));
        } else {
            out_normalized.push_back(c);
        }
    }
    return std::nullopt;
}

} // namespace detail

inline Result<Handler, MountError> mount(
    std::string_view prefix,
    Handler handler,
    MountOptions options = {}) {
    if (!handler) {
        return detail::make_error<Handler>(
            MountError{MountErrorCode::empty_handler, "mount handler cannot be empty"});
    }
    if (auto err = detail::validate_prefix(prefix, options)) {
        return detail::make_error<Handler>(std::move(*err));
    }

    struct MountState {
        std::string prefix;
        Handler handler;
    };

    auto state = std::make_shared<const MountState>(
        MountState{std::string(prefix), std::move(handler)});

    Handler composed = [state = std::move(state)](const Request& req) -> Response {
        auto stripped = detail::strip_prefix_target(state->prefix, req.target);
        if (!stripped.has_value()) {
            return detail::make_status_response(req, 404, "Not Found");
        }
        Request forwarded = detail::forward_request(req, std::move(*stripped));
        return state->handler(forwarded);
    };

    return detail::make_ok<Handler, MountError>(std::move(composed));
}

class MountTable {
public:
    explicit MountTable(MountOptions options = {})
        : options_(options) {}

    Result<void, MountError> add(std::string_view prefix, Handler handler) {
        if (!handler) {
            return detail::make_error<void>(
                MountError{MountErrorCode::empty_handler, "mount handler cannot be empty"});
        }
        if (auto err = detail::validate_prefix(prefix, options_)) {
            return detail::make_error<void>(std::move(*err));
        }
        if (entries_.size() >= options_.max_mounts) {
            return detail::make_error<void>(
                MountError{MountErrorCode::limit, "mount table exceeds max_mounts"});
        }
        for (const auto& entry : entries_) {
            if (entry.prefix == prefix) {
                return detail::make_error<void>(
                    MountError{MountErrorCode::duplicate_prefix, "duplicate mount prefix"});
            }
        }

        entries_.push_back(detail::MountEntry{std::string(prefix), std::move(handler)});
        std::stable_sort(entries_.begin(), entries_.end(),
            [](const detail::MountEntry& a, const detail::MountEntry& b) {
                if (a.prefix.size() != b.prefix.size()) {
                    return a.prefix.size() > b.prefix.size();
                }
                return a.prefix < b.prefix;
            });
        return detail::make_ok_void<MountError>();
    }

    Response dispatch(const Request& request) const {
        return detail::dispatch_mount_entries(entries_, request);
    }

    Response operator()(const Request& request) const {
        return dispatch(request);
    }

    Handler handler() const {
        auto snapshot = std::make_shared<const std::vector<detail::MountEntry>>(entries_);
        return [snapshot = std::move(snapshot)](const Request& request) -> Response {
            return detail::dispatch_mount_entries(*snapshot, request);
        };
    }

    std::size_t size() const noexcept { return entries_.size(); }
    bool empty() const noexcept { return entries_.empty(); }
    const MountOptions& options() const noexcept { return options_; }

private:
    MountOptions options_;
    std::vector<detail::MountEntry> entries_;
};

class VirtualHost {
public:
    explicit VirtualHost(VirtualHostOptions options = {})
        : options_(options) {}

    Result<void, VirtualHostError> add(std::string_view host, Handler handler) {
        if (!handler) {
            return detail::make_error<void>(
                VirtualHostError{VirtualHostErrorCode::empty_handler, "virtual host handler cannot be empty"});
        }
        std::string normalized;
        if (auto err = detail::normalize_host(host, options_, normalized)) {
            return detail::make_error<void>(std::move(*err));
        }
        if (entries_.size() >= options_.max_hosts) {
            return detail::make_error<void>(
                VirtualHostError{VirtualHostErrorCode::limit, "virtual host table exceeds max_hosts"});
        }
        if (entries_.contains(normalized)) {
            return detail::make_error<void>(
                VirtualHostError{VirtualHostErrorCode::duplicate_host, "duplicate virtual host"});
        }
        entries_.emplace(std::move(normalized), std::move(handler));
        return detail::make_ok_void<VirtualHostError>();
    }

    Result<void, VirtualHostError> set_default(Handler handler) {
        if (!handler) {
            return detail::make_error<void>(
                VirtualHostError{VirtualHostErrorCode::empty_handler, "default virtual host handler cannot be empty"});
        }
        default_handler_ = std::move(handler);
        return detail::make_ok_void<VirtualHostError>();
    }

    std::optional<Handler> find(std::string_view host) const {
        std::string normalized;
        if (detail::normalize_host(host, options_, normalized)) {
            return std::nullopt;
        }
        if (auto it = entries_.find(normalized); it != entries_.end()) {
            return it->second;
        }
        return std::nullopt;
    }

    Response dispatch(std::string_view host, const Request& request) const {
        std::string normalized;
        if (detail::normalize_host(host, options_, normalized)) {
            return detail::make_status_response(request, 400, "Bad Request");
        }
        if (auto it = entries_.find(normalized); it != entries_.end()) {
            return it->second(request);
        }
        if (default_handler_) {
            return default_handler_(request);
        }
        return detail::make_status_response(request, 404, "Not Found");
    }

    std::size_t size() const noexcept { return entries_.size(); }
    bool empty() const noexcept { return entries_.empty(); }
    bool has_default() const noexcept { return static_cast<bool>(default_handler_); }
    const VirtualHostOptions& options() const noexcept { return options_; }

private:
    VirtualHostOptions options_;
    std::map<std::string, Handler, std::less<>> entries_;
    Handler default_handler_;
};

} // namespace cx::http
