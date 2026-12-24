// SPDX-License-Identifier: Apache-2.0
#include <cx/api/cursor_page_request.hpp>

#include <cassert>
#include <cstdint>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace {

cx::http::Query make_query(std::string_view raw_query) {
    auto text = cx::TextView::check(raw_query);
    assert(text);
    auto parsed = cx::http::Query::parse(*text);
    assert(parsed.has_value());
    return std::move(*parsed);
}

cx::http::Request make_get_request(std::string target) {
    cx::http::Request request{};
    request.method = "GET";
    request.target = std::move(target);
    return request;
}

cx::http::Response make_ok_response(std::string body) {
    cx::http::Response response{};
    response.status = 200;
    for (const char c : body) response.body.push_back(static_cast<std::byte>(c));
    return response;
}

void test_bounds_validation() {
    const cx::api::CursorPageQuery default_query{};
    assert(default_query.bounds().min_limit == 1);
    assert(default_query.bounds().default_limit == 50);
    assert(default_query.bounds().max_limit == 100);
    assert(default_query.bounds().min_cursor_length == 1);
    assert(default_query.bounds().max_cursor_length == 512);
    assert(default_query.bounds().cursor_param == "cursor");
    assert(default_query.bounds().limit_param == "limit");

    auto expect_invalid = [](cx::api::CursorPageBounds bounds) {
        bool threw = false;
        try {
            cx::api::CursorPageQuery query(std::move(bounds));
        } catch (const std::invalid_argument&) {
            threw = true;
        }
        assert(threw);
    };

    expect_invalid({.min_limit = 0});
    expect_invalid({.min_limit = 20, .default_limit = 20, .max_limit = 10});
    expect_invalid({.min_limit = 10, .default_limit = 5, .max_limit = 50});
    expect_invalid({.min_limit = 10, .default_limit = 60, .max_limit = 50});
    expect_invalid({.min_cursor_length = 0});
    expect_invalid({.min_cursor_length = 16, .max_cursor_length = 8});
    expect_invalid({.cursor_param = ""});
    expect_invalid({.limit_param = ""});
    expect_invalid({.cursor_param = "token", .limit_param = "token"});
}

void test_absence_vs_present_empty_and_opaque_cursor() {
    const cx::api::CursorPageQuery query_reader(
        {.min_limit = 1, .default_limit = 25, .max_limit = 50, .min_cursor_length = 3, .max_cursor_length = 16});

    // Absence of both cursor and limit yields nullopt cursor and default_limit.
    {
        const auto parsed = query_reader.read(make_query(""));
        assert(parsed.has_value());
        assert(!parsed->cursor.has_value());
        assert(parsed->limit == 25);
    }

    // Absent cursor with explicit limit.
    {
        const auto parsed = query_reader.read(make_query("limit=10"));
        assert(parsed.has_value());
        assert(!parsed->cursor.has_value());
        assert(parsed->limit == 10);
    }

    // Present empty cursor (?cursor=) is rejected, distinct from absence.
    {
        const auto parsed = query_reader.read(make_query("cursor=&limit=10"));
        assert(!parsed.has_value());
        assert(parsed.error().size() == 1);
        assert(parsed.error()[0].location == "query");
        assert(parsed.error()[0].name == "cursor");
        assert(parsed.error()[0].code == "empty");
        assert(parsed.error()[0].offset == std::optional<std::size_t>{0});
    }

    // Present key without '=' (?cursor) is rejected with missing_value.
    {
        const auto parsed = query_reader.read(make_query("cursor"));
        assert(!parsed.has_value());
        assert(parsed.error().size() == 1);
        assert(parsed.error()[0].name == "cursor");
        assert(parsed.error()[0].code == "missing_value");
    }

    // Valid bounded opaque cursor is preserved verbatim.
    {
        const auto parsed = query_reader.read(make_query("cursor=cur_01%3Aabc-XYZ&limit=50"));
        assert(parsed.has_value());
        assert(parsed->cursor == std::optional<std::string>{"cur_01:abc-XYZ"});
        assert(parsed->limit == 50);
    }

    // Too short cursor.
    {
        const auto parsed = query_reader.read(make_query("cursor=ab"));
        assert(!parsed.has_value());
        assert(parsed.error().size() == 1);
        assert(parsed.error()[0].code == "too_short");
    }

    // Too long cursor.
    {
        const auto parsed = query_reader.read(make_query("cursor=0123456789abcdefX"));
        assert(!parsed.has_value());
        assert(parsed.error().size() == 1);
        assert(parsed.error()[0].code == "too_long");
        assert(parsed.error()[0].offset == std::optional<std::size_t>{16});
    }

    // Control characters inside cursor.
    {
        const auto parsed = query_reader.read(make_query("cursor=abc%0Adef"));
        assert(!parsed.has_value());
        assert(parsed.error().size() == 1);
        assert(parsed.error()[0].code == "invalid_cursor");
        assert(parsed.error()[0].offset == std::optional<std::size_t>{3});
    }

    // Duplicate cursor.
    {
        const auto parsed = query_reader.read(make_query("cursor=aaa&cursor=bbb"));
        assert(!parsed.has_value());
        assert(parsed.error().size() == 1);
        assert(parsed.error()[0].code == "duplicate");
    }
}

