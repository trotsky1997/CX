// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <cx/api/negotiate_response.hpp>
#include <cx/api/response_models.hpp>

#include <functional>
#include <memory>
#include <type_traits>
#include <utility>
#include <vector>

namespace cx::api {

// A typed representation owns its schema and a producer for that model.
// The registration status is also passed to the JSON encoder.
struct TypedResponseRepresentation {
    BodySpec body;
    std::function<cx::http::Response(const RequestContext&, unsigned)> produce;
};

template<class Out, class F>
TypedResponseRepresentation typed_response_representation(
    F&& callable, std::string media_type = "application/json",
    cx::http::JsonOptions options = {}) {
    RouteSpec metadata;
    response_model<Out>(metadata, 200, "OK", std::move(media_type), options);
    auto body = std::move(*metadata.responses.front().body);
    auto fn = std::make_shared<std::decay_t<F>>(std::forward<F>(callable));
    auto produce = [fn = std::move(fn), options](const RequestContext& context,
                                                 unsigned status) -> cx::http::Response {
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
    return {std::move(body), std::move(produce)};
}

// Register typed JSON-encoded representations. Accept selection, error responses,
// Content-Type and Vary are handled by the existing negotiation registration.
std::expected<void, AppError> add_typed_negotiated_response(
    App& app, RouteSpec route, std::vector<TypedResponseRepresentation> representations,
    unsigned status = 200, std::string description = "OK",
    cx::http::NegotiationOptions options = {});

} // namespace cx::api
