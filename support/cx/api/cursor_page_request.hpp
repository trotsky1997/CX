// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <cx/api/app.hpp>
#include <cx/api/errors.hpp>
#include <cx/api/pagination.hpp>
#include <cx/api/parameters.hpp>
#include <cx/model.hpp>

#include <algorithm>
#include <cstddef>
#include <expected>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <type_traits>
#include <utility>
#include <vector>

namespace cx::api {

struct CursorPageBounds {
    PaginationNumber min_limit = 1;
    PaginationNumber default_limit = 50;
    PaginationNumber max_limit = 100;
    // Cursor bounds count decoded UTF-8 bytes, never characters or base64 data.
    std::size_t min_cursor_length = 1;
    std::size_t max_cursor_length = 512;
    std::string cursor_param = "cursor";
    std::string limit_param = "limit";
};

struct CursorPageRequest {
    std::optional<std::string> cursor;
    PaginationNumber limit = 0;

    static constexpr auto cx_fields() {
        return cx::model::fields(cx::model::field<&CursorPageRequest::cursor>("cursor"),
            cx::model::field<&CursorPageRequest::limit>("limit"));
    }

    friend bool operator==(const CursorPageRequest&, const CursorPageRequest&) = default;
};

// Owns cursor pagination constraints. Construction rejects inconsistent bounds.
class CursorPageQuery {
public:
    explicit CursorPageQuery(CursorPageBounds bounds = {});
    [[nodiscard]] const CursorPageBounds& bounds() const noexcept { return bounds_; }
    [[nodiscard]] std::expected<CursorPageRequest, ParameterErrors> read(const cx::http::Query& query) const;
    [[nodiscard]] std::expected<CursorPageRequest, ParameterErrors> read(const RequestContext& context) const;
    [[nodiscard]] std::vector<ParameterSpec> specs() const;

private:
    CursorPageBounds bounds_;
};

// Returns no cursor when there is no next page or the candidate cursor is empty.
[[nodiscard]] std::optional<std::string> next_cursor(
    std::optional<std::string> candidate, bool has_more);

template<class T>
struct CursorPage {
    std::vector<T> items;
    CursorPageRequest request;
    std::optional<std::string> next_cursor;
    bool has_more = false;
    std::optional<PaginationNumber> total;

    static constexpr auto cx_fields() {
        return cx::model::fields(cx::model::field<&CursorPage::items>("items"),
            cx::model::field<&CursorPage::request>("request"),
            cx::model::field<&CursorPage::next_cursor>("next_cursor"),
            cx::model::field<&CursorPage::has_more>("has_more"),
            cx::model::field<&CursorPage::total>("total"));
    }
};

template<class T>
[[nodiscard]] std::optional<std::string> next_cursor(const CursorPage<T>& page) {
    return cx::api::next_cursor(page.next_cursor, page.has_more);
}

// Register a normal App route. The callable receives CursorPageRequest by value,
// optionally preceded by the request context, and returns an HTTP response.
template<class Application, class F>
std::expected<void, AppError> add_cursor_paginated(Application& app, RouteSpec spec,
    CursorPageQuery pagination, F&& callable) {
    for (auto parameter : pagination.specs()) {
        auto existing = std::find_if(spec.parameters.begin(), spec.parameters.end(),
            [&](const auto& item) {
                return item.location == ParameterLocation::query && item.name == parameter.name;
            });
        if (existing != spec.parameters.end()) {
            return std::unexpected(AppError{AppErrorCode::invalid_metadata,
                "Cursor pagination query parameter already declared: " + parameter.name, {}});
        }
        spec.parameters.push_back(std::move(parameter));
    }
    if (spec.responses.empty()) spec.responses.push_back({200, "Success", {}});
    const auto add_error = [&](unsigned status, const char* description) {
        if (std::none_of(spec.responses.begin(), spec.responses.end(),
                [status](const auto& item) { return item.status == status; })) {
            spec.responses.push_back({status, description,
                BodySpec{"application/problem+json", parameter_problem_schema(), true}});
        }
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
                                                const RequestContext&, CursorPageRequest>) {
                return std::invoke(*fn, context, std::move(*value));
            } else {
                static_assert(std::is_invocable_r_v<cx::http::Response, std::decay_t<F>&, CursorPageRequest>);
                return std::invoke(*fn, std::move(*value));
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
