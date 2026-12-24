// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <cx/api/parameters.hpp>

#include <cstddef>
#include <expected>
#include <string>
#include <string_view>
#include <tuple>
#include <type_traits>
#include <utility>
#include <vector>

namespace cx::api {

// An absent optional parameter produces an empty vector. A present entry
// without '=' has no value and is reported as an error. An explicit empty
// value is passed to parse_parameter unchanged.
template<class T>
[[nodiscard]] std::expected<std::vector<T>, ParameterErrors>
repeated_query_parameter(const cx::http::Query& query, std::string_view name,
                         bool required = false) {
    std::vector<T> values;
    ParameterErrors errors;
    for (const auto& entry : query.entries()) {
        if (entry.key != name) continue;
        if (!entry.value) {
            errors.push_back(parameter_detail::failure(ParameterLocation::query, name,
                "missing_value", "Parameter requires a value"));
            continue;
        }
        auto parsed = parse_parameter<T>(std::string_view(*entry.value), "query", name);
        if (!parsed) errors.push_back(std::move(parsed.error()));
        else values.push_back(std::move(*parsed));
    }
    if (required && values.empty() && errors.empty()) {
        errors.push_back(parameter_detail::failure(ParameterLocation::query, name,
            "missing", "Parameter is required"));
    }
    if (!errors.empty()) return std::unexpected(std::move(errors));
    return values;
}

template<class T>
[[nodiscard]] std::expected<std::vector<T>, ParameterErrors>
repeated_query_parameter(const RequestContext& context, std::string_view name,
                         bool required = false) {
    return repeated_query_parameter<T>(context.query(), name, required);
}

template<class T>
struct RepeatedQuery {
    using value_type = T;
    std::string name;
    bool required = false;
};

template<class T>
[[nodiscard]] RepeatedQuery<T> repeated_query(std::string name, bool required = false) {
    return {std::move(name), required};
}

// Results and errors follow declaration order. Errors for each parameter
// follow the order of its occurrences in the query.
template<class... T>
[[nodiscard]] std::expected<std::tuple<std::vector<T>...>, ParameterErrors>
extract_repeated_query(const cx::http::Query& query, const RepeatedQuery<T>&... bindings) {
    std::tuple<std::vector<T>...> values;
    ParameterErrors errors;
    auto extract = [&]<std::size_t I>() {
        using Value = typename std::tuple_element_t<I, std::tuple<RepeatedQuery<T>...>>::value_type;
        const auto& binding = std::get<I>(std::tie(bindings...));
        auto result = repeated_query_parameter<Value>(query, binding.name, binding.required);
        if (result) std::get<I>(values) = std::move(*result);
        else {
            for (auto& error : result.error()) errors.push_back(std::move(error));
        }
    };
    [&]<std::size_t... I>(std::index_sequence<I...>) {
        (extract.template operator()<I>(), ...);
    }(std::index_sequence_for<T...>{});
    if (!errors.empty()) return std::unexpected(std::move(errors));
    return values;
}

template<class... T>
[[nodiscard]] std::expected<std::tuple<std::vector<T>...>, ParameterErrors>
extract_repeated_query(const RequestContext& context, const RepeatedQuery<T>&... bindings) {
    return extract_repeated_query(context.query(), bindings...);
}

} // namespace cx::api
