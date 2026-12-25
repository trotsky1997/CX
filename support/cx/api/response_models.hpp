// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <cx/api/app.hpp>
#include <cx/api/errors.hpp>
#include <cx/http/model.hpp>
#include <cx/model.hpp>

#include <expected>
#include <functional>
#include <memory>
#include <string>
#include <type_traits>
#include <utility>

namespace cx::api {

/// Insert or update the representation for a status and media type.
/// Bare media type names are matched case-insensitively; parameterized names
/// are matched exactly. Other representations and response headers are preserved.
void declare_response_model(RouteSpec& route, unsigned status,
                            std::string description, BodySpec body);

/// Declare a response without body metadata, replacing any earlier
/// representations of this status but preserving its response headers.
void declare_empty_response(RouteSpec& route, unsigned status, std::string description);

inline void no_content_response(RouteSpec& route) {
    declare_empty_response(route, 204, "No Content");
}

/// Insert or update a header on an already declared status. Header names
/// are case-insensitive. Returns false without modifying the route if the
/// status does not exist; ordinary App metadata validation still applies.
[[nodiscard]] bool declare_response_header(RouteSpec& route, unsigned status,
                                           ResponseHeaderSpec header);

template<class T>
[[nodiscard]] bool response_header_model(RouteSpec& route, unsigned status,
                                         std::string name, bool required = false,
                                         std::string description = {},
                                         cx::http::JsonOptions options = {}) {
    return declare_response_header(route, status,
        ResponseHeaderSpec{std::move(name), required, cx::model::schema<T>(options.model),
                           std::move(description)});
}

/// Declare a response using the model codec's schema.
template<class Out>
void response_model(RouteSpec& route, unsigned status = 200,
                    std::string description = "OK",
                    std::string media_type = "application/json",
                    cx::http::JsonOptions options = {}) {
    declare_response_model(route, status, std::move(description),
        BodySpec{std::move(media_type), cx::model::schema<Out>(options.model), true});
}

template<class Out>
void success_response_model(RouteSpec& route, cx::http::JsonOptions options = {}) {
    response_model<Out>(route, 200, "OK", "application/json", options);
}

template<class Out>
void created_response_model(RouteSpec& route, cx::http::JsonOptions options = {}) {
    response_model<Out>(route, 201, "Created", "application/json", options);
}

/// Register a JSON-producing handler with matching response metadata.
/// The callable accepts const RequestContext& or no arguments and returns Out.
template<class Out, class F>
std::expected<void, AppError> add_response_model(
    App& app, RouteSpec route, F&& callable, unsigned status = 200,
    std::string description = "OK", cx::http::JsonOptions options = {}) {
    response_model<Out>(route, status, std::move(description), "application/json", options);
    auto handler = [fn = std::make_shared<std::decay_t<F>>(std::forward<F>(callable)),
                    status, options](const RequestContext& context) -> cx::http::Response {
        try {
            Out output = [&]() -> Out {
                if constexpr (std::is_invocable_r_v<Out, std::decay_t<F>&, const RequestContext&>)
                    return std::invoke(*fn, context);
                else
                    return std::invoke(*fn);
            }();
            auto response = cx::http::json_response(output, status, options);
            if (!response) return internal_error_response();
            return std::move(*response);
        } catch (const HttpError& error) {
            return http_error_response(error);
        } catch (...) {
            return internal_error_response();
        }
    };
    return app.add(std::move(route), std::move(handler));
}

} // namespace cx::api
