// SPDX-License-Identifier: Apache-2.0
#pragma once

#ifndef CX_HTTP_BUILDING_MODULE
#include <cx/http/exchange.hpp>
#include <cstddef>
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>
#endif

namespace cx::http {

struct RouterOptions {
    std::size_t max_routes = 256;
    std::size_t max_path_bytes = 4096;
    std::size_t max_path_segments = 64;
    std::size_t max_params = 16;
};

enum class RouteErrorCode {
    invalid_method,
    invalid_path,
    invalid_param_name,
    duplicate_param_name,
    duplicate_route,
    ambiguous_route,
    empty_handler,
    limit,
};

struct RouteError {
    RouteErrorCode code;
    std::string detail;
};

using RouteParams = std::map<std::string, std::string>;
using RouteHandler = std::function<Response(const Request&, RouteParams)>;

class Router {
public:
    explicit Router(RouterOptions options = {});

    Result<void, RouteError> add(
        std::string_view method,
        std::string_view pattern,
        RouteHandler handler);

    Result<void, RouteError> get(std::string_view pattern, RouteHandler handler);
    Result<void, RouteError> head(std::string_view pattern, RouteHandler handler);
    Result<void, RouteError> post(std::string_view pattern, RouteHandler handler);
    Result<void, RouteError> put(std::string_view pattern, RouteHandler handler);
    Result<void, RouteError> del(std::string_view pattern, RouteHandler handler);
    Result<void, RouteError> patch(std::string_view pattern, RouteHandler handler);

    Response dispatch(const Request& request) const;
    Response operator()(const Request& request) const { return dispatch(request); }
    Handler handler() const;

    std::size_t size() const noexcept { return route_count_; }
    bool empty() const noexcept { return route_count_ == 0; }
    const RouterOptions& options() const noexcept { return options_; }

private:
    struct RouteTarget {
        std::vector<std::string> param_names;
        RouteHandler handler;
    };

    struct Node {
        std::map<std::string, std::size_t, std::less<>> literal_children;
        std::optional<std::size_t> param_child;
        std::map<std::string, RouteTarget, std::less<>> methods;
    };

    RouterOptions options_;
    std::vector<Node> nodes_;
    std::size_t route_count_ = 0;
};

} // namespace cx::http
