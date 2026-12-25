// SPDX-License-Identifier: Apache-2.0
#include <cx/api/typed_repeated_query.hpp>
#include <cx/http/query.hpp>

#include <cassert>
#include <string>
#include <tuple>
#include <vector>

int main() {
    auto query = cx::http::Query::parse_utf8("tag=first&tag=&tag=last&n=12&n=-3&flag=true");
    assert(query);

    auto result = cx::api::extract_repeated_query(*query,
        cx::api::repeated_query<int>("n", true),
        cx::api::repeated_query<std::string>("tag"),
        cx::api::repeated_query<bool>("flag"),
        cx::api::repeated_query<int>("absent"));
    assert(result);
    assert((std::get<0>(*result) == std::vector<int>{12, -3}));
    assert((std::get<1>(*result) == std::vector<std::string>{"first", "", "last"}));
    assert((std::get<2>(*result) == std::vector<bool>{true}));
    assert(std::get<3>(*result).empty());

    auto missing = cx::api::repeated_query_parameter<int>(*query, "absent", true);
    assert(!missing && missing.error().size() == 1);
    assert(missing.error()[0].location == "query");
    assert(missing.error()[0].name == "absent");
    assert(missing.error()[0].code == "missing");

    auto invalid_query = cx::http::Query::parse_utf8("b=bad&a=12x&a=&b=false&a=7");
    assert(invalid_query);
    auto errors = cx::api::extract_repeated_query(*invalid_query,
        cx::api::repeated_query<int>("a"),
        cx::api::repeated_query<bool>("b"));
    assert(!errors && errors.error().size() == 3);
    assert(errors.error()[0].name == "a");
    assert(errors.error()[0].code == "invalid_integer");
    assert(errors.error()[0].offset == 2);
    assert(errors.error()[1].name == "a");
    assert(errors.error()[1].offset == 0);
    assert(errors.error()[2].name == "b");
    assert(errors.error()[2].code == "invalid_boolean");

    auto bare_query = cx::http::Query::parse_utf8("x&x=&x=value");
    assert(bare_query);
    auto bare = cx::api::repeated_query_parameter<std::string>(*bare_query, "x");
    assert(!bare && bare.error().size() == 1);
    assert(bare.error()[0].code == "missing_value");

    // Extraction owns decoded values, not the encoded query or its entries.
    std::string encoded = "x=%E2%98%83&x=a+b&x=a%2Bb";
    auto plus_query = cx::http::Query::parse_utf8(encoded, {.plus_as_space = true});
    assert(plus_query);
    auto owned = cx::api::repeated_query_parameter<std::string>(*plus_query, "x", true);
    assert(owned && (*owned == std::vector<std::string>{"\xE2\x98\x83", "a b", "a+b"}));
    encoded.assign("changed");
    plus_query->clear();
    assert((*owned == std::vector<std::string>{"\xE2\x98\x83", "a b", "a+b"}));

    // An all-invalid required parameter reports only its actual errors,
    // not an extra synthetic "missing"; offsets refer to decoded bytes.
    auto malformed_values = cx::http::Query::parse_utf8("n=%31%32x&n&n=%2B");
    assert(malformed_values);
    auto failed_values = cx::api::repeated_query_parameter<int>(*malformed_values, "n", true);
    assert(!failed_values && failed_values.error().size() == 3);
    assert(failed_values.error()[0].code == "invalid_integer" && failed_values.error()[0].offset == 2);
    assert(failed_values.error()[1].code == "missing_value");
    assert(failed_values.error()[2].code == "invalid_integer");
    auto malformed_encoding = cx::http::Query::parse_utf8("n=%G1");
    assert(!malformed_encoding && malformed_encoding.error() == cx::http::QueryError::invalid_percent_encoding);

    auto encoded_query = cx::http::Query::parse_utf8("x=a%20b&x=%2C&X=other");
    assert(encoded_query);
    auto decoded = cx::api::repeated_query_parameter<std::string>(*encoded_query, "x");
    assert(decoded && (*decoded == std::vector<std::string>{"a b", ","}));
}
