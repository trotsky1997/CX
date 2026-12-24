// SPDX-License-Identifier: Apache-2.0
#include <cx/api/pagination.hpp>

#include <limits>
#include <stdexcept>
#include <string>
#include <utility>

namespace {

void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

cx::http::Query query(std::vector<cx::http::QueryEntry> entries) {
    return cx::http::Query(std::move(entries));
}

void test_defaults_and_bounds() {
    const cx::api::PaginationQuery adapter({2, 10, 25, 100});
    auto defaults = adapter.read(cx::http::Query{});
    require(defaults && defaults->limit == 10 && defaults->offset == 0, "defaults");
    auto minimum = adapter.read(query({{"limit", "2"}, {"offset", "0"}}));
    require(minimum && minimum->limit == 2 && minimum->offset == 0, "minimum bounds");
    auto maximum = adapter.read(query({{"limit", "25"}, {"offset", "100"}}));
    require(maximum && maximum->limit == 25 && maximum->offset == 100, "maximum bounds");
    auto outside = adapter.read(query({{"limit", "1"}, {"offset", "101"}}));
    require(!outside && outside.error().size() == 2, "aggregate range errors");
    require(outside.error()[0].name == "limit" && outside.error()[0].code == "out_of_range", "limit range error");
    require(outside.error()[1].name == "offset" && outside.error()[1].location == "query", "offset range error");
    bool rejected = false;
    try { const cx::api::PaginationQuery invalid({0, 1, 2, 10}); }
    catch (const std::invalid_argument&) { rejected = true; }
    require(rejected, "zero minimum rejected");
    rejected = false;
    try { const cx::api::PaginationQuery invalid({2, 9, 8, 10}); }
    catch (const std::invalid_argument&) { rejected = true; }
    require(rejected, "inconsistent default rejected");
}

void test_exact_parsing() {
    const cx::api::PaginationQuery adapter;
    for (const char* text : {"", " 1", "1 ", "+1", "-1", "1.0", "1e2", "0x10", "12x", "18446744073709551616"}) {
        auto result = adapter.read(query({{"limit", text}}));
        require(!result && result.error().size() == 1, "malformed integer rejected");
        require(result.error()[0].name == "limit", "malformed parameter identified");
    }
    auto missing = adapter.read(query({{"offset", std::nullopt}}));
    require(!missing && missing.error()[0].code == "missing_value", "valueless parameter rejected");
    auto duplicate = adapter.read(query({{"limit", "3"}, {"limit", "3"}}));
    require(!duplicate && duplicate.error()[0].code == "duplicate", "duplicate rejected");
    auto zero = adapter.read(query({{"limit", "0"}}));
    require(!zero && zero.error()[0].code == "out_of_range", "zero limit rejected");
    auto decimal = adapter.read(query({{"limit", "0012"}, {"offset", "0003"}, {"filter", "x"}}));
    require(decimal && decimal->limit == 12 && decimal->offset == 3, "decimal parsing");
    auto largest = adapter.read(query({{"offset", "18446744073709551615"}}));
    require(largest && largest->offset == std::numeric_limits<cx::api::PaginationNumber>::max(), "full width offset");
}

void test_page_and_context() {
    cx::http::Request request{};
    const cx::api::RequestContext context(request, {}, query({{"limit", "3"}, {"offset", "6"}}));
    const cx::api::PaginationQuery adapter;
    auto result = adapter.read(context);
    require(result && result->limit == 3 && result->offset == 6, "context binding");
    cx::api::Page<std::string> page{{"a", "b", "c"}, *result, true, 12};
    require(page.next_offset() == 9 && page.items.size() == 3 && page.total == 12, "page metadata");
    page.has_more = false;
    require(!page.next_offset(), "last page");
    const auto max = std::numeric_limits<cx::api::PaginationNumber>::max();
    require(cx::api::next_offset({2, max - 2}, true) == max, "largest next offset");
    require(!cx::api::next_offset({2, max - 1}, true), "offset overflow");
    require(!cx::api::next_offset({0, 0}, true), "zero page size");
}

void test_route_registration() {
    cx::api::App app;
    cx::api::PaginationQuery adapter({1, 5, 20, 200});
    const auto specs = adapter.specs();
    require(specs.size() == 2 && specs[0].name == "limit" && specs[1].name == "offset", "parameter descriptions");
    require(!specs[0].required && !specs[1].required &&
        specs[0].location == cx::api::ParameterLocation::query, "optional query metadata");
    cx::api::RouteSpec route;
    route.path = "/items";
    route.operation_id = "listItems";
    auto added = cx::api::add_paginated(app, route, adapter,
        [](const cx::api::RequestContext&, cx::api::Pagination value) {
            cx::http::Response response;
            response.status = value.limit > 0 ? 200 : 500;
            return response;
        });
    require(added.has_value(), "route registration");
    require(app.routes().size() == 1 && app.routes()[0].parameters.size() == 2, "route metadata");
    bool has_422 = false;
    for (const auto& response : app.routes()[0].responses)
        if (response.status == 422) has_422 = true;
    require(has_422, "422 metadata");
    route.path = "/duplicate";
    route.operation_id = "duplicate";
    route.parameters.push_back(specs[0]);
    auto duplicate = cx::api::add_paginated(app, route, adapter,
        [](cx::api::Pagination) { return cx::http::Response{}; });
    require(!duplicate && duplicate.error().code == cx::api::AppErrorCode::invalid_metadata, "duplicate metadata rejected");
    require(app.routes().size() == 1, "failed registration leaves app unchanged");
}

} // namespace

int main() {
    test_defaults_and_bounds();
    test_exact_parsing();
    test_page_and_context();
    test_route_registration();
}
