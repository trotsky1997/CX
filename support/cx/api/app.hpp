// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <cx/http/problem.hpp>
#include <cx/http/middleware.hpp>
#include <cx/http/query.hpp>
#include <cx/http/cookie.hpp>
#include <cx/http/router.hpp>
#include <cx/model.hpp>
#include "dependencies.hpp"
#include "lifespan.hpp"
#include <expected>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <stop_token>
#include <string>
#include <string_view>
#include <vector>

namespace cx::api {

enum class ParameterLocation { path, query, header, cookie };

struct ParameterSpec {
    std::string name;
    ParameterLocation location = ParameterLocation::query;
    bool required = false;
    cx::json::value schema;
    std::string description;
    bool deprecated = false;
};
struct BodySpec {
    std::string media_type = "application/json";
    cx::json::value schema;
    bool required = false;
};
struct ResponseHeaderSpec {
    std::string name;
    bool required=false;
    cx::json::value schema;
    std::string description;
};
struct ResponseSpec {
    unsigned status = 200;
    std::string description;
    std::optional<BodySpec> body;
    std::vector<BodySpec> additional_bodies;
    std::vector<ResponseHeaderSpec> headers;
};
/// Documentation link metadata, not a request to resolve or fetch a URL.
struct OpenApiExternalDocs {
    std::string url;
    std::string description;
};
/// Server variable documentation. An empty choices list means no enum.
struct OpenApiServerVariable {
    std::string default_value;
    std::vector<std::string> choices;
    std::string description;
};
/// Server URL metadata for documentation; not a network endpoint binding.
struct OpenApiServer {
    std::string url;
    std::string description;
    std::map<std::string, OpenApiServerVariable> variables;
};
struct RouteSpec {
    std::string method = "GET", path, operation_id, summary, description;
    std::vector<std::string> tags;
    std::vector<ParameterSpec> parameters;
    std::optional<BodySpec> request_body;
    std::vector<ResponseSpec> responses;
    bool include_in_schema=true;
    bool deprecated = false;
    std::optional<OpenApiExternalDocs> external_docs;
    std::vector<OpenApiServer> servers;
};

struct QueryFailure {
    cx::http::QueryError code;
};

class RequestContext {
public:
    RequestContext(const cx::http::Request& request, cx::http::RouteParams params,
                   cx::http::Query query, const DependencyRegistry* dependencies=nullptr, cx::http::Cookies cookies=cx::http::Cookies{});
    RequestContext(const RequestContext&) = delete;
    RequestContext& operator=(const RequestContext&) = delete;
    RequestContext(RequestContext&&) = delete;
    RequestContext& operator=(RequestContext&&) = delete;
    const cx::http::Request& request() const noexcept { return request_; }
    std::stop_token cancellation() const noexcept { return request_.cancellation; }
    const cx::http::RouteParams& path_params() const& noexcept { return params_; }
    const cx::http::Query& query() const& noexcept { return query_; }
    const cx::http::Cookies& cookies() const& noexcept { return cookies_; }
    std::optional<std::string_view> cookie(std::string_view name) const& noexcept { return cookies_.first(name); }
    std::optional<std::string_view> path_param(std::string_view name) const& noexcept;
    std::optional<std::string_view> query_param(std::string_view name) const& noexcept;
    std::optional<std::string_view> header(std::string_view name) const& noexcept;
    template<class T> Result<std::shared_ptr<T>,DependencyError> dependency(std::string name={}) const {
        if(!scope_) return std::unexpected(DependencyError{DependencyErrorCode::missing,dependency_detail::key<T>(std::move(name))});
        return scope_->resolve<T>(std::move(name));
    }
    std::optional<std::string_view> path_param(std::string_view) const&& = delete;
    std::optional<std::string_view> query_param(std::string_view) const&& = delete;
    std::optional<std::string_view> header(std::string_view) const&& = delete;
private:
    cx::http::Request request_;
    cx::http::RouteParams params_;
    cx::http::Query query_;
    cx::http::Cookies cookies_;
    std::unique_ptr<DependencyScope> scope_;
};

using Handler = std::function<cx::http::Response(const RequestContext&)>;

enum class AppErrorCode { invalid_metadata, duplicate_operation, route, empty_handler };
struct AppError {
    AppErrorCode code;
    std::string detail;
    std::optional<cx::http::RouteError> route_error;
};

class App {
public:
    explicit App(cx::http::RouterOptions options = {});
    std::expected<void, AppError> add(RouteSpec spec, Handler handler);
    Result<void,cx::http::MiddlewareError> use(cx::http::Middleware middleware) { return pipeline_.use(std::move(middleware)); }
    cx::http::Response dispatch(const cx::http::Request& request) const;
    DependencyRegistry& dependencies() noexcept { return *dependencies_; }
    LifespanRegistry& lifespan() noexcept { return lifespan_; }
    const LifespanRegistry& lifespan() const noexcept { return lifespan_; }
    const std::vector<RouteSpec>& routes() const& noexcept { return routes_; }
    const std::vector<RouteSpec>& routes() const&& = delete;
    // The returned handler borrows this App. Keep it alive while serving.
    cx::http::Handler handler() const&;
    cx::http::Handler handler() const&& = delete;
private:
    cx::http::Router router_;
    cx::http::Pipeline pipeline_;
    std::shared_ptr<DependencyRegistry> dependencies_=std::make_shared<DependencyRegistry>();
    std::vector<RouteSpec> routes_;
    LifespanRegistry lifespan_;
};

} // namespace cx::api
