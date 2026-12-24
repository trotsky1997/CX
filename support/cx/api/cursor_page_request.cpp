// SPDX-License-Identifier: Apache-2.0
#include <cx/api/cursor_page_request.hpp>

#include <cstddef>
#include <cstdint>
#include <stdexcept>
#include <string>
#include <utility>

namespace cx::api {
namespace {

void validate_bounds(const CursorPageBounds& bounds) {
    if (bounds.min_limit == 0) {
        throw std::invalid_argument("CursorPageBounds min_limit must be at least 1");
    }
    if (bounds.min_limit > bounds.max_limit) {
        throw std::invalid_argument("CursorPageBounds min_limit cannot exceed max_limit");
    }
    if (bounds.default_limit < bounds.min_limit || bounds.default_limit > bounds.max_limit) {
        throw std::invalid_argument("CursorPageBounds default_limit must fall within [min_limit, max_limit]");
    }
    if (bounds.min_cursor_length == 0) {
        throw std::invalid_argument("CursorPageBounds min_cursor_length must be at least 1");
    }
    if (bounds.min_cursor_length > bounds.max_cursor_length) {
        throw std::invalid_argument("CursorPageBounds min_cursor_length cannot exceed max_cursor_length");
    }
    if (bounds.cursor_param.empty() || bounds.limit_param.empty()) {
        throw std::invalid_argument("CursorPageBounds parameter names must not be empty");
    }
    if (bounds.cursor_param == bounds.limit_param) {
        throw std::invalid_argument("CursorPageBounds cursor_param and limit_param must be distinct");
    }
}

void validate_cursor_value(std::string_view param_name, const std::string& cursor,
                           const CursorPageBounds& bounds, ParameterErrors& errors) {
    if (cursor.empty()) {
        errors.push_back(parameter_detail::failure(
            ParameterLocation::query, param_name, "empty",
            "Cursor must not be empty when present", std::size_t{0}));
        return;
    }
    if (cursor.size() > bounds.max_cursor_length) {
        errors.push_back(parameter_detail::failure(
            ParameterLocation::query, param_name, "too_long",
            "Cursor length exceeds the maximum allowed length", bounds.max_cursor_length));
        return;
    }
    if (cursor.size() < bounds.min_cursor_length) {
        errors.push_back(parameter_detail::failure(
            ParameterLocation::query, param_name, "too_short",
            "Cursor length is below the minimum allowed length", cursor.size()));
        return;
    }
    for (std::size_t i = 0; i < cursor.size(); ++i) {
        const auto uc = static_cast<unsigned char>(cursor[i]);
        if (uc < 0x20 || uc == 0x7f) {
            errors.push_back(parameter_detail::failure(
                ParameterLocation::query, param_name, "invalid_cursor",
                "Cursor contains invalid control characters", i));
            return;
        }
    }
}

} // namespace

CursorPageQuery::CursorPageQuery(CursorPageBounds bounds)
    : bounds_(std::move(bounds)) {
    validate_bounds(bounds_);
}

std::expected<CursorPageRequest, ParameterErrors> CursorPageQuery::read(
    const cx::http::Query& query) const {
    ParameterErrors errors;
    CursorPageRequest result{};

    auto raw_cursor = query_parameter<std::optional<std::string>>(query, bounds_.cursor_param);
    if (!raw_cursor) {
        errors.push_back(std::move(raw_cursor.error()));
    } else if (*raw_cursor) {
        const std::size_t before = errors.size();
        validate_cursor_value(bounds_.cursor_param, **raw_cursor, bounds_, errors);
        if (errors.size() == before) {
            result.cursor = std::move(**raw_cursor);
        }
    }

    auto raw_limit = query_parameter<std::optional<PaginationNumber>>(query, bounds_.limit_param);
    if (!raw_limit) {
        errors.push_back(std::move(raw_limit.error()));
    } else if (*raw_limit) {
        const PaginationNumber limit = **raw_limit;
        if (limit < bounds_.min_limit) {
            errors.push_back(parameter_detail::failure(
                ParameterLocation::query, bounds_.limit_param, "out_of_range",
                "Limit is below the minimum allowed page size"));
        } else if (limit > bounds_.max_limit) {
            errors.push_back(parameter_detail::failure(
                ParameterLocation::query, bounds_.limit_param, "out_of_range",
                "Limit exceeds the maximum allowed page size"));
        } else {
            result.limit = limit;
        }
    } else {
        result.limit = bounds_.default_limit;
    }

    if (!errors.empty()) {
        return std::unexpected(std::move(errors));
    }
    return result;
}

std::expected<CursorPageRequest, ParameterErrors> CursorPageQuery::read(
    const RequestContext& context) const {
    return read(context.query());
}

std::vector<ParameterSpec> CursorPageQuery::specs() const {
    cx::json::object cursor_schema;
    cursor_schema.emplace("type", cx::json::value("string"));
    // JSON Schema length counts Unicode characters. The runtime contract is a
    // byte bound, so expose that bound explicitly rather than declaring a false
    // minimum number of characters for multibyte cursors.
    cursor_schema.emplace("minLength", cx::json::value(std::uint64_t{1}));
    cursor_schema.emplace("maxLength", cx::json::value(static_cast<std::uint64_t>(bounds_.max_cursor_length)));
    cursor_schema.emplace("x-cx-minBytes", cx::json::value(static_cast<std::uint64_t>(bounds_.min_cursor_length)));
    cursor_schema.emplace("x-cx-maxBytes", cx::json::value(static_cast<std::uint64_t>(bounds_.max_cursor_length)));

    cx::json::object limit_schema;
    limit_schema.emplace("type", cx::json::value("integer"));
    limit_schema.emplace("minimum", cx::json::value(bounds_.min_limit));
    limit_schema.emplace("maximum", cx::json::value(bounds_.max_limit));
    limit_schema.emplace("default", cx::json::value(bounds_.default_limit));

    return {
        ParameterSpec{
            bounds_.cursor_param,
            ParameterLocation::query,
            false,
            cx::json::value(std::move(cursor_schema)),
            "Opaque pagination cursor"
        },
        ParameterSpec{
            bounds_.limit_param,
            ParameterLocation::query,
            false,
            cx::json::value(std::move(limit_schema)),
            "Maximum number of items per page"
        }
    };
}

std::optional<std::string> next_cursor(
    std::optional<std::string> candidate, bool has_more) {
    if (!has_more || !candidate || candidate->empty()) {
        return std::nullopt;
    }
    return candidate;
}

} // namespace cx::api
