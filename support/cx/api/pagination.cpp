// SPDX-License-Identifier: Apache-2.0
#include <cx/api/pagination.hpp>

#include <stdexcept>
#include <utility>

namespace cx::api {
namespace {

std::expected<PaginationNumber, ParameterError> read_number(
    const cx::http::Query& query, const char* name, PaginationNumber fallback,
    PaginationNumber minimum, PaginationNumber maximum) {
    auto parsed = query_parameter<std::optional<PaginationNumber>>(query, name);
    if (!parsed) return std::unexpected(std::move(parsed.error()));
    const auto value = parsed->value_or(fallback);
    if (value < minimum || value > maximum) {
        return std::unexpected(ParameterError{"query", name, "out_of_range",
            "Value must be between " + std::to_string(minimum) + " and " + std::to_string(maximum), {}});
    }
    return value;
}

ParameterSpec number_spec(const char* name, PaginationNumber minimum,
    PaginationNumber maximum, PaginationNumber fallback, const char* description) {
    cx::json::object schema;
    schema["type"] = "integer";
    schema["minimum"] = minimum;
    schema["maximum"] = maximum;
    schema["default"] = fallback;
    return {name, ParameterLocation::query, false, std::move(schema), description};
}

} // namespace

PaginationQuery::PaginationQuery(PaginationBounds bounds) : bounds_(bounds) {
    if (bounds.min_limit == 0 || bounds.min_limit > bounds.default_limit ||
        bounds.default_limit > bounds.max_limit)
        throw std::invalid_argument("Pagination requires 1 <= min_limit <= default_limit <= max_limit");
}

std::expected<Pagination, ParameterErrors> PaginationQuery::read(const cx::http::Query& query) const {
    auto limit = read_number(query, "limit", bounds_.default_limit, bounds_.min_limit, bounds_.max_limit);
    auto offset = read_number(query, "offset", 0, 0, bounds_.max_offset);
    ParameterErrors errors;
    if (!limit) errors.push_back(std::move(limit.error()));
    if (!offset) errors.push_back(std::move(offset.error()));
    if (!errors.empty()) return std::unexpected(std::move(errors));
    return Pagination{*limit, *offset};
}

std::expected<Pagination, ParameterErrors> PaginationQuery::read(const RequestContext& context) const {
    return read(context.query());
}

std::vector<ParameterSpec> PaginationQuery::specs() const {
    return {
        number_spec("limit", bounds_.min_limit, bounds_.max_limit, bounds_.default_limit,
                    "Maximum number of items to return."),
        number_spec("offset", 0, bounds_.max_offset, 0,
                    "Number of items to skip before returning results.")
    };
}

std::optional<PaginationNumber> next_offset(Pagination page, bool has_more) noexcept {
    if (!has_more || page.limit == 0 ||
        page.offset > std::numeric_limits<PaginationNumber>::max() - page.limit)
        return std::nullopt;
    return page.offset + page.limit;
}

} // namespace cx::api
