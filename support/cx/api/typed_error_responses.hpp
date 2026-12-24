// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <cx/api/app.hpp>
#include <cx/api/errors.hpp>
#include <cx/api/typed.hpp>
#include <cx/http/problem.hpp>
#include <cx/model.hpp>

#include <algorithm>
#include <concepts>
#include <cstddef>
#include <expected>
#include <functional>
#include <initializer_list>
#include <memory>
#include <optional>
#include <ranges>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <vector>

namespace cx::api {

// Explicit mapping target for an application error enum value.
struct ErrorProblemSpec {
    unsigned status = 500;
    std::string_view title{};
    std::string_view detail{};
    std::string_view type = "about:blank";
};

// Specialize for an application error enum to provide:
//   static ErrorProblemSpec describe(ErrorEnum code) noexcept;
template<class ErrorEnum>
struct ErrorProblemTraits;

template<class ErrorEnum>
concept MappedErrorEnum =
    std::is_enum_v<ErrorEnum> &&
    requires(ErrorEnum code) {
        { ErrorProblemTraits<ErrorEnum>::describe(code) } -> std::convertible_to<ErrorProblemSpec>;
    };

// Specialize for a typed model extension to project its data onto cx::http::Problem.
//   static void apply(const Extension& ext, cx::http::Problem& problem);
// or:
//   static bool apply(const Extension& ext, cx::http::Problem& problem);
template<class Extension>
struct ProblemExtensionTraits;

template<class Extension>
concept TraitProblemExtension =
    !std::is_void_v<Extension> &&
    requires(const Extension& ext, cx::http::Problem& problem) {
        ProblemExtensionTraits<std::remove_cvref_t<Extension>>::apply(ext, problem);
    };

template<class Extension>
concept MethodProblemExtension =
    !std::is_void_v<Extension> &&
    requires(const Extension& ext, cx::http::Problem& problem) {
        ext.apply_to_problem(problem);
    };

template<class Extension>
concept FieldErrorRangeExtension =
    !std::is_void_v<Extension> &&
    std::ranges::input_range<const Extension> &&
    std::convertible_to<std::ranges::range_reference_t<const Extension>, cx::http::ProblemFieldError>;

template<class Extension>
concept BaseProblemExtension =
    std::same_as<std::remove_cvref_t<Extension>, cx::http::ProblemFieldError> ||
    TraitProblemExtension<Extension> ||
    MethodProblemExtension<Extension> ||
    FieldErrorRangeExtension<Extension>;

template<class Extension>
struct IsOptionalProblemExtension : std::false_type {};

template<class Inner>
    requires (!std::is_void_v<Inner> && BaseProblemExtension<Inner>)
struct IsOptionalProblemExtension<std::optional<Inner>> : std::true_type {};

template<class Extension>
concept SupportedProblemExtension =
    std::is_void_v<Extension> ||
    BaseProblemExtension<Extension> ||
    IsOptionalProblemExtension<std::remove_cvref_t<Extension>>::value;

// Runtime lookup table mapping explicit application error enums to Problem metadata.
template<class ErrorEnum>
    requires std::is_enum_v<ErrorEnum>
class ErrorProblemMap {
    struct OwnedMetadata {
        std::string title, detail, type;
    };
public:
    struct Entry {
        ErrorEnum code;
        ErrorProblemSpec spec;
        // Copies of the map retain the storage behind spec's string views.
        std::shared_ptr<const OwnedMetadata> storage{};
    };

    ErrorProblemMap() = default;

    ErrorProblemMap(std::initializer_list<Entry> entries) {
        entries_.reserve(entries.size());
        for (const auto& entry : entries) {
            insert_or_assign(entry.code, entry.spec);
        }
    }

    ErrorProblemMap& map(ErrorEnum code, ErrorProblemSpec spec) {
        insert_or_assign(code, spec);
        return *this;
    }

    [[nodiscard]] std::optional<ErrorProblemSpec> find(ErrorEnum code) const noexcept {
        for (const auto& entry : entries_) {
            if (entry.code == code) {
                return entry.spec;
            }
        }
        return std::nullopt;
    }

    [[nodiscard]] const std::vector<Entry>& entries() const& noexcept { return entries_; }
    const std::vector<Entry>& entries() const&& = delete;

private:
    void insert_or_assign(ErrorEnum code, ErrorProblemSpec spec) {
        auto owned = std::make_shared<const OwnedMetadata>(
            OwnedMetadata{std::string(spec.title), std::string(spec.detail), std::string(spec.type)});
        Entry value{code, {spec.status, owned->title, owned->detail, owned->type}, owned};
        for (auto& entry : entries_) {
            if (entry.code == code) {
                entry = std::move(value);
                return;
            }
        }
        entries_.push_back(std::move(value));
    }

