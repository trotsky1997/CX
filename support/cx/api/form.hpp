// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <cx/api/app.hpp>
#include <cx/api/errors.hpp>
#include <cx/api/parameters.hpp>
#include <cx/http/form_model.hpp>
#include <cx/http/model.hpp>
#include <cx/http/problem.hpp>
#include <cx/api/model_problem_fields.hpp>
#include <cx/model.hpp>

#include <algorithm>
#include <expected>
#include <functional>
#include <memory>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>

namespace cx::api {

namespace form_detail {

inline cx::http::Response problem_response(const cx::http::Problem& problem) {
    auto response = cx::http::build_problem_response(problem);
    if (response) return std::move(*response);
    return internal_error_response();
}

inline cx::http::Response input_error(const cx::http::FormModelError& error) {
    cx::http::Problem problem;
    switch (error.kind()) {
    case cx::http::FormModelErrorCode::header:
        problem.status = 400;
        problem.title = "Bad Request";
        break;
    case cx::http::FormModelErrorCode::media_type:
        problem.status = 415;
        problem.title = "Unsupported Media Type";
        break;
    case cx::http::FormModelErrorCode::size_limit:
        problem.status = 413;
        problem.title = "Content Too Large";
        break;
    case cx::http::FormModelErrorCode::query:
        problem.status = 400;
        problem.title = "Bad Request";
        break;
    case cx::http::FormModelErrorCode::validation:
        problem.status = 422;
        problem.title = "Unprocessable Content";
        if (const auto* validation = error.validation_error())
            detail::append_model_validation(problem,*validation,"form");
        break;
    }
    if (problem.errors.empty()) {
        problem.errors.push_back({"body", std::string(error.code()), cx::http::describe(error)});
    }
    return problem_response(problem);
}

inline cx::http::Response internal_error() {
    return internal_error_response();
}

} // namespace form_detail

// The callable may take (In), (In, Context&) or (Context&, In).
template<class In, class Out, class Context, class F>
[[nodiscard]] cx::http::Response invoke_form(
    Context& context, F& callable, unsigned status = 200,
    cx::http::FormModelOptions options = {}) {
    try {
        auto input = cx::http::decode_form_model<In>(context.request(), options);
        if (!input) return form_detail::input_error(input.error());
        Out output = [&]() -> Out {
            if constexpr (std::is_invocable_r_v<Out, F&, In, Context&>)
                return std::invoke(callable, std::move(*input), context);
            else if constexpr (std::is_invocable_r_v<Out, F&, Context&, In>)
                return std::invoke(callable, context, std::move(*input));
            else
                return std::invoke(callable, std::move(*input));
        }();
        cx::http::JsonOptions json_options;
        json_options.max_bytes = options.max_json_bytes;
        json_options.model = options.model;
        auto response = cx::http::json_response(output, status, json_options);
        if (!response) return form_detail::internal_error();
        return std::move(*response);
    } catch (const HttpError& error) {
        return http_error_response(error);
    } catch (...) {
        return form_detail::internal_error();
    }
}

// Route metadata is supplied by the caller. The request body and success
// response schemas use the same cx-model descriptors as their runtime codecs.
template<class In, class Out, class Application, class F>
std::expected<void, AppError> add_form(
    Application& app, RouteSpec spec, F&& callable, unsigned status = 200,
    cx::http::FormModelOptions options = {}) {
    spec.request_body = BodySpec{
        std::string(cx::http::kFormUrlEncodedMediaType),
        cx::model::schema<In>(options.model), true};
    BodySpec response_body{"application/json", cx::model::schema<Out>(options.model), true};
    const std::pair<unsigned, const char*> errors[] = {
        {400, "Bad Request"}, {413, "Content Too Large"},
        {415, "Unsupported Media Type"}, {422, "Unprocessable Content"},
        {500, "Internal Server Error"}
    };
    for (const auto& [code, description] : errors) {
        if (code != status && std::none_of(spec.responses.begin(), spec.responses.end(),
                [&](const auto& item) { return item.status == code; })) {
            spec.responses.push_back({code, description,
                BodySpec{"application/problem+json", parameter_problem_schema(), true}});
        }
    }
    auto response = std::find_if(spec.responses.begin(), spec.responses.end(),
        [&](const auto& item) { return item.status == status; });
    if (response == spec.responses.end())
        spec.responses.push_back({status, "Success", std::move(response_body)});
    else
        response->body = std::move(response_body);

    auto handler = [fn = std::make_shared<std::decay_t<F>>(std::forward<F>(callable)),
                    status, options](const RequestContext& context) -> cx::http::Response {
        return invoke_form<In, Out>(context, *fn, status, options);
    };
    return app.add(std::move(spec), std::move(handler));
}

} // namespace cx::api
