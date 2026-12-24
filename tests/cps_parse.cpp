// SPDX-License-Identifier: Apache-2.0
#include "cps.hpp"

#include <filesystem>
#include <string>

#include <catch2/catch_test_macros.hpp>

namespace {

using cx::Json;
using cx::Path;

Path descriptor_path() {
    return std::filesystem::path("cps-parse-test") / "share" / "cps" / "Example" / "Example.cps";
}

Json valid_document() {
    return Json{
        {"name", "Example"},
        {"cps_version", "0.15"},
        {"prefix", "../.."},
        {"version", "1.2.3"},
        {"requires", {{"Runtime", {{"version", ">=1.0"}}}}},
        {"components", {
            {"Core", {{"type", "interface"}, {"includes", Json::array{"include"}}}},
            {"Future", {{"type", "future-kind"}, {"vendor_extension", {{"keep", true}}}}}
        }},
        {"vendor_extension", {{"preserve", true}}}
    };
}

} // namespace

TEST_CASE("parse_package accepts a relocatable CPS package and preserves raw data") {
    const Path descriptor = descriptor_path();
    const Json document = valid_document();

    auto parsed = cx::cps::parse_package(document, descriptor);

    REQUIRE(parsed.has_value());
    CHECK(parsed->descriptor == descriptor);
    CHECK(parsed->name == "Example");
    CHECK(parsed->cps_version == "0.15");
    CHECK(parsed->prefix == (descriptor.parent_path() / "../..").lexically_normal());
    CHECK(parsed->requirements == document.at("requires"));
    CHECK(parsed->components.contains("Core"));
    CHECK_FALSE(parsed->components.contains("Future"));
    CHECK(parsed->raw == document);
    CHECK(parsed->raw.at("vendor_extension") == document.at("vendor_extension"));
}

TEST_CASE("parse_package treats null optional fields as absent") {
    Json document = valid_document();
    document["version"] = nullptr;
    document["compat_version"] = nullptr;
    document["version_schema"] = nullptr;
    document["default_components"] = nullptr;
    document["configurations"] = nullptr;
    document["platform"] = nullptr;
    document["requires"] = nullptr;

    auto parsed = cx::cps::parse_package(document, descriptor_path());

    REQUIRE(parsed.has_value());
    CHECK(parsed->version.empty());
    CHECK(parsed->compat_version.empty());
    CHECK(parsed->version_schema == "simple");
    CHECK(parsed->default_components.empty());
    CHECK(parsed->configurations.empty());
    CHECK(parsed->platform == Json::object());
    CHECK(parsed->requirements == Json::object());
}

TEST_CASE("parse_package requires name, cps_version, components, and one prefix spelling") {
    const Path descriptor = descriptor_path();
    Json document = valid_document();

    document.erase("name");
    CHECK_FALSE(cx::cps::parse_package(document, descriptor));
    document = valid_document();
    document.erase("cps_version");
    CHECK_FALSE(cx::cps::parse_package(document, descriptor));
    document = valid_document();
    document.erase("components");
    CHECK_FALSE(cx::cps::parse_package(document, descriptor));
    document = valid_document();
    document.erase("prefix");
    CHECK_FALSE(cx::cps::parse_package(document, descriptor));
    document = valid_document();
    document["cps_path"] = "Example.cps";
    CHECK_FALSE(cx::cps::parse_package(document, descriptor));
    document.erase("prefix");
    CHECK(cx::cps::parse_package(document, descriptor));
}

TEST_CASE("parse_package rejects malformed required and optional field types") {
    const Path descriptor = descriptor_path();
    Json document = valid_document();

    document["name"] = 42;
    CHECK_FALSE(cx::cps::parse_package(document, descriptor));
    document = valid_document();
    document["cps_version"] = "not-a-schema";
    CHECK_FALSE(cx::cps::parse_package(document, descriptor));
    document = valid_document();
    document["components"]["Bad"] = {{"type", 7}};
    CHECK_FALSE(cx::cps::parse_package(document, descriptor));
    document = valid_document();
    document["version"] = 1;
    CHECK_FALSE(cx::cps::parse_package(document, descriptor));
    document = valid_document();
    document["requires"] = Json::array();
    CHECK_FALSE(cx::cps::parse_package(document, descriptor));
}