void test_limit_constraints_and_multi_error_aggregation() {
    const cx::api::CursorPageQuery query_reader(
        {.min_limit = 5, .default_limit = 20, .max_limit = 50});

    // Lower and upper boundary limits.
    assert(query_reader.read(make_query("limit=5"))->limit == 5);
    assert(query_reader.read(make_query("limit=50"))->limit == 50);

    // Below min_limit.
    {
        const auto parsed = query_reader.read(make_query("limit=4"));
        assert(!parsed.has_value());
        assert(parsed.error().size() == 1);
        assert(parsed.error()[0].name == "limit");
        assert(parsed.error()[0].code == "out_of_range");
    }

    // Above max_limit.
    {
        const auto parsed = query_reader.read(make_query("limit=51"));
        assert(!parsed.has_value());
        assert(parsed.error().size() == 1);
        assert(parsed.error()[0].name == "limit");
        assert(parsed.error()[0].code == "out_of_range");
    }

    // Non-integer limit.
    {
        const auto parsed = query_reader.read(make_query("limit=abc"));
        assert(!parsed.has_value());
        assert(parsed.error().size() == 1);
        assert(parsed.error()[0].name == "limit");
        assert(parsed.error()[0].code == "invalid_integer");
    }

    // Both cursor and limit invalid produces two ParameterError entries.
    {
        const auto parsed = query_reader.read(make_query("cursor=&limit=999"));
        assert(!parsed.has_value());
        assert(parsed.error().size() == 2);
        assert(parsed.error()[0].name == "cursor");
        assert(parsed.error()[0].code == "empty");
        assert(parsed.error()[1].name == "limit");
        assert(parsed.error()[1].code == "out_of_range");
    }
}

void test_custom_parameter_names_and_specs() {
    const cx::api::CursorPageQuery query_reader({
        .min_limit = 2,
        .default_limit = 10,
        .max_limit = 40,
        .min_cursor_length = 4,
        .max_cursor_length = 64,
        .cursor_param = "after",
        .limit_param = "page_size",
    });

    const auto parsed = query_reader.read(make_query("after=tok_99&page_size=15"));
    assert(parsed.has_value());
    assert(parsed->cursor == std::optional<std::string>{"tok_99"});
    assert(parsed->limit == 15);

    const auto specs = query_reader.specs();
    assert(specs.size() == 2);
    assert(specs[0].name == "after");
    assert(specs[0].location == cx::api::ParameterLocation::query);
    assert(!specs[0].required);
    assert(specs[0].schema.at("type").as<std::string>() == "string");
    assert(specs[0].schema.at("minLength").integer() == 1);
    assert(specs[0].schema.at("maxLength").integer() == 64);
    assert(specs[0].schema.at("x-cx-minBytes").integer() == 4);
    assert(specs[0].schema.at("x-cx-maxBytes").integer() == 64);

    assert(specs[1].name == "page_size");
    assert(specs[1].location == cx::api::ParameterLocation::query);
    assert(!specs[1].required);
    assert(specs[1].schema.at("type").as<std::string>() == "integer");
    assert(specs[1].schema.at("minimum").integer() == 2);
    assert(specs[1].schema.at("maximum").integer() == 40);
    assert(specs[1].schema.at("default").integer() == 10);
}

