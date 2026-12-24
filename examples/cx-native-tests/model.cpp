// SPDX-License-Identifier: Apache-2.0
#include <cx/model.hpp>
#include <cx/test/runner_main.hpp>
#include <cx/test/unit.hpp>
#include <iostream>
#include <string>
#include <utility>

namespace {

struct Person {
    std::string name;
    std::string city;

    static constexpr auto cx_fields() {
        return cx::model::fields(
            cx::model::field<&Person::name>("name"),
            cx::model::field<&Person::city>("city"));
    }
};

CX_TEST(model, decode_fields) {
    cx::json::object input{{"name", "Ada"}, {"city", "Singapore"}};
    auto person = cx::model::decode<Person>(input);
    CX_REQUIRE(person);
    CX_CHECK(person->name == "Ada");
    CX_CHECK(person->city == "Singapore");
}

CX_TEST(model, encode_fields) {
    Person person{"Ada", "Singapore"};
    auto encoded = cx::model::encode(person);
    CX_REQUIRE(encoded);
    CX_CHECK(encoded->at("name").as<std::string>() == "Ada");
    CX_CHECK(encoded->at("city").as<std::string>() == "Singapore");
}

CX_TEST(model, invalid_fields) {
    cx::json::object input{{"name", 42}, {"city", false}};
    auto person = cx::model::decode<Person>(input);
    CX_CHECK(!person);
}

CX_TEST(model, owns_decoded_strings) {
    auto person = [] {
        cx::json::object input{{"name", "Ada"}, {"city", "Singapore"}};
        return cx::model::decode<Person>(input);
    }();
    CX_REQUIRE(person);
    CX_CHECK(person->name == "Ada");
    CX_CHECK(person->city == "Singapore");
}

} // namespace

int main(int argc, char** argv) {
    return cx::test::run_main(cx::test::registry(), argc, argv, std::cout, std::cerr);
}
