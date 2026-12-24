// SPDX-License-Identifier: Apache-2.0
#include "pattern_consumers.hpp"

#include <cstdlib>
#include <iostream>
#include <stdexcept>
#include <string>

namespace {

void check(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

void expect_failure(const std::string& code, const cx::Json& configuration,
                    const cx::Json& context, const cx::Json& overlays) {
    try {
        (void)cx::apply_pattern_overlays(configuration, context, overlays);
    } catch (const cx::internal::Failure& error) {
        check(error.code == code, "unexpected failure code");
        return;
    }
    throw std::runtime_error("expected configuration overlay failure");
}

void run_config_conditional_units() {
    using cx::Json;

    const Json base = {
        {"compiler", {{"flags", Json::array({"-Wall"})}, {"mode", "debug"}}},
        {"target", "default"},
        {"features", Json::array({"core"})}
    };
    const Json context = {
        {"target", "x86_64-linux"},
        {"platform", {{"os", "linux"}, {"arch", "x86_64"}}},
        {"features", Json::array({"core", "threads"})}
    };

    // String patterns are literals. Regex patterns use full matching by default;
    // search=true permits a match inside the field value.
    const Json overlays = Json::array({
        {{"id", "literal-target"},
         {"when", {{"all", Json::array({{{"field", "target"}, {"pattern", "x86_64-linux"}}})}}},
         {"set", {{"target", "literal-hit"}, {"compiler", {{"mode", "release"}}}}}},
        {{"id", "regex-full"},
         {"when", {{"all", Json::array({{{"field", "platform.os"},
                                             {"pattern", {{"regex", "linux"}}}}})}}},
         {"set", {{"compiler", {{"flags", Json::array({"-O2"})}}}}}},
        {{"id", "regex-search"},
         {"when", {{"all", Json::array({{{"field", "target"},
                                             {"pattern", {{"regex", "linux"}, {"search", true}}}}})}}},
         {"set", {{"compiler", {{"mode", "optimized"}}}}}},
        {{"id", "feature-and-platform"},
         {"when", {{"all", Json::array({
             {{"field", "platform.arch"}, {"pattern", "x86_64"}},
             {{"field", "features"}, {"pattern", "threads"}}
         })},
         {"any", Json::array({{{"field", "platform.os"}, {"pattern", "windows"}},
                              {{"field", "platform.os"}, {"pattern", "linux"}}})},
         {"none", Json::array({{{"field", "features"}, {"pattern", "gpu"}}})}}},
         {"set", {{"features", Json::array({"core", "threads", "native"})}}}},
        // A nonmatching overlay is skipped and does not change the current result.
        {{"id", "no-match"},
         {"when", {{"all", Json::array({{{"field", "platform.os"}, {"pattern", "windows"}}})}}},
         {"set", {{"target", "wrong"}}}}
    });

    const Json result = cx::apply_pattern_overlays(base, context, overlays);
    check(result.contains("configuration") && result.contains("applied"),
          "overlay result has the public result shape");
    const Json& applied = result.at("applied");
    check(applied == Json::array({"literal-target", "regex-full", "regex-search",
                                  "feature-and-platform"}),
          "matching overlays are reported in input order");
    const Json& configuration = result.at("configuration");
    check(configuration.at("target") == "literal-hit", "literal target overlay applied");
    check(configuration.at("compiler").at("mode") == "optimized",
          "later matching overlay overrides an earlier value");
    check(configuration.at("compiler").at("flags") == Json::array({"-O2"}),
          "regex overlay updates nested configuration");
    check(configuration.at("features") == Json::array({"core", "threads", "native"}),
          "feature predicate matched an array of strings");
    check(configuration.at("compiler").contains("flags"), "untouched base fields remain present");
    check(base.at("compiler").at("mode") == "debug" &&
          base.at("compiler").at("flags") == Json::array({"-Wall"}) &&
          base.at("target") == "default" &&
          base.at("features") == Json::array({"core"}),
          "applying overlays leaves the base configuration untouched");

    // A full regex does not match a substring; the corresponding search form does.
    const Json full_only = cx::apply_pattern_overlays(
        Json{{"value", "prefix-linux-suffix"}}, context,
        Json::array({{{"id", "full"},
                     {"when", {{"all", Json::array({{{"field", "target"},
                                                          {"pattern", {{"regex", "linux"}}}}})}}},
                     {"set", {{"value", "changed"}}}}}));
    check(full_only.at("applied").empty(), "regex full mode requires a full field match");

    expect_failure("config_overlay_field", base, context,
                   Json::array({{{"when", Json::object()}, {"set", Json::object()},
                                 {"unexpected", true}}}));
    expect_failure("config_overlay_set", base, context,
                   Json::array({{{"when", Json::object()}, {"set", Json::array()}}}));
    expect_failure("config_overlay_new_root", base, context,
                   Json::array({{{"when", Json::object()}, {"set", {{"unsupported", 1}}}}}));

    bool typed_pattern_error = false;
    try {
        (void)cx::apply_pattern_overlays(
            base, context,
            Json::array({{{"when", {{"all", Json::array({
                {{"field", "target"}, {"pattern", {{"regex", "["}}}
            })}}}, {"set", Json::object()}}}));
    } catch (const cx::ConfigPatternError& error) {
        typed_pattern_error = error.field.find("overlays[0].when.all[0].pattern") != std::string::npos;
    }
    check(typed_pattern_error, "invalid regex propagates a typed ConfigPatternError with field context");
}

} // namespace

int main() {
    try {
        run_config_conditional_units();
        return EXIT_SUCCESS;
    } catch (const std::exception& error) {
        std::cerr << "config_conditional_units: " << error.what() << '\n';
        return EXIT_FAILURE;
    }
}
