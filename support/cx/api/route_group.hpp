// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <cx/api/app.hpp>
#include <expected>
#include <string>
#include <vector>

namespace cx::api {

struct RouteGroupOptions {
    // Empty or "/" means the root. Other prefixes begin with '/' and have
    // neither empty segments nor a trailing slash. API {name} segments work.
    std::string prefix;
    // Prefixes concatenate verbatim. Include a desired separator, e.g. "v1.".
    std::string operation_id_prefix;
    std::vector<std::string> tags;
    // Shared declarations, not value binding or authentication. A child's or
    // route's declaration overrides a default with the same location and name;
    // header names compare case-insensitively. Duplicates within one layer fail.
    std::vector<ParameterSpec> parameters;
};

// A registration view borrowing one App. Keep that App alive at the same
// address while using this view. Registered routes borrow neither this view
// nor a parent group; groups can be destroyed after registration.
class RouteGroup {
public:
    static std::expected<RouteGroup, AppError> create(App& app, RouteGroupOptions options = {});
    static std::expected<RouteGroup, AppError> create(App&&, RouteGroupOptions = {}) = delete;

    std::expected<RouteGroup, AppError> group(RouteGroupOptions options = {}) const;
    std::expected<RouteSpec, AppError> qualify(RouteSpec spec) const;
    std::expected<void, AppError> add(RouteSpec spec, Handler handler) const;

    // For an App-only helper, qualify once, then pass the result and app() to
    // that normal helper. Do not pass an already qualified spec to group.add().
    App& app() const noexcept { return *app_; }
    const RouteGroupOptions& options() const& noexcept { return options_; }
    const RouteGroupOptions& options() const&& = delete;

private:
    RouteGroup(App& app, RouteGroupOptions options);
    App* app_;
    RouteGroupOptions options_;
};

} // namespace cx::api
