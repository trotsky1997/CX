// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <cx/api/app.hpp>
#include <cx/api/errors.hpp>
#include <algorithm>
#include <cx/api/parameters.hpp>

#include <cstdint>
#include <expected>
#include <functional>
#include <limits>
#include <memory>
#include <optional>
#include <string>
#include <type_traits>
#include <utility>
#include <vector>

namespace cx::api {

using PaginationNumber = std::uint64_t;

struct PaginationBounds {
    PaginationNumber min_limit = 1;
    PaginationNumber default_limit = 50;
    PaginationNumber max_limit = 100;
    PaginationNumber max_offset = std::numeric_limits<PaginationNumber>::max();
};

struct Pagination {
    PaginationNumber limit;
    PaginationNumber offset;
};

// The adapter owns its configuration. Construction rejects inconsistent bounds.
class PaginationQuery {
public:
    explicit PaginationQuery(PaginationBounds bounds = {});
    [[nodiscard]] const PaginationBounds& bounds() const noexcept { return bounds_; }
    [[nodiscard]] std::expected<Pagination, ParameterErrors> read(const cx::http::Query& query) const;
    [[nodiscard]] std::expected<Pagination, ParameterErrors> read(const RequestContext& context) const;
    [[nodiscard]] std::vector<ParameterSpec> specs() const;
private:
    PaginationBounds bounds_;
};

// Returns no offset when there is no next page or the addition would overflow.
[[nodiscard]] std::optional<PaginationNumber> next_offset(Pagination page, bool has_more) noexcept;

template<class T>
struct Page {
    std::vector<T> items;
    Pagination pagination;
    bool has_more = false;
    std::optional<PaginationNumber> total;

    [[nodiscard]] std::optional<PaginationNumber> next_offset() const noexcept {
        return cx::api::next_offset(pagination, has_more);
    }
};

// Register a normal App route. The callable receives Pagination by value,
// optionally preceded by the request context, and returns an HTTP response.
template<class Application, class F>
std::expected<void, AppError> add_paginated(Application& app, RouteSpec spec,
    PaginationQuery pagination, F&& callable) {
    for (auto parameter : pagination.specs()) {
        auto existing = std::find_if(spec.parameters.begin(), spec.parameters.end(),
            [&](const auto& item) {
                return item.location == ParameterLocation::query && item.name == parameter.name;
            });
        if (existing != spec.parameters.end()) {
            return std::unexpected(AppError{AppErrorCode::invalid_metadata,
                "Pagination query parameter already declared: " + parameter.name, {}});
        }
        spec.parameters.push_back(std::move(parameter));
    }
    if (spec.responses.empty()) spec.responses.push_back({200, "Success", {}});
    const auto add_error = [&](unsigned status, const char* description) {
        if (std::none_of(spec.responses.begin(), spec.responses.end(),
                [status](const auto& item) { return item.status == status; }))
            spec.responses.push_back({status, description,
                BodySpec{"application/problem+json", parameter_problem_schema(), true}});
    };
    add_error(422, "Unprocessable Content");
    add_error(500, "Internal Server Error");
    auto handler = [pagination = std::move(pagination),
                    fn = std::make_shared<std::decay_t<F>>(std::forward<F>(callable))]
        (const RequestContext& context) -> cx::http::Response {
        try {
            auto value = pagination.read(context);
            if (!value) return parameter_error_response(value.error());
            if constexpr (std::is_invocable_r_v<cx::http::Response, std::decay_t<F>&,
                                                const RequestContext&, Pagination>)
                return std::invoke(*fn, context, *value);
            else {
                static_assert(std::is_invocable_r_v<cx::http::Response, std::decay_t<F>&, Pagination>);
                return std::invoke(*fn, *value);
            }
        } catch (const HttpError& error) {
            return http_error_response(error);
        } catch (...) {
            return internal_error_response();
        }
    };
    return app.add(std::move(spec), std::move(handler));
}

} // namespace cx::api
