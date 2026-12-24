// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <cx/api/typed.hpp>

#include <concepts>
#include <expected>
#include <functional>
#include <memory>
#include <string>
#include <type_traits>
#include <utility>
#include <vector>

namespace cx::api {

/// A user-defined validation issue. Paths and codes are passed through unchanged.
struct ModelIssue {
    std::string path;
    std::string code;
    std::string message;
};

using ModelIssues = std::vector<ModelIssue>;

/// Construct the public problem returned for cross-field validation failures.
[[nodiscard]] cx::http::Problem model_validation_problem(const ModelIssues& issues);

/// Validate an already decoded model. Validators report every applicable issue
/// through the supplied collection and must leave the input unchanged.
template<class In, class Validator>
[[nodiscard]] ModelIssues validate_model(const In& input, Validator& validator) {
    static_assert(std::same_as<std::invoke_result_t<Validator&, const In&, ModelIssues&>, void>,
                  "A model validator must return void and report issues explicitly");
    ModelIssues issues;
    std::invoke(validator, input, issues);
    return issues;
}

/// Register a typed JSON handler with additional cross-field validation.
/// The validator runs only after successful decoding. The handler runs only
/// when the validator reports no issues. Both callables may be move-only.
/// The handler accepts the same argument forms as add_typed.
template<class In, class Out, class Application, class Validator, class F>
[[nodiscard]] std::expected<void, AppError> add_validated_typed(
    Application& app, RouteSpec spec, Validator&& validator, F&& callable,
    unsigned status = 200, cx::http::JsonOptions options = {}) {
    auto handler = [check = std::forward<Validator>(validator),
                    fn = std::forward<F>(callable)]
                   (In input, const RequestContext& context) mutable -> Out {
        auto issues = validate_model(input, check);
        if (!issues.empty()) throw HttpError(model_validation_problem(issues));

        if constexpr (std::is_invocable_r_v<Out, decltype(fn)&, In, const RequestContext&>)
            return std::invoke(fn, std::move(input), context);
        else if constexpr (std::is_invocable_r_v<Out, decltype(fn)&, const RequestContext&, In>)
            return std::invoke(fn, context, std::move(input));
        else
            return std::invoke(fn, std::move(input));
    };
    return add_typed<In, Out>(app, std::move(spec), std::move(handler), status, options);
}

} // namespace cx::api
