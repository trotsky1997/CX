// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <cx/api/app.hpp>
#include <cx/api/errors.hpp>
#include <cx/api/parameters.hpp>
#include <cx/api/response_models.hpp>
#include <cx/http/model.hpp>
#include <cx/http/problem.hpp>
#include <cx/api/model_problem_fields.hpp>
#include <cx/http/query.hpp>
#include <cx/model.hpp>

#include <algorithm>
#include <concepts>
#include <expected>
#include <functional>
#include <memory>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>

namespace cx::api {

namespace typed_detail {

template<class Error>
std::string issue_code(const Error& error) {
    if constexpr (requires { std::string_view(error.code); })
        return std::string(std::string_view(error.code));
    else
        return "validation";
}

template<class Error>
std::string issue_message(const Error& error) {
    if constexpr (requires { std::string_view(error.message); })
        return std::string(std::string_view(error.message));
    else
        return "Invalid value";
}

template<class Error>
cx::http::ProblemFieldError field_error(const Error& error) {
    cx::http::ProblemFieldError result;
    if constexpr (requires { std::string_view(error.path); })
        result.path = std::string_view(error.path);
    result.code = issue_code(error);
    result.message = issue_message(error);
    return result;
}

inline cx::http::Response problem_response(const cx::http::Problem& problem) {
    auto response = cx::http::build_problem_response(problem);
    if (response) return std::move(*response);
    return internal_error_response();
}

inline cx::http::Response internal_error() {
    return internal_error_response();
}

inline cx::http::Response input_error(const cx::http::JsonError& error) {
    cx::http::Problem problem;
    switch (error.kind()) {
    case cx::http::JsonErrorCode::media_type:
        problem.status = 415;
        problem.title = "Unsupported Media Type";
        break;
    case cx::http::JsonErrorCode::size_limit:
        problem.status = 413;
        problem.title = "Content Too Large";
        break;
    case cx::http::JsonErrorCode::validation:
        problem.status = 422;
        problem.title = "Unprocessable Content";
        if (const auto* validation = error.validation_error())
            detail::append_model_validation(problem,*validation,"body");
        break;
    case cx::http::JsonErrorCode::header:
        return internal_error();
    }
    return problem_response(problem);
}

} // namespace typed_detail

// The callable may take (In), (In, Context&) or (Context&, In).
// Explicit HTTP errors carry public response data. Other failures are private.
template<class In, class Out, class Context, class F>
[[nodiscard]] cx::http::Response invoke_typed(
    Context& context, F& callable, unsigned status = 200,
    cx::http::JsonOptions options = {}) {
    try {
        auto input = cx::http::decode_json<In>(context.request(), options);
        if (!input) return typed_detail::input_error(input.error());
        Out output = [&]() -> Out {
            if constexpr (std::is_invocable_r_v<Out, F&, In, Context&>)
                return std::invoke(callable, std::move(*input), context);
            else if constexpr (std::is_invocable_r_v<Out, F&, Context&, In>)
                return std::invoke(callable, context, std::move(*input));
            else
                return std::invoke(callable, std::move(*input));
        }();
        auto response = cx::http::json_response(output, status, options);
        if (!response) return typed_detail::internal_error();
        return std::move(*response);
    } catch (const HttpError& error) {
        return http_error_response(error);
    } catch (...) {
        return typed_detail::internal_error();
    }
}

/// Declare request body metadata using the model codec's schema.
template<class In>
void request_body_model(RouteSpec& spec, bool required = true,
                        std::string media_type = "application/json",
                        cx::http::JsonOptions options = {}) {
    spec.request_body = BodySpec{std::move(media_type), cx::model::schema<In>(options.model), required};
}

// Route metadata is supplied by the caller. Replace its JSON body and add the
// success response schema using the same descriptors as the runtime codec.
template<class In, class Out, class Application, class F>
std::expected<void,AppError> add_typed(Application& app, RouteSpec spec, F&& callable,
               unsigned status = 200, cx::http::JsonOptions options = {}) {
    request_body_model<In>(spec, true, "application/json", options);
    BodySpec response_body{"application/json",cx::model::schema<Out>(options.model),true};
    const std::pair<unsigned,const char*> errors[] = {
        {400,"Bad Request"}, {413,"Content Too Large"}, {415,"Unsupported Media Type"},
        {422,"Unprocessable Content"}, {500,"Internal Server Error"}
    };
    for (const auto& [code,description] : errors) {
        if (code != status && std::none_of(spec.responses.begin(),spec.responses.end(),[&](const auto& item){return item.status==code;}))
            spec.responses.push_back({code,description,BodySpec{"application/problem+json",parameter_problem_schema(),true}});
    }
    auto response=std::find_if(spec.responses.begin(),spec.responses.end(),[&](const auto& item){return item.status==status;});
    auto description = response == spec.responses.end() ? std::string("Success") : response->description;
    declare_response_model(spec, status, std::move(description), std::move(response_body));
    auto handler = [fn = std::make_shared<std::decay_t<F>>(std::forward<F>(callable)),
                    status, options](const RequestContext& context) -> cx::http::Response {
        return invoke_typed<In, Out>(context, *fn, status, options);
    };
    return app.add(std::move(spec), std::move(handler));
}

} // namespace cx::api
