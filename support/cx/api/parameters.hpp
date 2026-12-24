// SPDX-License-Identifier: Apache-2.0
#pragma once
#include <cx/api/app.hpp>
#include <cx/api/errors.hpp>
#include <cx/http/problem.hpp>
#include <cx/http/query.hpp>
#include <cx/json.hpp>

#include <algorithm>
#include <charconv>
#include <cmath>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <functional>
#include <limits>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <system_error>
#include <tuple>
#include <type_traits>
#include <utility>
#include <vector>

namespace cx::api {
struct ParameterError {
    std::string location;
    std::string name;
    std::string code;
    std::string message;
    std::optional<std::size_t> offset;
};
using ParameterErrors = std::vector<ParameterError>;

[[nodiscard]] inline std::string_view parameter_location_name(ParameterLocation location) noexcept {
    switch (location) {
    case ParameterLocation::path: return "path";
    case ParameterLocation::query: return "query";
    case ParameterLocation::header: return "header";
    case ParameterLocation::cookie: return "cookie";
    }
    return "unknown";
}
namespace parameter_detail {
template<class T> struct optional_value { static constexpr bool optional = false; using type = T; };
template<class T> struct optional_value<std::optional<T>> { static constexpr bool optional = true; using type = T; };
template<class T> using scalar_type = typename optional_value<T>::type;
template<class T> inline constexpr bool supported_scalar =
    std::same_as<T, std::string> || std::same_as<T, bool> ||
    (std::integral<T> && sizeof(T) <= 8) || std::floating_point<T>;
template<class T> inline constexpr bool supported = supported_scalar<scalar_type<T>>;
inline ParameterError failure(ParameterLocation location, std::string_view name,
    std::string code, std::string message, std::optional<std::size_t> offset = {}) {
    return {std::string(parameter_location_name(location)), std::string(name),
            std::move(code), std::move(message), offset};
}
inline bool same_name(ParameterLocation location, std::string_view a, std::string_view b) {
    if (a.size() != b.size()) return false;
    for (std::size_t i = 0; i < a.size(); ++i) {
        const auto fold = [location](char c) {
            return location == ParameterLocation::header && c >= 'A' && c <= 'Z'
                ? static_cast<char>(c + ('a' - 'A')) : c;
        };
        if (fold(a[i]) != fold(b[i])) return false;
    }
    return true;
}
} // namespace parameter_detail

// The legacy raw-value parser accepts an already decoded value. Optional means
// absence only: an empty or malformed present value never becomes nullopt.
template<class T>
[[nodiscard]] std::expected<T, ParameterError> parse_parameter(
    std::optional<std::string_view> value, std::string_view location, std::string_view name) {
    static_assert(parameter_detail::supported<T>, "Parameter type must be string, bool, integer, floating point or optional of one scalar");
    auto fail = [&](std::string code, std::string message, std::optional<std::size_t> offset = {}) {
        return std::unexpected(ParameterError{std::string(location), std::string(name),
            std::move(code), std::move(message), offset});
    };
    if constexpr (parameter_detail::optional_value<T>::optional) {
        if (!value) return T{};
        auto parsed = parse_parameter<parameter_detail::scalar_type<T>>(value, location, name);
        if (!parsed) return std::unexpected(std::move(parsed.error()));
        return T{std::move(*parsed)};
    } else {
        if (!value) return fail("missing", "Parameter is required");
        const auto text = *value;
        if constexpr (std::same_as<T, std::string>) {
            return std::string(text);
        } else if constexpr (std::same_as<T, bool>) {
            if (text == "true") return true;
            if (text == "false") return false;
            return fail("invalid_boolean", "Expected true or false");
        } else if constexpr (std::integral<T>) {
            if (text.empty()) return fail("invalid_integer", "Expected a decimal integer", 0);
            using Number = std::conditional_t<std::is_signed_v<T>, std::int64_t, std::uint64_t>;
            Number number{};
            const auto parsed = std::from_chars(text.data(), text.data() + text.size(), number, 10);
            const auto offset = static_cast<std::size_t>(parsed.ptr - text.data());
            if (parsed.ec == std::errc::result_out_of_range)
                return fail("out_of_range", "Integer is outside the destination type's range", offset);
            if (parsed.ec != std::errc{} || offset != text.size())
                return fail("invalid_integer", "Expected a complete decimal integer", offset);
            if (number < static_cast<Number>(std::numeric_limits<T>::lowest()) ||
                number > static_cast<Number>(std::numeric_limits<T>::max()))
                return fail("out_of_range", "Integer is outside the destination type's range", offset);
            return static_cast<T>(number);
        } else if constexpr (std::floating_point<T>) {
            if (text.empty()) return fail("invalid_number", "Expected a decimal number", 0);
            T number{};
            const auto parsed = std::from_chars(text.data(), text.data() + text.size(), number, std::chars_format::general);
            const auto offset = static_cast<std::size_t>(parsed.ptr - text.data());
            if (parsed.ec == std::errc::result_out_of_range)
                return fail("out_of_range", "Number is outside the destination type's range", offset);
            if (parsed.ec != std::errc{} || offset != text.size())
                return fail("invalid_number", "Expected a complete decimal number", offset);
            if (!std::isfinite(number)) return fail("non_finite", "Expected a finite number", offset);
            return number;
        }
    }
}
template<class T>
[[nodiscard]] std::expected<T, ParameterError> path_parameter(
    std::string_view name, std::optional<std::string_view> value) {
    return parse_parameter<T>(value, "path", name);
}
template<class T>
[[nodiscard]] std::expected<T, ParameterError> query_parameter(
    const cx::http::Query& query, std::string_view name) {
    if (query.count(name) > 1)
        return std::unexpected(parameter_detail::failure(ParameterLocation::query, name,
            "duplicate", "Parameter must occur once"));
    const auto* entry = query.find_first(name);
    if (!entry) return parse_parameter<T>({}, "query", name);
    if (!entry->value)
        return std::unexpected(parameter_detail::failure(ParameterLocation::query, name,
            "missing_value", "Parameter requires a value"));
    return parse_parameter<T>(std::string_view(*entry->value), "query", name);
}

template<class T>
[[nodiscard]] std::expected<T, ParameterError> path_parameter(
    const RequestContext& context, std::string_view name) {
    const auto raw = context.path_param(name);
    if (!raw) return std::unexpected(parameter_detail::failure(ParameterLocation::path, name,
        "missing", "Path parameter is required"));
    cx::http::QueryOptions options;
    options.plus_as_space = false;
    auto decoded = cx::http::decode_component_utf8(*raw, options);
    if (!decoded) return std::unexpected(parameter_detail::failure(ParameterLocation::path, name,
        "invalid_encoding", "Path parameter must contain valid percent-encoded UTF-8"));
    return parse_parameter<T>(decoded->utf8(), "path", name);
}
template<class T>
[[nodiscard]] std::expected<T, ParameterError> query_parameter(
    const RequestContext& context, std::string_view name) {
    return query_parameter<T>(context.query(), name);
}
template<class T>
[[nodiscard]] std::expected<T, ParameterError> header_parameter(
    const RequestContext& context, std::string_view name) {
    const auto values = context.request().headers.all(name);
    if (values.size() > 1)
        return std::unexpected(parameter_detail::failure(ParameterLocation::header, name,
            "duplicate", "Parameter must occur once"));
    return parse_parameter<T>(values.empty() ? std::optional<std::string_view>{} : values.front(),
        "header", name);
}
template<class T>
[[nodiscard]] std::expected<T, ParameterError> cookie_parameter(
    const RequestContext& context, std::string_view name) {
    const auto values = context.cookies().all(name);
    if (values.size() > 1)
        return std::unexpected(parameter_detail::failure(ParameterLocation::cookie, name,
            "duplicate", "Parameter must occur once"));
    return parse_parameter<T>(values.empty() ? std::optional<std::string_view>{} : values.front(),
        "cookie", name);
}
template<class T>
[[nodiscard]] std::expected<T, ParameterError> bind_parameter(
    const RequestContext& context, ParameterLocation location, std::string_view name) {
    switch (location) {
    case ParameterLocation::path: return path_parameter<T>(context, name);
    case ParameterLocation::query: return query_parameter<T>(context, name);
    case ParameterLocation::header: return header_parameter<T>(context, name);
    case ParameterLocation::cookie: return cookie_parameter<T>(context, name);
    }
    return std::unexpected(parameter_detail::failure(location, name, "invalid_location", "Unsupported parameter location"));
}

template<class T>
[[nodiscard]] cx::json::value parameter_schema() {
    static_assert(parameter_detail::supported<T>, "Unsupported parameter schema type");
    using Scalar = parameter_detail::scalar_type<T>;
    cx::json::object result;
    if constexpr (std::same_as<Scalar, std::string>) result["type"] = "string";
    else if constexpr (std::same_as<Scalar, bool>) result["type"] = "boolean";
    else if constexpr (std::integral<Scalar>) {
        result["type"] = "integer";
        if constexpr (std::is_signed_v<Scalar>) {
            result["minimum"] = static_cast<std::int64_t>(std::numeric_limits<Scalar>::lowest());
            result["maximum"] = static_cast<std::int64_t>(std::numeric_limits<Scalar>::max());
            result["format"] = sizeof(Scalar) <= 4 ? "int32" : "int64";
        } else {
            result["minimum"] = std::uint64_t{0};
            result["maximum"] = static_cast<std::uint64_t>(std::numeric_limits<Scalar>::max());
            if constexpr (std::numeric_limits<Scalar>::digits <= 31) result["format"] = "int32";
            else if constexpr (std::numeric_limits<Scalar>::digits <= 63) result["format"] = "int64";
        }
    } else if constexpr (std::floating_point<Scalar>) {
        result["type"] = "number";
        if constexpr (std::same_as<Scalar, float> || std::same_as<Scalar, double>) {
            result["format"] = std::same_as<Scalar, float> ? "float" : "double";
            result["minimum"] = static_cast<double>(std::numeric_limits<Scalar>::lowest());
            result["maximum"] = static_cast<double>(std::numeric_limits<Scalar>::max());
        }
    }
    return result;
}
template<class T> struct Parameter {
    using value_type = T;
    std::string name;
    ParameterLocation location = ParameterLocation::query;
    std::string description;
    [[nodiscard]] std::expected<T, ParameterError> read(const RequestContext& context) const {
        return bind_parameter<T>(context, location, name);
    }
    [[nodiscard]] ParameterSpec spec() const {
        return {name, location, location == ParameterLocation::path ||
            !parameter_detail::optional_value<T>::optional, parameter_schema<T>(), description};
    }
};
template<class T> [[nodiscard]] Parameter<T> path(std::string name, std::string description = {}) {
    return {std::move(name), ParameterLocation::path, std::move(description)};
}
template<class T> [[nodiscard]] Parameter<T> query(std::string name, std::string description = {}) {
    return {std::move(name), ParameterLocation::query, std::move(description)};
}
template<class T> [[nodiscard]] Parameter<T> header(std::string name, std::string description = {}) {
    return {std::move(name), ParameterLocation::header, std::move(description)};
}
template<class T> [[nodiscard]] Parameter<T> cookie(std::string name, std::string description = {}) {
    return {std::move(name), ParameterLocation::cookie, std::move(description)};
}

namespace parameter_detail {
template<class... T, std::size_t... I>
std::expected<std::tuple<T...>, ParameterErrors> bind_tuple(const RequestContext& context,
    const std::tuple<Parameter<T>...>& parameters, std::index_sequence<I...>) {
    std::tuple<T...> values;
    ParameterErrors errors;
    const auto one = [&]<std::size_t Index>() {
        auto value = std::get<Index>(parameters).read(context);
        if (value) std::get<Index>(values) = std::move(*value);
        else errors.push_back(std::move(value.error()));
    };
    (one.template operator()<I>(), ...);
    if (!errors.empty()) return std::unexpected(std::move(errors));
    return values;
}
} // namespace parameter_detail
template<class... T>
[[nodiscard]] std::expected<std::tuple<T...>, ParameterErrors> bind_parameters(
    const RequestContext& context, const Parameter<T>&... parameters) {
    return parameter_detail::bind_tuple(context, std::tuple{parameters...}, std::index_sequence_for<T...>{});
}

[[nodiscard]] inline cx::http::Response parameter_error_response(std::span<const ParameterError> errors) {
    cx::http::Problem problem;
    problem.status = 422;
    problem.title = "Unprocessable Content";
    for (const auto& error : errors) {
        if (problem.errors.size() == 64) break;
        auto message = error.message;
        if (error.offset) message += " (byte " + std::to_string(*error.offset) + ")";
        problem.errors.push_back({error.location + "." + error.name, error.code, std::move(message)});
    }
    auto response = cx::http::build_problem_response(problem);
    if (response) return std::move(*response);
    cx::http::Response fallback; fallback.status = 500; fallback.reason = "Internal Server Error";
    return fallback;
}
[[nodiscard]] inline cx::http::Response parameter_error_response(const ParameterError& error) {
    return parameter_error_response(std::span<const ParameterError>(&error, 1));
}
[[nodiscard]] inline cx::json::value parameter_problem_schema() {
    return http_problem_schema();
}

// The callable accepts (const RequestContext&, T...) or (T...). RouteSpec and
// App::add remain the ordinary registration and dispatch implementation.
template<class... T, class Application, class F>
std::expected<void, AppError> add_parameters(Application& app, RouteSpec spec,
    std::tuple<Parameter<T>...> parameters, F&& callable) {
    std::vector<ParameterSpec> declared;
    std::apply([&](const auto&... parameter) { (declared.push_back(parameter.spec()), ...); }, parameters);
    for (std::size_t i = 0; i < declared.size(); ++i) {
        const auto& next = declared[i];
        for (std::size_t j = 0; j < i; ++j)
            if (next.location == declared[j].location && parameter_detail::same_name(next.location, next.name, declared[j].name))
                return std::unexpected(AppError{AppErrorCode::invalid_metadata, "Duplicate typed parameter descriptor", {}});
        const auto matches = std::count_if(spec.parameters.begin(), spec.parameters.end(), [&](const auto& item) {
            return item.location == next.location && parameter_detail::same_name(next.location, item.name, next.name);
        });
        if (matches > 1)
            return std::unexpected(AppError{AppErrorCode::invalid_metadata, "Duplicate parameter metadata for typed descriptor", {}});
        auto existing = std::find_if(spec.parameters.begin(), spec.parameters.end(), [&](const auto& item) {
            return item.location == next.location && parameter_detail::same_name(next.location, item.name, next.name);
        });
        if (existing == spec.parameters.end()) spec.parameters.push_back(next);
        else {
            auto replacement = next;
            if (replacement.description.empty()) replacement.description = existing->description;
            *existing = std::move(replacement);
        }
    }
    if (spec.responses.empty()) spec.responses.push_back({200, "Success", {}});
    if (std::none_of(spec.responses.begin(), spec.responses.end(), [](const auto& response) { return response.status == 500; }))
        spec.responses.push_back({500,"Internal Server Error",BodySpec{"application/problem+json",http_problem_schema(),true}});
    if (std::none_of(spec.responses.begin(), spec.responses.end(), [](const auto& response) { return response.status == 422; }))
        spec.responses.push_back({422, "Invalid request parameters",
            BodySpec{"application/problem+json", parameter_problem_schema(), true}});
    auto handler = [parameters = std::move(parameters),
        function = std::make_shared<std::decay_t<F>>(std::forward<F>(callable))](const RequestContext& context) -> cx::http::Response {
        try {
            auto values = parameter_detail::bind_tuple(context, parameters, std::index_sequence_for<T...>{});
            if (!values) return parameter_error_response(values.error());
            return std::apply([&](auto&... value) -> cx::http::Response {
                if constexpr (std::is_invocable_r_v<cx::http::Response, F&, const RequestContext&, T...>)
                    return std::invoke(*function, context, std::move(value)...);
                else {
                    static_assert(std::is_invocable_r_v<cx::http::Response, F&, T...>,
                        "Parameter handler must return Response and accept (Context, T...) or (T...)");
                    return std::invoke(*function, std::move(value)...);
                }
            }, *values);
        } catch (const HttpError& error) {
            return http_error_response(error);
        } catch (...) {
            return internal_error_response();
        }
    };
    return app.add(std::move(spec), std::move(handler));
}
} // namespace cx::api