void test_cursor_page_response_model() {
    const cx::api::CursorPage<int> page_more{
        .items = {1, 2},
        .request = {.cursor = std::nullopt, .limit = 2},
        .next_cursor = std::string{"opaque_2"},
        .has_more = true,
        .total = std::uint64_t{5},
    };
    assert(cx::api::next_cursor(page_more) == std::optional<std::string>{"opaque_2"});

    const cx::api::CursorPage<int> page_end{
        .items = {3},
        .request = {.cursor = std::string{"opaque_2"}, .limit = 2},
        .next_cursor = std::string{"ignored"},
        .has_more = false,
        .total = std::nullopt,
    };
    assert(!cx::api::next_cursor(page_end).has_value());
    assert(!cx::api::next_cursor(std::string{}, true).has_value());
}

void test_add_cursor_paginated_app_integration() {
    cx::api::App app;

    // Reject pre-declared query parameters matching cursor pagination specs.
    {
        cx::api::RouteSpec bad_spec{};
        bad_spec.method = "GET";
        bad_spec.path = "/conflict";
        bad_spec.parameters.push_back(cx::api::ParameterSpec{
            "cursor", cx::api::ParameterLocation::query, false, {}, "existing"});
        const auto res = cx::api::add_cursor_paginated(
            app, std::move(bad_spec), cx::api::CursorPageQuery{},
            [](cx::api::CursorPageRequest) { return make_ok_response("ok"); });
        assert(!res.has_value());
        assert(res.error().code == cx::api::AppErrorCode::invalid_metadata);
    }

    // Normal route registration & OpenAPI metadata.
    {
        cx::api::RouteSpec spec{};
        spec.method = "GET";
        spec.path = "/items";
        spec.operation_id = "list_items";
        const auto added = cx::api::add_cursor_paginated(
            app,
            std::move(spec),
            cx::api::CursorPageQuery({.min_limit = 1, .default_limit = 20, .max_limit = 50, .max_cursor_length = 64}),
            [](const cx::api::RequestContext&, cx::api::CursorPageRequest page) {
                return make_ok_response((page.cursor ? *page.cursor : "<none>") + ":" + std::to_string(page.limit));
            });
        assert(added.has_value());
        assert(app.routes().size() == 1);
        assert(app.routes()[0].parameters.size() == 2);
        assert(app.routes()[0].responses.size() == 3);

        const auto first_page = app.dispatch(make_get_request("/items"));
        assert(first_page.status == 200);
        std::string first_text;
        for (const auto byte : first_page.body) first_text.push_back(static_cast<char>(byte));
        assert(first_text == "<none>:20");

        const auto next_page = app.dispatch(make_get_request("/items?cursor=tok_42&limit=5"));
        assert(next_page.status == 200);
        std::string next_text;
        for (const auto byte : next_page.body) next_text.push_back(static_cast<char>(byte));
        assert(next_text == "tok_42:5");

        const auto empty_cursor = app.dispatch(make_get_request("/items?cursor="));
        assert(empty_cursor.status == 422);
    }
}

} // namespace

int main() {
    test_bounds_validation();
    test_absence_vs_present_empty_and_opaque_cursor();
    test_limit_constraints_and_multi_error_aggregation();
    test_custom_parameter_names_and_specs();
    test_cursor_page_response_model();
    test_add_cursor_paginated_app_integration();
    return 0;
}
