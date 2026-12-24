// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <cx/api/parameters.hpp>
#include <cx/http.hpp>

#include <expected>
#include <string_view>
#include <utility>
#include <vector>

namespace cx::api {

// Parse each explicit field value independently, in request order. Commas in
// field values are preserved. A missing field or an invalid value is reported
// using the same diagnostics as parse_parameter.
template<class T>
[[nodiscard]] std::expected<std::vector<T>, ParameterError> header_values(
    const cx::http::Request& request, std::string_view name) {
    std::vector<T> values;
    for (const auto& field : request.headers.entries()) {
        if (!parameter_detail::same_name(ParameterLocation::header, field.name, name))
            continue;
        auto parsed = parse_parameter<T>(std::string_view(field.value), "header", name);
        if (!parsed) return std::unexpected(std::move(parsed.error()));
        values.push_back(std::move(*parsed));
    }
    if (values.empty()) {
        auto missing = parse_parameter<T>(std::nullopt, "header", name);
        if (!missing) return std::unexpected(std::move(missing.error()));
        // Optional scalar types represent absence as an empty collection.
    }
    return values;
}

} // namespace cx::api
