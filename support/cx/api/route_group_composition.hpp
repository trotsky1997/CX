// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <cx/api/route_group.hpp>
#include <expected>
#include <memory>
#include <vector>

namespace cx::api {

// A reusable registration description. Each group owns its descriptions and
// handler copies. App receives its own handler copies during registration.
class RouteGroupComposition {
public:
    explicit RouteGroupComposition(RouteGroupOptions options = {});
    RouteGroupComposition(const RouteGroupComposition&) = delete;
    RouteGroupComposition& operator=(const RouteGroupComposition&) = delete;
    RouteGroupComposition(RouteGroupComposition&&) noexcept = default;
    RouteGroupComposition& operator=(RouteGroupComposition&&) noexcept = default;

    // Routes are registered in insertion order, followed by child groups in
    // insertion order. A child reference remains valid until its owner dies
    // or is replaced by move assignment.
    std::expected<void, AppError> add(RouteSpec spec, Handler handler);
    RouteGroupComposition& group(RouteGroupOptions options = {});

    // Compose this group with an existing registration view or directly with
    // an App. The view and this description need not outlive registration.
    // Metadata and exact method/path conflicts are checked before insertion.
    // App retains authority over router conflicts and capacity. An App error
    // during insertion may leave earlier routes registered.
    std::expected<void, AppError> register_into(const RouteGroup& parent) const;
    std::expected<void, AppError> register_into(App& app) const;
    std::expected<void, AppError> register_into(App&&) const = delete;

private:
    struct Route {
        RouteSpec spec;
        Handler handler;
    };
    struct QualifiedRoute {
        RouteSpec spec;
        Handler handler;
    };
    std::expected<void, AppError> collect(
        const RouteGroup& parent, std::vector<QualifiedRoute>& routes) const;
    std::expected<void, AppError> collect_group(
        const RouteGroup& group, std::vector<QualifiedRoute>& routes) const;

    RouteGroupOptions options_;
    std::vector<Route> routes_;
    std::vector<std::unique_ptr<RouteGroupComposition>> groups_;
};

} // namespace cx::api
