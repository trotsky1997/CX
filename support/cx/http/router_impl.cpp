// SPDX-License-Identifier: Apache-2.0

#include <cx/http/router.hpp>

#include <cstddef>
#include <cstdint>
#include <expected>
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace cx::http {
namespace {

constexpr std::size_t kMaxMethodBytes = 64;

constexpr bool is_ascii_alpha(char c) noexcept {
    return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z');
}

constexpr bool is_ascii_digit(char c) noexcept {
    return c >= '0' && c <= '9';
}

constexpr bool is_http_tchar(char c) noexcept {
    if (is_ascii_alpha(c) || is_ascii_digit(c)) {
        return true;
    }
    switch (c) {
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

bool is_valid_method(std::string_view method) noexcept {
    if (method.empty() || method.size() > kMaxMethodBytes) {
        return false;
    }
    for (char c : method) {
        if (!is_http_tchar(c)) {
            return false;
        }
    }
    return true;
}

bool is_valid_param_name(std::string_view name) noexcept {
    if (name.empty()) {
        return false;
    }
    if (!is_ascii_alpha(name.front()) && name.front() != '_') {
        return false;
    }
    for (std::size_t i = 1; i < name.size(); ++i) {
        const char c = name[i];
        if (!is_ascii_alpha(c) && !is_ascii_digit(c) && c != '_') {
            return false;
        }
    }
    return true;
}

bool has_invalid_path_bytes(std::string_view pattern) noexcept {
    for (char c : pattern) {
        const auto uc = static_cast<unsigned char>(c);
        if (uc <= 0x20u || uc >= 0x7Fu || c == '?' || c == '#') {
            return true;
        }
    }
    return false;
}

struct PatternSegment {
    bool is_param = false;
    std::string_view text;
};

struct ParsedPattern {
    std::vector<PatternSegment> segments;
    std::vector<std::string> param_names;
};

Result<ParsedPattern, RouteError> parse_pattern(
    std::string_view pattern,
    const RouterOptions& options) {
    if (pattern.empty() || pattern.front() != '/') {
        return std::unexpected(RouteError{
            RouteErrorCode::invalid_path,
            "route path must be non-empty and start with '/'",
        });
    }
    if (pattern.size() > options.max_path_bytes) {
        return std::unexpected(RouteError{
            RouteErrorCode::limit,
            "route path exceeds max_path_bytes",
        });
    }
    if (has_invalid_path_bytes(pattern)) {
        return std::unexpected(RouteError{
            RouteErrorCode::invalid_path,
            "route path contains invalid characters",
        });
    }

    ParsedPattern parsed;
    if (pattern.size() == 1) {
        return parsed;
    }

    std::size_t pos = 1;
    while (pos <= pattern.size()) {
        const std::size_t slash = pattern.find('/', pos);
        const std::string_view seg =
            (slash == std::string_view::npos)
                ? pattern.substr(pos)
                : pattern.substr(pos, slash - pos);
        if (seg.empty()) {
            return std::unexpected(RouteError{
                RouteErrorCode::invalid_path,
                "route path must not contain empty segments or trailing '/'",
            });
        }
        if (parsed.segments.size() >= options.max_path_segments) {
            return std::unexpected(RouteError{
                RouteErrorCode::limit,
                "route segment count exceeds max_path_segments",
            });
        }

        if (seg.front() == ':') {
            const std::string_view name = seg.substr(1);
            if (!is_valid_param_name(name)) {
                return std::unexpected(RouteError{
                    RouteErrorCode::invalid_param_name,
                    "invalid parameter name in route path",
                });
            }
            for (const auto& existing : parsed.param_names) {
                if (existing == name) {
                    return std::unexpected(RouteError{
                        RouteErrorCode::duplicate_param_name,
                        "duplicate parameter name in route path",
                    });
                }
            }
            if (parsed.param_names.size() >= options.max_params) {
                return std::unexpected(RouteError{
                    RouteErrorCode::limit,
                    "route parameter count exceeds max_params",
                });
            }
            parsed.param_names.emplace_back(name);
            parsed.segments.push_back(PatternSegment{true, name});
        } else {
            parsed.segments.push_back(PatternSegment{false, seg});
        }

        if (slash == std::string_view::npos) {
            break;
        }
        pos = slash + 1;
    }

    return parsed;
}

std::optional<std::vector<std::string_view>> split_request_path(
    std::string_view target,
    const RouterOptions& options) {
    if (const std::size_t q = target.find('?'); q != std::string_view::npos) {
        target = target.substr(0, q);
    }
    if (target.empty() || target.front() != '/' || target.size() > options.max_path_bytes) {
        return std::nullopt;
    }

    std::vector<std::string_view> segments;
    if (target.size() == 1) {
        return segments;
    }

    std::size_t pos = 1;
    while (pos <= target.size()) {
        const std::size_t slash = target.find('/', pos);
        const std::string_view seg =
            (slash == std::string_view::npos)
                ? target.substr(pos)
                : target.substr(pos, slash - pos);
        if (segments.size() >= options.max_path_segments) {
            return std::nullopt;
        }
        segments.push_back(seg);
        if (slash == std::string_view::npos) {
            break;
        }
        pos = slash + 1;
    }
    return segments;
}

Response make_status_response(unsigned status, std::string reason) {
    Response resp;
    resp.status = status;
    resp.reason = std::move(reason);
    return resp;
}

} // namespace

Router::Router(RouterOptions options)
    : options_(options), nodes_(1) {}

Result<void, RouteError> Router::add(
    std::string_view method,
    std::string_view pattern,
    RouteHandler handler) {
    if (!handler) {
        return std::unexpected(RouteError{
            RouteErrorCode::empty_handler,
            "route handler must not be empty",
        });
    }
    if (route_count_ >= options_.max_routes) {
        return std::unexpected(RouteError{
            RouteErrorCode::limit,
            "route count exceeds max_routes",
        });
    }
    if (!is_valid_method(method)) {
        return std::unexpected(RouteError{
            RouteErrorCode::invalid_method,
            "invalid HTTP method",
        });
    }

    auto parsed = parse_pattern(pattern, options_);
    if (!parsed) {
        return std::unexpected(std::move(parsed.error()));
    }

    if (nodes_.empty()) {
        nodes_.emplace_back();
    }

    // Check for duplicate or ambiguous shape before mutating the trie.
    std::size_t probe = 0;
    std::size_t matched = 0;
    for (const auto& seg : parsed->segments) {
        if (seg.is_param) {
            if (!nodes_[probe].param_child.has_value()) {
                break;
            }
            probe = *nodes_[probe].param_child;
        } else {
            const auto it = nodes_[probe].literal_children.find(seg.text);
            if (it == nodes_[probe].literal_children.end()) {
                break;
            }
            probe = it->second;
        }
        ++matched;
    }

    if (matched == parsed->segments.size()) {
        const auto mit = nodes_[probe].methods.find(method);
        if (mit != nodes_[probe].methods.end()) {
            if (mit->second.param_names == parsed->param_names) {
                return std::unexpected(RouteError{
                    RouteErrorCode::duplicate_route,
                    "duplicate route for method and path shape",
                });
            }
            return std::unexpected(RouteError{
                RouteErrorCode::ambiguous_route,
                "ambiguous route shape with conflicting parameter names",
            });
        }
    }

    std::size_t cur = 0;
    for (const auto& seg : parsed->segments) {
        if (seg.is_param) {
            if (!nodes_[cur].param_child.has_value()) {
                const std::size_t next_idx = nodes_.size();
                nodes_.emplace_back();
                nodes_[cur].param_child = next_idx;
            }
            cur = *nodes_[cur].param_child;
        } else {
            const auto it = nodes_[cur].literal_children.find(seg.text);
            if (it != nodes_[cur].literal_children.end()) {
                cur = it->second;
            } else {
                const std::size_t next_idx = nodes_.size();
                nodes_.emplace_back();
                nodes_[cur].literal_children.emplace(std::string(seg.text), next_idx);
                cur = next_idx;
            }
        }
    }

    nodes_[cur].methods.emplace(
        std::string(method),
        RouteTarget{std::move(parsed->param_names), std::move(handler)});
    ++route_count_;
    return {};
}

Result<void, RouteError> Router::get(std::string_view pattern, RouteHandler handler) {
    return add("GET", pattern, std::move(handler));
}

Result<void, RouteError> Router::head(std::string_view pattern, RouteHandler handler) {
    return add("HEAD", pattern, std::move(handler));
}

Result<void, RouteError> Router::post(std::string_view pattern, RouteHandler handler) {
    return add("POST", pattern, std::move(handler));
}

Result<void, RouteError> Router::put(std::string_view pattern, RouteHandler handler) {
    return add("PUT", pattern, std::move(handler));
}

Result<void, RouteError> Router::del(std::string_view pattern, RouteHandler handler) {
    return add("DELETE", pattern, std::move(handler));
}

Result<void, RouteError> Router::patch(std::string_view pattern, RouteHandler handler) {
    return add("PATCH", pattern, std::move(handler));
}

Response Router::dispatch(const Request& request) const {
    if (nodes_.empty()) {
        return make_status_response(404, "Not Found");
    }

    const auto segments = split_request_path(request.target, options_);
    if (!segments.has_value()) {
        return make_status_response(404, "Not Found");
    }

    struct MatchFrame {
        std::size_t node_idx;
        std::size_t seg_idx;
        std::size_t captured_len;
        std::uint8_t next_branch;
    };

    std::vector<MatchFrame> stack;
    stack.push_back(MatchFrame{0, 0, 0, 0});
    std::vector<std::string_view> captured;
    std::optional<std::size_t> terminal_idx;

    while (!stack.empty()) {
        auto& frame = stack.back();
        if (frame.seg_idx == segments->size()) {
            if (!nodes_[frame.node_idx].methods.empty()) {
                terminal_idx = frame.node_idx;
                break;
            }
            captured.resize(frame.captured_len);
            stack.pop_back();
            continue;
        }

        const std::string_view seg = (*segments)[frame.seg_idx];
        if (frame.next_branch == 0) {
            frame.next_branch = 1;
            const auto it = nodes_[frame.node_idx].literal_children.find(seg);
            if (it != nodes_[frame.node_idx].literal_children.end()) {
                stack.push_back(MatchFrame{it->second, frame.seg_idx + 1, captured.size(), 0});
            }
            continue;
        }

        if (frame.next_branch == 1) {
            frame.next_branch = 2;
            captured.resize(frame.captured_len);
            if (!seg.empty() && nodes_[frame.node_idx].param_child.has_value()) {
                const std::size_t child = *nodes_[frame.node_idx].param_child;
                const std::size_t next_seg = frame.seg_idx + 1;
                const std::size_t prev_len = captured.size();
                captured.push_back(seg);
                stack.push_back(MatchFrame{child, next_seg, prev_len, 0});
            }
            continue;
        }

        captured.resize(frame.captured_len);
        stack.pop_back();
    }

    if (!terminal_idx.has_value()) {
        return make_status_response(404, "Not Found");
    }

    const auto& methods = nodes_[*terminal_idx].methods;
    const auto mit = methods.find(request.method);
    if (mit == methods.end()) {
        Response resp = make_status_response(405, "Method Not Allowed");
        std::string allow;
        for (const auto& [method_name, _] : methods) {
            if (!allow.empty()) {
                allow.append(", ");
            }
            allow.append(method_name);
        }
        (void)resp.headers.set("Allow", allow);
        return resp;
    }

    const auto& target_route = mit->second;
    RouteParams params;
    const std::size_t count = target_route.param_names.size();
    for (std::size_t i = 0; i < count && i < captured.size(); ++i) {
        params.emplace(target_route.param_names[i], std::string(captured[i]));
    }
    return target_route.handler(request, std::move(params));
}

Handler Router::handler() const {
    return [router = *this](const Request& request) -> Response {
        return router.dispatch(request);
    };
}

} // namespace cx::http
