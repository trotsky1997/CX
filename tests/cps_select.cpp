// SPDX-License-Identifier: Apache-2.0
#include "cps.hpp"

#include <catch2/catch_test_macros.hpp>

using namespace cx;
using namespace cx::cps;

TEST_CASE("CPS selection applies selected attributes and null suppresses base values") {
    Package package;
    package.name = "Foo";
    package.descriptor = Path("Foo.cps");
    package.configurations = {"Release", "Debug"};
    package.components = {{"core", {
        {"type", "archive"}, {"location", "lib/core.a"}, {"includes", Json::array({"include"})},
        {"configurations", {{"Debug", {{"location", "lib/cored.a"},
            {"includes", nullptr}, {"definitions", Json::array({"DEBUG"})}}}}
    }}};

    const auto selected = select_component(package, "core", {"Debug", "Release"});
    REQUIRE(selected);
    CHECK(selected->configuration == "Debug");
    CHECK(selected->attributes["location"] == "lib/cored.a");
    CHECK(selected->attributes["includes"].is_null());
    CHECK(selected->attributes["definitions"] == Json::array({"DEBUG"}));
    CHECK_FALSE(selected->attributes.contains("configurations"));
}

TEST_CASE("CPS selection honors explicit configuration over preferences") {
    Package package;
    package.name = "Foo";
    package.configurations = {"Release", "Debug"};
    package.components = {{"core", {{"type", "interface"}, {"configurations", {
        {"Debug", {{"definitions", Json::array({"DEBUG"})}}},
        {"Release", {{"definitions", Json::array({"NDEBUG"})}}}
    }}}}};
    const auto selected = select_component(package, "core", {"Debug"}, "Release");
    REQUIRE(selected);
    CHECK(selected->configuration == "Release");
    CHECK(selected->attributes["definitions"] == Json::array({"NDEBUG"}));
}
