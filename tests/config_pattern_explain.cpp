// SPDX-License-Identifier: Apache-2.0
#include "../src/config_pattern_explain.hpp"

#include <iostream>
#include <stdexcept>
#include <string>

namespace {

void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

cx::Json rule(const char* selector, const char* action, const char* mode, cx::Json pattern) {
    return cx::Json{{"selector", selector}, {"action", action},
                    {"mode", mode}, {"pattern", std::move(pattern)}};
}

void test_normalization() {
    using cx::normalize_config_pattern_path;
    require(normalize_config_pattern_path("src\\a\\..\\b.cpp") == "src/b.cpp", "separator normalization");
    require(normalize_config_pattern_path("./src//./file.cpp/") == "src/file.cpp", "dot normalization");
    require(normalize_config_pattern_path("../../src/../file") == "../../file", "relative parents");
    require(normalize_config_pattern_path("/../../src/../file") == "/file", "root parents");
    require(normalize_config_pattern_path(".").empty(), "empty relative path");
}

void test_order_and_ownership() {
    cx::ConfigPathPatternExplanation result;
    {
        const auto rules = cx::Json::array({
            rule("other", "include", "glob", "**"),
            rule("sources", "include", "glob", "src/**/*.cpp"),
            rule("sources", "include", "literal", "src/main.cpp"),
            rule("sources", "exclude", "glob", "src/private/**"),
            rule("sources", "exclude", "regex", "src/.*"),
            rule("sources", "exclude", "literal", "src/main.cpp")
        });
        result = cx::explain_config_path_patterns("sources", ".\\src\\main.cpp", rules, "native.rules");
    }
    require(result.selector == "sources", "owned selector");
    require(result.normalized_path == "src/main.cpp", "owned normalized path");
    require(result.has_includes && !result.included, "exclude veto");
    require(result.first_include && result.first_include->index == 1, "first include order");
    require(result.first_exclude && result.first_exclude->index == 4, "first exclude order");
    require(result.first_include->field == "native.rules[1].pattern", "owned field");
    require(result.first_include->pattern == "src/**/*.cpp", "owned pattern");
    require(result.first_exclude->mode == cx::ConfigPathPatternMode::regex, "regex mode");
}

void test_globs_and_literals() {
    const auto rules = cx::Json::array({
        rule("src", "include", "glob", "src/**/file?.cpp"),
        rule("src", "include", "literal", "docs/./README.md")
    });
    auto explain = [&](const char* path) { return cx::explain_config_path_patterns("src", path, rules); };
    require(explain("src/file1.cpp").included, "globstar zero components");
    require(explain("src/a/b/file2.cpp").included, "globstar nested components");
    require(!explain("src/a/file12.cpp").included, "question mark width");
    require(!explain("src/file1.cpp/extra").included, "full path match");
    const auto literal = explain("docs/README.md");
    require(literal.included && literal.first_include && literal.first_include->index == 1, "literal normalization");
    const auto single = cx::Json::array({rule("src", "include", "glob", "src/*.cpp")});
    require(!cx::explain_config_path_patterns("src", "src/a/file.cpp", single).included, "star stays in component");
}

void test_defaults_and_regex() {
    const auto rules = cx::Json::array({
        rule("headers", "exclude", "regex", cx::Json{{"regex", "private"}, {"mode", "search"},
                                                       {"flags", cx::Json::array({"ignore-case"})}}),
        rule("headers", "exclude", "literal", "generated.h")
    });
    const auto normal = cx::explain_config_path_patterns("headers", "public.h", rules);
    require(normal.included && !normal.has_includes && !normal.first_include, "default include");
    const auto excluded = cx::explain_config_path_patterns("headers", "src/PRIVATE.h", rules);
    require(!excluded.included && excluded.first_exclude && excluded.first_exclude->index == 0, "regex search flags");
    const auto other = cx::explain_config_path_patterns("other", "generated.h", rules);
    require(other.included && !other.first_exclude, "selector isolation");
    const auto full = cx::Json::array({rule("x", "include", "regex", "abc")});
    require(cx::explain_config_path_patterns("x", "abc", full).included, "regex full match");
    require(!cx::explain_config_path_patterns("x", "xabc", full).included, "regex full anchor semantics");
}

void test_errors() {
    const auto rules = cx::Json::array({
        rule("x", "include", "literal", "a"),
        rule("other", "include", "regex", cx::Json{{"regex", "a"}, {"mode", "invalid"}})
    });
    try {
        (void)cx::explain_config_path_patterns("x", "a", rules, "native.rules");
        throw std::runtime_error("expected configuration error");
    } catch (const cx::ConfigPatternError& e) {
        require(e.field == "native.rules[1].pattern.mode", "compiler error field");
        require(e.phase == "parse", "compiler error phase");
        require(e.reason == "expected 'full' or 'search'", "compiler error reason");
        require(cx::config_path_pattern_problem(cx::Path{}, e) == cx::config_pattern_problem(cx::Path{}, e),
                "diagnostic shape");
    }
    const auto bad = cx::Json::array({rule("x", "invalid", "literal", "a")});
    try {
        (void)cx::explain_config_path_patterns("x", "a", bad);
        throw std::runtime_error("expected action error");
    } catch (const cx::ConfigPatternError& e) {
        require(e.field == "patterns[0].action", "action error field");
    }
}

} // namespace

int main() {
    try {
        test_normalization();
        test_order_and_ownership();
        test_globs_and_literals();
        test_defaults_and_regex();
        test_errors();
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