    std::vector<Entry> entries_;
};

// Type-safe application problem payload carrying an explicit error enum,
// optional per-site detail/instance/field-errors/headers, and an optional typed extension.
template<class ErrorEnum, class Extension = void>
    requires std::is_enum_v<ErrorEnum> && SupportedProblemExtension<Extension>
struct TypedProblem {
    ErrorEnum code{};
    std::optional<std::string> detail{};
    std::string instance{};
    std::vector<cx::http::ProblemFieldError> errors{};
    std::vector<cx::http::Header> headers{};
    Extension extension{};
};

template<class ErrorEnum>
    requires std::is_enum_v<ErrorEnum>
struct TypedProblem<ErrorEnum, void> {
    ErrorEnum code{};
    std::optional<std::string> detail{};
    std::string instance{};
    std::vector<cx::http::ProblemFieldError> errors{};
    std::vector<cx::http::Header> headers{};
};

namespace problem_detail {

inline constexpr std::size_t kMaxProblemErrors = 64;

[[nodiscard]] inline bool is_valid_error_spec(const ErrorProblemSpec& spec) noexcept {
    return spec.status >= 400 && spec.status <= 599 && !spec.title.empty();
}

template<class Extension>
[[nodiscard]] bool apply_base_extension(const Extension& extension, cx::http::Problem& problem) {
    if constexpr (std::same_as<std::remove_cvref_t<Extension>, cx::http::ProblemFieldError>) {
        if (problem.errors.size() >= kMaxProblemErrors) {
            return false;
        }
        problem.errors.push_back(extension);
        return true;
    } else if constexpr (TraitProblemExtension<Extension>) {
        using Traits = ProblemExtensionTraits<std::remove_cvref_t<Extension>>;
        if constexpr (std::same_as<decltype(Traits::apply(extension, problem)), bool>) {
            return Traits::apply(extension, problem);
        } else {
            Traits::apply(extension, problem);
            return true;
        }
    } else if constexpr (MethodProblemExtension<Extension>) {
        if constexpr (std::same_as<decltype(extension.apply_to_problem(problem)), bool>) {
            return extension.apply_to_problem(problem);
        } else {
            extension.apply_to_problem(problem);
            return true;
        }
    } else if constexpr (FieldErrorRangeExtension<Extension>) {
        auto appended = cx::http::append_model_errors_bounded(
            problem,
            extension,
            [](const auto& item) -> cx::http::ProblemFieldError { return item; },
            kMaxProblemErrors);
        return static_cast<bool>(appended);
    } else {
        return false;
    }
}

template<class Extension>
[[nodiscard]] bool apply_extension(const Extension& extension, cx::http::Problem& problem) {
    if constexpr (IsOptionalProblemExtension<std::remove_cvref_t<Extension>>::value) {
        if (!extension.has_value()) {
            return true;
        }
        return apply_base_extension(*extension, problem);
    } else {
        return apply_base_extension(extension, problem);
    }
}

template<class ErrorEnum, class Extension>
[[nodiscard]] std::optional<cx::http::Problem> assemble_problem(
    const ErrorProblemSpec& spec,
    const TypedProblem<ErrorEnum, Extension>& typed) {
    if (!is_valid_error_spec(spec)) {
        return std::nullopt;
    }
    if (typed.errors.size() > kMaxProblemErrors) {
        return std::nullopt;
    }

    cx::http::Problem problem;
    problem.type = spec.type.empty() ? std::string("about:blank") : std::string(spec.type);
    problem.title = std::string(spec.title);
    problem.status = spec.status;
    problem.detail = typed.detail.has_value() ? *typed.detail : std::string(spec.detail);
    problem.instance = typed.instance;
    problem.errors = typed.errors;

    if constexpr (!std::is_void_v<Extension>) {
        if (!apply_extension(typed.extension, problem)) {
            return std::nullopt;
        }
    }

    if (problem.status < 400 || problem.status > 599 ||
        problem.title.empty() ||
        problem.errors.size() > kMaxProblemErrors) {
        return std::nullopt;
    }
    return problem;
}

[[nodiscard]] inline cx::http::Response render_problem(
    std::optional<cx::http::Problem> problem,
    std::vector<cx::http::Header> headers) {
    if (!problem) {
        return internal_error_response();
    }
    HttpError error(std::move(*problem), std::move(headers));
    return http_error_response(error);
}

inline void append_problem_response_spec(RouteSpec& spec, unsigned status, std::string_view title) {
    if (status < 400 || status > 599 || title.empty()) {
        return;
    }
    const bool exists = std::any_of(
        spec.responses.begin(),
        spec.responses.end(),
        [status](const ResponseSpec& item) { return item.status == status; });
    if (!exists) {
        spec.responses.push_back(ResponseSpec{
            status,
            std::string(title),
            BodySpec{std::string(cx::http::kProblemMediaType), http_problem_schema(), true},
            {},
            {},
        });
    }
}

template<class T>
struct expected_traits : std::false_type {};

template<class Value, class Error>
struct expected_traits<std::expected<Value, Error>> : std::true_type {
    using value_type = Value;
    using error_type = Error;
};

template<class T>
struct typed_problem_traits : std::false_type {};

template<class ErrorEnum, class Extension>
struct typed_problem_traits<TypedProblem<ErrorEnum, Extension>> : std::true_type {
    using enum_type = ErrorEnum;
    using extension_type = Extension;
};

template<class F>
decltype(auto) invoke_with_context(F& fn, const RequestContext& context) {
    if constexpr (std::is_invocable_v<F&, const RequestContext&>) {
        return std::invoke(fn, context);
    } else {
        return std::invoke(fn);
    }
}

template<class F>
using handler_return_t = std::remove_cvref_t<decltype(
    invoke_with_context(std::declval<std::decay_t<F>&>(), std::declval<const RequestContext&>())
)>;

template<class Error>
consteval bool is_supported_handler_error() noexcept {
    if constexpr (std::is_enum_v<Error>) {
        return true;
    } else if constexpr (typed_problem_traits<Error>::value) {
        return true;
    } else {
        return false;
    }
}

template<class Error>
struct handler_error_enum {
    using type = Error;
};

template<class ErrorEnum, class Extension>
struct handler_error_enum<TypedProblem<ErrorEnum, Extension>> {
    using type = ErrorEnum;
};

template<class Error>
using handler_error_enum_t = typename handler_error_enum<Error>::type;

template<class F>
concept ProblemReturningCallable =
    (std::is_invocable_v<std::decay_t<F>&, const RequestContext&> ||
     std::is_invocable_v<std::decay_t<F>&>) &&
    expected_traits<handler_return_t<F>>::value &&
    (!std::is_void_v<typename expected_traits<handler_return_t<F>>::value_type>) &&
    is_supported_handler_error<typename expected_traits<handler_return_t<F>>::error_type>();

} // namespace problem_detail

template<class ErrorEnum>
    requires std::is_enum_v<ErrorEnum>
[[nodiscard]] TypedProblem<ErrorEnum> make_typed_problem(
    ErrorEnum code,
    std::optional<std::string> detail = std::nullopt,
    std::string instance = {},
    std::vector<cx::http::ProblemFieldError> errors = {},
    std::vector<cx::http::Header> headers = {}) {
    return TypedProblem<ErrorEnum>{
        code,
        std::move(detail),
        std::move(instance),
        std::move(errors),
        std::move(headers),
    };
}

template<class ErrorEnum, class Extension>
    requires std::is_enum_v<ErrorEnum> &&
             (!std::is_void_v<std::decay_t<Extension>>) &&
             (!std::same_as<std::decay_t<Extension>, std::optional<std::string>>) &&
             SupportedProblemExtension<std::decay_t<Extension>>
[[nodiscard]] TypedProblem<ErrorEnum, std::decay_t<Extension>> make_typed_problem(
    ErrorEnum code,
    Extension&& extension,
    std::optional<std::string> detail = std::nullopt,
    std::string instance = {},
    std::vector<cx::http::ProblemFieldError> errors = {},
    std::vector<cx::http::Header> headers = {}) {
    return TypedProblem<ErrorEnum, std::decay_t<Extension>>{
        code,
        std::move(detail),
        std::move(instance),
        std::move(errors),
        std::move(headers),
        std::forward<Extension>(extension),
    };
}

template<MappedErrorEnum ErrorEnum, class Extension>
[[nodiscard]] std::optional<cx::http::Problem> to_problem(
    const TypedProblem<ErrorEnum, Extension>& typed) {
    const auto spec = ErrorProblemTraits<ErrorEnum>::describe(typed.code);
    return problem_detail::assemble_problem(spec, typed);
}

template<class ErrorEnum, class Extension>
    requires std::is_enum_v<ErrorEnum>
[[nodiscard]] std::optional<cx::http::Problem> to_problem(
    const ErrorProblemMap<ErrorEnum>& map,
    const TypedProblem<ErrorEnum, Extension>& typed) {
    const auto spec = map.find(typed.code);
    if (!spec) {
        return std::nullopt;
    }
    return problem_detail::assemble_problem(*spec, typed);
}

template<MappedErrorEnum ErrorEnum, class Extension>
[[nodiscard]] std::optional<HttpError> to_http_error(
    const TypedProblem<ErrorEnum, Extension>& typed) {
    auto problem = to_problem(typed);
    if (!problem) {
        return std::nullopt;
    }
    return HttpError(std::move(*problem), typed.headers);
}

template<class ErrorEnum, class Extension>
    requires std::is_enum_v<ErrorEnum>
[[nodiscard]] std::optional<HttpError> to_http_error(
    const ErrorProblemMap<ErrorEnum>& map,
    const TypedProblem<ErrorEnum, Extension>& typed) {
    auto problem = to_problem(map, typed);
    if (!problem) {
        return std::nullopt;
    }
    return HttpError(std::move(*problem), typed.headers);
}

template<MappedErrorEnum ErrorEnum, class Extension>
[[nodiscard]] cx::http::Response problem_response(
    const TypedProblem<ErrorEnum, Extension>& typed) {
    return problem_detail::render_problem(to_problem(typed), typed.headers);
}

template<class ErrorEnum, class Extension>
    requires std::is_enum_v<ErrorEnum>
[[nodiscard]] cx::http::Response problem_response(
    const ErrorProblemMap<ErrorEnum>& map,
    const TypedProblem<ErrorEnum, Extension>& typed) {
    return problem_detail::render_problem(to_problem(map, typed), typed.headers);
}

template<MappedErrorEnum ErrorEnum>
[[nodiscard]] cx::http::Response problem_response(
    ErrorEnum code,
    std::optional<std::string> detail = std::nullopt,
    std::string instance = {},
    std::vector<cx::http::Header> headers = {}) {
    return problem_response(TypedProblem<ErrorEnum>{
        code,
        std::move(detail),
        std::move(instance),
        {},
        std::move(headers),
    });
}

template<class ErrorEnum>
    requires std::is_enum_v<ErrorEnum>
[[nodiscard]] cx::http::Response problem_response(
    const ErrorProblemMap<ErrorEnum>& map,
    ErrorEnum code,
    std::optional<std::string> detail = std::nullopt,
    std::string instance = {},
    std::vector<cx::http::Header> headers = {}) {
    return problem_response(map, TypedProblem<ErrorEnum>{
        code,
        std::move(detail),
        std::move(instance),
        {},
        std::move(headers),
    });
}

template<MappedErrorEnum ErrorEnum>
void register_problem_responses(
    RouteSpec& spec,
    std::initializer_list<ErrorEnum> declared_errors,
    bool include_internal_error = true) {
    for (const ErrorEnum code : declared_errors) {
        const auto mapped = ErrorProblemTraits<ErrorEnum>::describe(code);
        problem_detail::append_problem_response_spec(spec, mapped.status, mapped.title);
    }
    if (include_internal_error) {
        problem_detail::append_problem_response_spec(spec, 500, "Internal Server Error");
    }
}

template<class ErrorEnum>
    requires std::is_enum_v<ErrorEnum>
void register_problem_responses(
    RouteSpec& spec,
    const ErrorProblemMap<ErrorEnum>& map,
    bool include_internal_error = true) {
    for (const auto& entry : map.entries()) {
        problem_detail::append_problem_response_spec(spec, entry.spec.status, entry.spec.title);
    }
    if (include_internal_error) {
        problem_detail::append_problem_response_spec(spec, 500, "Internal Server Error");
    }
}

namespace problem_detail {

template<class ErrorEnum, class F>
[[nodiscard]] Handler build_problem_handler(
    std::shared_ptr<const ErrorProblemMap<ErrorEnum>> map,
    F&& callable,
    unsigned success_status,
    cx::http::JsonOptions json_options) {
    using Return = handler_return_t<F>;
    using Value = typename expected_traits<Return>::value_type;
    using Error = typename expected_traits<Return>::error_type;

    auto fn = std::make_shared<std::decay_t<F>>(std::forward<F>(callable));
    return [fn = std::move(fn), map = std::move(map), success_status, json_options](
               const RequestContext& context) -> cx::http::Response {
        try {
            auto result = invoke_with_context(*fn, context);
            if (result) {
                if constexpr (std::same_as<Value, cx::http::Response>) {
                    return std::move(*result);
                } else {
                    auto response = cx::http::json_response(*result, success_status, json_options);
                    if (!response) {
                        return internal_error_response();
                    }
                    return std::move(*response);
                }
            }

            if constexpr (std::is_enum_v<Error>) {
                if (map) {
                    return problem_response(*map, result.error());
                }
                if constexpr (MappedErrorEnum<ErrorEnum>) {
                    return problem_response(result.error());
                } else {
                    return internal_error_response();
                }
            } else {
                if (map) {
                    return problem_response(*map, result.error());
                }
                if constexpr (MappedErrorEnum<ErrorEnum>) {
                    return problem_response(result.error());
                } else {
                    return internal_error_response();
                }
            }
        } catch (const HttpError& error) {
            return http_error_response(error);
        } catch (...) {
            return internal_error_response();
        }
    };
}

template<class F>
void register_success_response(RouteSpec& spec, unsigned status, const cx::http::JsonOptions& options) {
    if (std::any_of(spec.responses.begin(), spec.responses.end(),
        [status](const auto& response) { return response.status == status; })) return;
    using Return = handler_return_t<F>;
    using Value = typename expected_traits<Return>::value_type;
    ResponseSpec response{status, "Success", std::nullopt};
    if constexpr (!std::same_as<Value, cx::http::Response>)
        response.body = BodySpec{"application/json", cx::model::schema<Value>(options.model), true};
    spec.responses.push_back(std::move(response));
}
} // namespace problem_detail

// Adapts a callable returning std::expected<ResponseOrModel, TypedProblemOrEnum> into a normal cx::api::Handler.
template<problem_detail::ProblemReturningCallable F>
    requires MappedErrorEnum<problem_detail::handler_error_enum_t<
        typename problem_detail::expected_traits<problem_detail::handler_return_t<F>>::error_type>>
[[nodiscard]] Handler wrap_problem_handler(
    F&& callable,
    unsigned success_status = 200,
    cx::http::JsonOptions json_options = {}) {
    using Error = typename problem_detail::expected_traits<problem_detail::handler_return_t<F>>::error_type;
    using ErrorEnum = problem_detail::handler_error_enum_t<Error>;
    return problem_detail::build_problem_handler<ErrorEnum>(
        nullptr, std::forward<F>(callable), success_status, std::move(json_options));
}

template<class ErrorEnum, problem_detail::ProblemReturningCallable F>
    requires std::same_as<
        ErrorEnum,
        problem_detail::handler_error_enum_t<
            typename problem_detail::expected_traits<problem_detail::handler_return_t<F>>::error_type>>
[[nodiscard]] Handler wrap_problem_handler(
    ErrorProblemMap<ErrorEnum> map,
    F&& callable,
    unsigned success_status = 200,
    cx::http::JsonOptions json_options = {}) {
    return problem_detail::build_problem_handler<ErrorEnum>(
        std::make_shared<const ErrorProblemMap<ErrorEnum>>(std::move(map)),
        std::forward<F>(callable),
        success_status,
        std::move(json_options));
}

template<MappedErrorEnum ErrorEnum, class Application, problem_detail::ProblemReturningCallable F>
    requires std::same_as<
        ErrorEnum,
        problem_detail::handler_error_enum_t<
            typename problem_detail::expected_traits<problem_detail::handler_return_t<F>>::error_type>>
[[nodiscard]] std::expected<void, AppError> add_problem_route(
    Application& app,
    RouteSpec spec,
    std::initializer_list<ErrorEnum> declared_errors,
    F&& callable,
    unsigned success_status = 200,
    cx::http::JsonOptions json_options = {}) {
    register_problem_responses(spec, declared_errors);
    problem_detail::register_success_response<F>(spec, success_status, json_options);
    return app.add(
        std::move(spec),
        wrap_problem_handler(std::forward<F>(callable), success_status, std::move(json_options)));
}

template<class ErrorEnum, class Application, problem_detail::ProblemReturningCallable F>
    requires std::same_as<
        ErrorEnum,
        problem_detail::handler_error_enum_t<
            typename problem_detail::expected_traits<problem_detail::handler_return_t<F>>::error_type>>
[[nodiscard]] std::expected<void, AppError> add_problem_route(
    Application& app,
    RouteSpec spec,
    ErrorProblemMap<ErrorEnum> map,
    F&& callable,
    unsigned success_status = 200,
    cx::http::JsonOptions json_options = {}) {
    register_problem_responses(spec, map);
    problem_detail::register_success_response<F>(spec, success_status, json_options);
    return app.add(
        std::move(spec),
        wrap_problem_handler(std::move(map), std::forward<F>(callable), success_status, std::move(json_options)));
}

} // namespace cx::api
