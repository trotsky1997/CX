// SPDX-License-Identifier: Apache-2.0
#include "cps.hpp"

#include <catch2/catch_test_macros.hpp>

using cx::cps::export_package;
using cx::cps::parse_package;
using cx::Json;

namespace {
Json description() {
    return {
        {"name", "widgets"},
        {"cps_path", "@prefix@/share/cps/widgets.cps"},
        {"version", "2.4.1"},
        {"default_components", {"core"}},
        {"configurations", {"Debug", "Release"}},
        {"components", {
            {"core", {
                {"type", "archive"},
                {"location", "@prefix@/lib/libwidgets.a"},
                {"link_location", "@prefix@/lib/libwidgets_link.a"},
                {"runtime_location", "@prefix@/bin/widgets-runtime"},
                {"requires", {"base"}},
                {"compile_requires", {"headers"}},
                {"link_requires", {"threads"}},
                {"dyld_requires", {"support"}},
                {"definitions", {{"cpp", {"WIDGETS_CPP=1"}}, {"c", {"WIDGETS_C=1"}}}},
                {"x_extension", {{"enabled", true}}},
                {"configurations", {
                    {"Debug", {
                        {"location", "@prefix@/lib/debug/libwidgets.a"},
                        {"link_flags", {"-Wl,--no-undefined"}}
                    }},
                    {"Release", {
                        {"definitions", {{"cpp", {"NDEBUG"}}}}
                    }}
                }}
            }},
            {"shared", {
                {"type", "dylib"},
                {"location", "@prefix@/lib/libwidgets.so"},
                {"version", "2.4.1"}
            }},
            {"headers", {
                {"type", "interface"},
                {"includes", {"@prefix@/include"}}
            }}
        }}
    };
}
}

TEST_CASE("export_package writes package identity and relocatable path") {
    auto result = export_package(description());
    REQUIRE(result);
    CHECK(result->at("name") == "widgets");
    CHECK(result->at("cps_version") == "0.15");
    CHECK(result->at("cps_path") == "@prefix@/share/cps/widgets.cps");
    CHECK(result->at("version") == "2.4.1");
}

TEST_CASE("export_package preserves supported component types and usage data") {
    auto result = export_package(description());
    REQUIRE(result);
    const auto& components = result->at("components");
    CHECK(components.at("core").at("type") == "archive");
    CHECK(components.at("core").at("link_location") == "@prefix@/lib/libwidgets_link.a");
    CHECK(components.at("core").at("runtime_location") == "@prefix@/bin/widgets-runtime");
    CHECK(components.at("core").at("requires") == Json{"base"});
    CHECK(components.at("core").at("compile_requires") == Json{"headers"});
    CHECK(components.at("core").at("link_requires") == Json{"threads"});
    CHECK(components.at("core").at("dyld_requires") == Json{"support"});
    CHECK(components.at("core").at("definitions").at("cpp") == Json{"WIDGETS_CPP=1"});
    CHECK(components.at("core").at("x_extension").at("enabled") == true);
    CHECK(components.at("shared").at("type") == "dylib");
    CHECK(components.at("shared").at("version") == "2.4.1");
    CHECK(components.at("headers").at("type") == "interface");
}

TEST_CASE("export_package permits per-configuration overrides without type") {
    auto result = export_package(description());
    REQUIRE(result);
    const auto& configs = result->at("components").at("core").at("configurations");
    CHECK(configs.at("Debug").at("location") == "@prefix@/lib/debug/libwidgets.a");
    CHECK_FALSE(configs.at("Debug").contains("type"));
    CHECK(configs.at("Release").at("definitions").at("cpp") == Json{"NDEBUG"});
}

TEST_CASE("exported package parses with its descriptor path") {
    auto result = export_package(description());
    REQUIRE(result);
    auto package = parse_package(*result, "C:/install/share/cps/widgets.cps");
    REQUIRE(package);
    CHECK(package->name == "widgets");
    CHECK(package->version == "2.4.1");
}

TEST_CASE("export_package rejects missing identity, path, and artifact locations") {
    auto input = description();
    input.erase("name");
    CHECK_FALSE(export_package(input));

    input = description();
    input.erase("cps_path");
    CHECK_FALSE(export_package(input));

    input = description();
    input["cps_path"] = "share/widgets.cps";
    CHECK_FALSE(export_package(input));

    input = description();
    input["components"]["core"].erase("location");
    input["components"]["core"].erase("configurations");
    CHECK_FALSE(export_package(input));
}

TEST_CASE("export_package rejects invalid component types and typed overrides") {
    auto input = description();
    input["components"]["core"]["type"] = "unknown";
    CHECK_FALSE(export_package(input));

    input = description();
    input["components"]["core"]["configurations"]["Debug"]["type"] = "archive";
    CHECK_FALSE(export_package(input));
}

TEST_CASE("export_package requires prefix or cps_path, and absolute prefixes") {
    auto input = description();
    input.erase("cps_path");
    CHECK_FALSE(export_package(input));

    input = description();
    input["prefix"] = "relative/install";
    input.erase("cps_path");
    CHECK_FALSE(export_package(input));

    input = description();
    input["prefix"] = "/opt/widgets";
    CHECK_FALSE(export_package(input));
}
