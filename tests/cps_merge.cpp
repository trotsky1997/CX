// SPDX-License-Identifier: Apache-2.0
#include "cps.hpp"

#include <catch2/catch_test_macros.hpp>

using namespace cx;
using namespace cx::cps;

TEST_CASE("CPS 0.15 merges common base, ordinary appendix, and Foo@Debug configuration") {
    const Json base = {
        {"cps_version", "0.15.0"}, {"name", "Foo"}, {"version", "1.2.3"},
        {"configurations", Json::array({"Release", "Debug"})},
        {"components", {
            {"core", {{"type", "archive"}, {"location", "lib/core.a"},
                       {"includes", Json::array({"include"})}}}
        }}
    };
    const Json appendix = {
        {"components", {{"core", {{"definitions", Json::array({"FOO=1"})}}}}},
        {"requirements", {{"packages", Json::array()}}}
    };
    const Json debug = {
        {"name", "Foo"},
        {"components", {{"core", {{"location", "lib/cored.a"},
            {"compile_features", Json::array({"cxx_std_20"})}}}}
    };
    const auto result = merge_documents(base, {
        {Path("Foo-extra.cps"), appendix}, {Path("Foo@Debug.cps"), debug}
    });
    REQUIRE(result);
    CHECK((*result)["name"] == "Foo");
    CHECK((*result)["components"]["core"]["type"] == "archive");
    CHECK((*result)["components"]["core"]["location"] == "lib/core.a");
    CHECK((*result)["components"]["core"]["definitions"] == Json::array({"FOO=1"}));
    CHECK((*result)["components"]["core"]["configurations"]["Debug"]["location"] == "lib/cored.a");
    CHECK((*result)["components"]["core"]["configurations"]["Debug"]["compile_features"] == Json::array({"cxx_std_20"}));
}

TEST_CASE("CPS merge rejects conflicting duplicate values") {
    const Json base = {{"name", "Foo"}, {"components", {{"core", {{"type", "interface"}}}}}};
    const auto result = merge_documents(base, {
        {Path("Foo-one.cps"), {{"components", {{"core", {{"includes", Json::array({"a"})}}}}}}},
        {Path("Foo-two.cps"), {{"components", {{"core", {{"includes", Json::array({"b"})}}}}}}}
    });
    REQUIRE_FALSE(result);
    CHECK(result.error().code == "merge-conflict");
}

TEST_CASE("CPS configuration merge rejects type overrides") {
    const Json base = {{"name", "Foo"}, {"components", {{"core", {{"type", "interface"}}}}}};
    const auto result = merge_documents(base, {{Path("Foo@Debug.cps"),
        {{"components", {{"core", {{"type", "archive"}}}}}}}});
    REQUIRE_FALSE(result);
    CHECK(result.error().code == "invalid-appendix");
}
