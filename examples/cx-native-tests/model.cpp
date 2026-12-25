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

CX_TEST("model", "decode_fields") {
    cx::json::object input{{"name", "Ada"}, {"city", "Singapore"}};
    auto person = cx::model::validate<Person>(input);
    CX_REQUIRE(person);
    CX_CHECK(person->name == "Ada");
    CX_CHECK(person->city == "Singapore");
    std::cout << "name:" << person->name << ";city:" << person->city << ";";
}

CX_TEST("model", "encode_fields") {
    Person person{"Ada", "Singapore"};
    auto encoded = cx::model::dump(person);
    CX_REQUIRE(encoded);
    CX_CHECK(encoded->at("name").as<std::string>() == "Ada");
    CX_CHECK(encoded->at("city").as<std::string>() == "Singapore");
    std::cout << cx::json::stringify(*encoded);
}

CX_TEST("model", "invalid_fields") {
    cx::json::object input{{"name", 42}, {"city", false}};
    auto person = cx::model::validate<Person>(input);
    CX_REQUIRE(!person);
    CX_CHECK(person.error().errors.size() == 2);
    CX_CHECK(!person.error().truncated);
    std::cout << person.error().json();
}

CX_TEST("model", "owns_decoded_strings") {
    auto person = [] {
        cx::json::object input{{"name", "Ada"}, {"city", "Singapore"}};
        auto owned=cx::model::validate<Person>(input);
        input["name"]=std::string("changed");
        input["city"]=std::string("changed");
        return owned;
    }();
    CX_REQUIRE(person);
    CX_CHECK(person->name == "Ada");
    CX_CHECK(person->city == "Singapore");
    std::cout << "name:" << person->name << ";city:" << person->city << ";";
}

} // namespace

int main(int argc, char** argv) {
    return cx::test::run_main(cx::test::registry(), argc, argv, std::cout, std::cerr);
}
