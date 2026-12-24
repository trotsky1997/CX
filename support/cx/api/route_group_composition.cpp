// SPDX-License-Identifier: Apache-2.0
#include <cx/api/route_group_composition.hpp>

#include <map>
#include <set>
#include <string>
#include <utility>

namespace cx::api {

RouteGroupComposition::RouteGroupComposition(RouteGroupOptions options)
    : options_(std::move(options)) {}

std::expected<void, AppError> RouteGroupComposition::add(RouteSpec spec, Handler handler) {
    if (!handler)
        return std::unexpected(AppError{AppErrorCode::empty_handler, "Empty handler", {}});
    routes_.push_back({std::move(spec), std::move(handler)});
    return {};
}

RouteGroupComposition& RouteGroupComposition::group(RouteGroupOptions options) {
    auto child = std::make_unique<RouteGroupComposition>(std::move(options));
    auto& result = *child;
    groups_.push_back(std::move(child));
    return result;
}

std::expected<void, AppError> RouteGroupComposition::collect(
    const RouteGroup& parent, std::vector<QualifiedRoute>& routes) const {
    auto current = parent.group(options_);
    if (!current) return std::unexpected(current.error());
    return collect_group(*current, routes);
}

std::expected<void, AppError> RouteGroupComposition::collect_group(
    const RouteGroup& current, std::vector<QualifiedRoute>& routes) const {
    for (const auto& route : routes_) {
        if (!route.handler)
            return std::unexpected(AppError{AppErrorCode::empty_handler, "Empty handler", {}});
        auto qualified = current.qualify(route.spec);
        if (!qualified) return std::unexpected(qualified.error());
        routes.push_back({std::move(*qualified), route.handler});
    }
    for (const auto& child : groups_) {
        auto result = child->collect(current, routes);
        if (!result) return result;
    }
    return {};
}

std::expected<void, AppError> RouteGroupComposition::register_into(App& app) const {
    auto root = RouteGroup::create(app, options_);
    if (!root) return std::unexpected(root.error());

    std::vector<QualifiedRoute> routes;
    auto collected = collect_group(*root, routes);
    if (!collected) return collected;

    std::set<std::pair<std::string, std::string>> paths;
    std::set<std::string> operations;
    for (const auto& existing : app.routes()) {
        paths.emplace(existing.method, existing.path);
        operations.insert(existing.operation_id);
    }
    for (const auto& route : routes) {
        const auto& spec = route.spec;
        if (!paths.emplace(spec.method, spec.path).second)
            return std::unexpected(AppError{AppErrorCode::invalid_metadata,
                "Duplicate method and path: " + spec.method + " " + spec.path, {}});
        if (!operations.insert(spec.operation_id).second)
            return std::unexpected(AppError{AppErrorCode::duplicate_operation,
                "Duplicate operation ID: " + spec.operation_id, {}});
    }
    for (auto& route : routes) {
        auto result = app.add(std::move(route.spec), std::move(route.handler));
        if (!result) return result;
    }
    return {};
}

std::expected<void, AppError> RouteGroupComposition::register_into(const RouteGroup& parent) const {
    // Compose the parent once, then register the resulting qualified routes
    // through the same App registration path used by the App overload.
    auto current = parent.group(options_);
    if (!current) return std::unexpected(current.error());
    std::vector<QualifiedRoute> routes;
    auto collected = collect_group(*current, routes);
    if (!collected) return collected;

    auto& app = parent.app();
    std::set<std::pair<std::string, std::string>> paths;
    std::set<std::string> operations;
    for (const auto& existing : app.routes()) {
        paths.emplace(existing.method, existing.path);
        operations.insert(existing.operation_id);
    }
    for (const auto& route : routes) {
        const auto& spec = route.spec;
        if (!paths.emplace(spec.method, spec.path).second)
            return std::unexpected(AppError{AppErrorCode::invalid_metadata,
                "Duplicate method and path: " + spec.method + " " + spec.path, {}});
        if (!operations.insert(spec.operation_id).second)
            return std::unexpected(AppError{AppErrorCode::duplicate_operation,
                "Duplicate operation ID: " + spec.operation_id, {}});
    }
    for (auto& route : routes) {
        auto result = app.add(std::move(route.spec), std::move(route.handler));
        if (!result) return result;
    }
    return {};
}

} // namespace cx::api
