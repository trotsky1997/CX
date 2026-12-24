// SPDX-License-Identifier: Apache-2.0
#pragma once
#include <cx/api.hpp>
#include <cstddef>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <tuple>
#include <utility>
#include <vector>

namespace cx_api_composed_example {

struct Range {
    int start{}, end{};
    static constexpr auto cx_fields() {
        return cx::model::fields(cx::model::field<&Range::start>("start"),
            cx::model::field<&Range::end>("end"));
    }
};
struct Created {
    int length{};
    static constexpr auto cx_fields() {
        return cx::model::fields(cx::model::field<&Created::length>("length"));
    }
};
enum class OrderState { open, closed };
enum class Sort { ascending, descending };
enum class View { brief, full };
enum class LookupError { not_found };
struct CatalogItem {
    std::string name;
    static constexpr auto cx_fields() {
        return cx::model::fields(cx::model::field<&CatalogItem::name>("name"));
    }
};

inline cx::api::RouteSpec route(std::string method, std::string path, std::string operation) {
    cx::api::RouteSpec value;
    value.method = std::move(method);
    value.path = std::move(path);
    value.operation_id = std::move(operation);
    return value;
}
inline cx::http::Response text(std::string_view value) {
    cx::http::Response response;
    (void)response.headers.set("Content-Type", "text/plain");
    for (char c : value) response.body.push_back(static_cast<std::byte>(c));
    return response;
}

// This owns descriptions only. Registration below installs the actual handlers
// in App; the temporary group descriptions do not need to outlive App.
inline std::expected<void, cx::api::AppError> configure(cx::api::App& app) {
    using namespace cx::api;
    RouteGroupComposition api({"/v1", "v1.", {"api"}, {
        {"X-Tenant", ParameterLocation::header, false,
            cx::json::object{{"type", "string"}}, "Optional tenant label"}}});
    auto& ranges = api.group({"/ranges", "range.", {"ranges"}, {}});
    auto added = add_validated_typed<Range, Created>(ranges, route("POST", "/", "create"),
        [](const Range& input, ModelIssues& issues) {
            if (input.start < 0) issues.push_back({"start", "negative", "Start must be nonnegative"});
            if (input.end < input.start) issues.push_back({"end", "range_order", "End precedes start"});
        },
        [](Range input) { return Created{input.end - input.start}; }, 201);
    if (!added) return added;

    auto& orders = api.group({"/orders", "order.", {"orders"}, {}});
    RouteSpec order = route("GET", "/{state}", "list");
    order.responses.push_back({200, "Order selection",
        BodySpec{"text/plain", cx::json::object{{"type", "string"}}, true}});
    added = add_enum_parameters(orders, std::move(order), std::tuple{
        enum_path<OrderState>("state", EnumMapping<OrderState>{
            {"open", OrderState::open}, {"closed", OrderState::closed}}),
        enum_query<std::optional<Sort>>("sort", EnumMapping<Sort>{
            {"asc", Sort::ascending}, {"desc", Sort::descending}}),
        enum_header<std::optional<View>>("X-View", EnumMapping<View>{
            {"brief", View::brief}, {"full", View::full}})},
        [](OrderState state, std::optional<Sort> sort, std::optional<View> view) {
            std::string result = state == OrderState::open ? "open" : "closed";
            result += sort.value_or(Sort::ascending) == Sort::ascending ? ":asc" : ":desc";
            result += view.value_or(View::brief) == View::brief ? ":brief" : ":full";
            return text(result);
        });
    if (!added) return added;

    auto& messages = api.group({"/messages", "message.", {"messages"}, {}});
    const BodySpec body{"text/plain", cx::json::object{{"type", "string"}}, true};
    added = add_language_negotiated(messages, route("GET", "/greeting", "greet"), {
        {"en-US", body, [](const RequestContext&) {
            auto response = text("Hello");
            (void)response.headers.set("Vary", "Accept-Encoding");
            return response;
        }},
        {"fr", body, [](const RequestContext&) { return text("Bonjour"); }}});
    if (!added) return added;

    auto& catalog = api.group({"/catalog", "catalog.", {"catalog"}, {}});
    RouteSpec listing = route("GET", "/", "list");
    listing.responses.push_back({200, "Local items",
        BodySpec{"application/json", cx::model::schema<CursorPage<CatalogItem>>(), true}});
    added = add_cursor_paginated(catalog, std::move(listing),
        CursorPageQuery({.min_limit = 1, .default_limit = 2, .max_limit = 3, .max_cursor_length = 32}),
        [](CursorPageRequest page) -> cx::http::Response {
            const std::vector<CatalogItem> available{{"alpha"}, {"beta"}, {"gamma"}};
            std::size_t start = 0;
            if (page.cursor) {
                if (*page.cursor == "after-alpha") start = 1;
                else if (*page.cursor == "after-beta") start = 2;
                else return parameter_error_response(ParameterError{
                    "query", "cursor", "unknown_cursor", "Cursor is not part of this local listing", {}});
            }
            CursorPage<CatalogItem> result;
            result.request = page;
            result.total = available.size();
            auto end = start;
            while (end < available.size() && result.items.size() < page.limit)
                result.items.push_back(available[end++]);
            result.has_more = end < available.size();
            if (result.has_more)
                result.next_cursor = end == 1 ? "after-alpha" : "after-beta";
            auto response = cx::http::json_response(result);
            return response ? std::move(*response) : internal_error_response();
        });
    if (!added) return added;
    RouteSpec lookup = route("GET", "/lookup", "lookup");
    lookup.parameters.push_back({"name", ParameterLocation::query, true,
        cx::json::object{{"type", "string"}}, "Local item name"});
    const std::string not_found = "Local item not found";
    ErrorProblemMap<LookupError> errors{{LookupError::not_found,
        {404, not_found, "No explicitly listed item has this name"}}};
    added = add_problem_route(catalog, std::move(lookup), std::move(errors),
        [](const RequestContext& context) -> std::expected<CatalogItem, TypedProblem<LookupError>> {
            const auto name = context.query_param("name");
            if (name == "alpha" || name == "beta" || name == "gamma")
                return CatalogItem{std::string(*name)};
            return std::unexpected(make_typed_problem(LookupError::not_found));
        });
    if (!added) return added;
    return api.register_into(app);
}

} // namespace cx_api_composed_example
