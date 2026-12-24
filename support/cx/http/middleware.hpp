// SPDX-License-Identifier: Apache-2.0
#pragma once
#ifndef CX_HTTP_BUILDING_MODULE
#include <cx/http/exchange.hpp>
#include <concepts>
#include <cstddef>
#include <expected>
#include <functional>
#include <memory>
#include <stdexcept>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <vector>
#endif

namespace cx::http {

using Middleware = std::function<Response(const Request&, const Handler&)>;

using RequestHook = std::function<void(Request&)>;
using RequestObserver = std::function<void(const Request&)>;
using ResponseHook = std::function<void(Response&)>;
using ResponseWithRequestHook = std::function<void(const Request&, Response&)>;

enum class MiddlewareErrorCode {
    empty_middleware,
    empty_handler,
    empty_hook,
    invalid_header,
    capacity_exceeded
};

struct MiddlewareError {
    MiddlewareErrorCode code;
    std::string operation;
    std::size_t count = 0;
    std::size_t capacity = 0;

    bool operator==(const MiddlewareError&) const = default;
};

struct PipelineOptions {
    std::size_t max_middlewares = 64;
};

enum class HeaderMode {
    set,
    append
};

namespace detail {

template <class>
inline constexpr bool dependent_false_v = false;

struct ChainState {
    std::vector<Middleware> middlewares;
    Handler final_handler;
};

struct StepHandler {
    std::shared_ptr<const ChainState> state;
    std::size_t index = 0;

    Response operator()(const Request& req) const {
        if (index >= state->middlewares.size()) {
            return state->final_handler(req);
        }
        const Middleware& current = state->middlewares[index];
        Handler next = StepHandler{state, index + 1};
        return current(req, next);
    }
};

[[nodiscard]] constexpr char ascii_lower(char c) noexcept {
    const auto uc = static_cast<unsigned char>(c);
    if (uc >= 'A' && uc <= 'Z') {
        return static_cast<char>(uc + ('a' - 'A'));
    }
    return c;
}

[[nodiscard]] constexpr bool ascii_iequals(std::string_view lhs, std::string_view rhs) noexcept {
    if (lhs.size() != rhs.size()) {
        return false;
    }
    for (std::size_t i = 0; i < lhs.size(); ++i) {
        if (ascii_lower(lhs[i]) != ascii_lower(rhs[i])) {
            return false;
        }
    }
    return true;
}

[[nodiscard]] constexpr bool is_http_token_char(char c) noexcept {
    const auto uc = static_cast<unsigned char>(c);
    if ((uc >= '0' && uc <= '9') || (uc >= 'A' && uc <= 'Z') || (uc >= 'a' && uc <= 'z')) {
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

[[nodiscard]] constexpr bool is_valid_header_name(std::string_view name) noexcept {
    if (name.empty()) {
        return false;
    }
    for (const char c : name) {
        if (!is_http_token_char(c)) {
            return false;
        }
    }
    return true;
}

[[nodiscard]] constexpr bool is_valid_header_value(std::string_view value) noexcept {
    for (const char c : value) {
        const auto uc = static_cast<unsigned char>(c);
        if (uc == '\0' || uc == '\r' || uc == '\n') {
            return false;
        }
        if ((uc < 0x20 && uc != '\t') || uc == 0x7f) {
            return false;
        }
    }
    return true;
}

template <class Fn>
void invoke_header_op(Fn&& fn) {
    using Ret = decltype(fn());
    if constexpr (std::is_void_v<Ret>) {
        fn();
    } else {
        auto&& res = fn();
        if constexpr (requires(const Ret& r) {
                          { r.has_value() } -> std::convertible_to<bool>;
                      }) {
            if (!res.has_value()) {
                throw std::runtime_error("cx::http::response_header: failed to update response headers");
            }
        }
    }
}

template <class HeadersT>
void apply_header(
    HeadersT& headers,
    const std::string& name,
    const std::string& value,
    HeaderMode mode) {
    if (mode == HeaderMode::set) {
        if constexpr (requires { headers.set(name, value); }) {
            invoke_header_op([&] { return headers.set(name, value); });
        } else if constexpr (requires { headers.insert_or_assign(name, value); }) {
            static_cast<void>(headers.insert_or_assign(name, value));
        } else if constexpr (requires { headers[name] = value; }) {
            headers[name] = value;
        } else if constexpr (requires {
                                 headers.begin();
                                 headers.end();
                                 headers.begin()->name;
                                 headers.begin()->value;
                                 headers.erase(headers.begin());
                                 headers.emplace_back(name, value);
                             }) {
            bool updated = false;
            for (auto it = headers.begin(); it != headers.end();) {
                if (ascii_iequals(it->name, name)) {
                    if (!updated) {
                        it->value = value;
                        updated = true;
                        ++it;
                    } else {
                        it = headers.erase(it);
                    }
                } else {
                    ++it;
                }
            }
            if (!updated) {
                headers.emplace_back(name, value);
            }
        } else if constexpr (requires { headers.add(name, value); }) {
            invoke_header_op([&] { return headers.add(name, value); });
        } else if constexpr (requires { headers.append(name, value); }) {
            invoke_header_op([&] { return headers.append(name, value); });
        } else if constexpr (requires { headers.emplace_back(name, value); }) {
            headers.emplace_back(name, value);
        } else {
            static_assert(
                dependent_false_v<HeadersT>,
                "cx::http::Headers does not provide a supported header mutation interface");
        }
    } else {
        if constexpr (requires { headers.add(name, value); }) {
            invoke_header_op([&] { return headers.add(name, value); });
        } else if constexpr (requires { headers.append(name, value); }) {
            invoke_header_op([&] { return headers.append(name, value); });
        } else if constexpr (requires { headers.emplace_back(name, value); }) {
            headers.emplace_back(name, value);
        } else if constexpr (requires { headers.push_back({name, value}); }) {
            headers.push_back({name, value});
        } else if constexpr (requires { headers.set(name, value); }) {
            invoke_header_op([&] { return headers.set(name, value); });
        } else if constexpr (requires { headers.insert_or_assign(name, value); }) {
            static_cast<void>(headers.insert_or_assign(name, value));
        } else if constexpr (requires { headers[name] = value; }) {
            headers[name] = value;
        } else {
            static_assert(
                dependent_false_v<HeadersT>,
                "cx::http::Headers does not provide a supported header mutation interface");
        }
    }
}

} // namespace detail

/// Bounded, deterministic builder for synchronous owned HTTP middleware chains.
class Pipeline {
public:
    Pipeline() = default;

    explicit Pipeline(PipelineOptions options)
        : options_(options) {}

    [[nodiscard]] Result<void, MiddlewareError> add(Middleware middleware) {
        return push_middleware(std::move(middleware), "Pipeline::add");
    }

    [[nodiscard]] Result<void, MiddlewareError> use(Middleware middleware) {
        return push_middleware(std::move(middleware), "Pipeline::use");
    }

    /// Builds a self-contained Handler owning a snapshot of all registered middlewares
    /// and final_handler. Exceptions thrown by any middleware or final_handler propagate.
    [[nodiscard]] Result<Handler, MiddlewareError> handler(Handler final_handler) const {
        if (!final_handler) {
            return std::unexpected(MiddlewareError{
                MiddlewareErrorCode::empty_handler,
                "Pipeline::handler",
                middlewares_.size(),
                options_.max_middlewares
            });
        }
        auto state = std::make_shared<const detail::ChainState>(
            detail::ChainState{middlewares_, std::move(final_handler)});
        return Handler{detail::StepHandler{std::move(state), 0}};
    }

    [[nodiscard]] std::size_t size() const noexcept {
        return middlewares_.size();
    }

    [[nodiscard]] std::size_t capacity() const noexcept {
        return options_.max_middlewares;
    }

    [[nodiscard]] bool empty() const noexcept {
        return middlewares_.empty();
    }

    void clear() noexcept {
        middlewares_.clear();
    }

private:
    Result<void, MiddlewareError> push_middleware(
        Middleware middleware,
        std::string_view operation) {
        if (!middleware) {
            return std::unexpected(MiddlewareError{
                MiddlewareErrorCode::empty_middleware,
                std::string(operation),
                middlewares_.size(),
                options_.max_middlewares
            });
        }
        if (middlewares_.size() >= options_.max_middlewares) {
            return std::unexpected(MiddlewareError{
                MiddlewareErrorCode::capacity_exceeded,
                std::string(operation),
                middlewares_.size(),
                options_.max_middlewares
            });
        }
        middlewares_.push_back(std::move(middleware));
        return {};
    }

    PipelineOptions options_{};
    std::vector<Middleware> middlewares_{};
};

[[nodiscard]] inline Result<Handler, MiddlewareError> compose(
    std::vector<Middleware> middlewares,
    Handler final_handler,
    PipelineOptions options = {}) {
    Pipeline pipeline(options);
    for (auto& mw : middlewares) {
        auto added = pipeline.add(std::move(mw));
        if (!added) {
            return std::unexpected(std::move(added.error()));
        }
    }
    return pipeline.handler(std::move(final_handler));
}

[[nodiscard]] inline Result<Middleware, MiddlewareError> response_header(
    std::string name,
    std::string value,
    HeaderMode mode = HeaderMode::set) {
    if (!detail::is_valid_header_name(name) || !detail::is_valid_header_value(value)) {
        return std::unexpected(MiddlewareError{
            MiddlewareErrorCode::invalid_header,
            "response_header",
            0,
            0
        });
    }
    return Middleware{
        [name = std::move(name), value = std::move(value), mode](
            const Request& req, const Handler& next) -> Response {
            Response res = next(req);
            detail::apply_header(res.headers, name, value, mode);
            return res;
        }};
}

[[nodiscard]] inline Result<Middleware, MiddlewareError> request_hook(RequestHook hook) {
    if (!hook) {
        return std::unexpected(MiddlewareError{
            MiddlewareErrorCode::empty_hook,
            "request_hook",
            0,
            0
        });
    }
    return Middleware{
        [hook = std::move(hook)](const Request& req, const Handler& next) -> Response {
            Request modified = req;
            hook(modified);
            return next(modified);
        }};
}

[[nodiscard]] inline Result<Middleware, MiddlewareError> observe_request(RequestObserver hook) {
    if (!hook) {
        return std::unexpected(MiddlewareError{
            MiddlewareErrorCode::empty_hook,
            "observe_request",
            0,
            0
        });
    }
    return Middleware{
        [hook = std::move(hook)](const Request& req, const Handler& next) -> Response {
            hook(req);
            return next(req);
        }};
}

[[nodiscard]] inline Result<Middleware, MiddlewareError> response_hook(ResponseHook hook) {
    if (!hook) {
        return std::unexpected(MiddlewareError{
            MiddlewareErrorCode::empty_hook,
            "response_hook",
            0,
            0
        });
    }
    return Middleware{
        [hook = std::move(hook)](const Request& req, const Handler& next) -> Response {
            Response res = next(req);
            hook(res);
            return res;
        }};
}

[[nodiscard]] inline Result<Middleware, MiddlewareError> response_hook_with_request(
    ResponseWithRequestHook hook) {
    if (!hook) {
        return std::unexpected(MiddlewareError{
            MiddlewareErrorCode::empty_hook,
            "response_hook_with_request",
            0,
            0
        });
    }
    return Middleware{
        [hook = std::move(hook)](const Request& req, const Handler& next) -> Response {
            Response res = next(req);
            hook(req, res);
            return res;
        }};
}

[[nodiscard]] inline Result<Middleware, MiddlewareError> request_response_hook(
    RequestHook on_request,
    ResponseHook on_response) {
    if (!on_request || !on_response) {
        return std::unexpected(MiddlewareError{
            MiddlewareErrorCode::empty_hook,
            "request_response_hook",
            0,
            0
        });
    }
    return Middleware{
        [on_request = std::move(on_request), on_response = std::move(on_response)](
            const Request& req, const Handler& next) -> Response {
            Request modified = req;
            on_request(modified);
            Response res = next(modified);
            on_response(res);
            return res;
        }};
}

} // namespace cx::http
