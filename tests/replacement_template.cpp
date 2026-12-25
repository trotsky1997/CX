// SPDX-License-Identifier: Apache-2.0
#include <cx/regex.hpp>

#include <cassert>
#include <string>
#include <variant>

namespace {
using namespace cx;

TextView checked_view(std::string_view input) {
    auto checked = TextView::check(input);
    assert(checked);
    return *checked;
}

ReplacementTemplate parse_template(const std::string& source) {
    auto result = ReplacementTemplate::compile(checked_view(source));
    assert(result);
    return std::move(*result);
}

void expect_error(const std::string& source, ReplacementTemplateErrorCode code, std::size_t offset) {
    auto result = ReplacementTemplate::compile(checked_view(source));
    assert(!result);
    const auto& error = result.error();
    assert(error.code == code && error.offset == offset);
}

void expect_text(const Result<std::string, ReplacementTemplateError>& result, const std::string& expected) {
    assert(result);
    assert(*result == expected);
}

void expect_expand_error(const Result<std::string, ReplacementTemplateError>& result,
                         ReplacementTemplateErrorCode code, std::size_t offset) {
    assert(!result);
    const auto& error = result.error();
    assert(error.code == code && error.offset == offset);
}

void test_replacement_templates() {
    // UTF-8 bytes and embedded NUL are treated as bytes throughout.
    const std::string input("\xc3\xa9\0abc", 6);
    RegexMatch match;
    match.whole = {3, 6, true};
    match.groups = {{3, 4, true}, {4, 6, true}, {0, 0, false}};
    auto replacement = parse_template("$$:$2/$1/$0/$3");
    expect_text(replacement.expand(match, input), "$:bc/a/abc/");

    // Parsing owns its literals even when the original source is destroyed.
    auto owned = [] { std::string source = "prefix-$1"; return parse_template(source); }();
    expect_text(owned.expand(match, input), "prefix-a");
    expect_text(parse_template("").expand(match, input), "");
    expect_text(parse_template("$$").expand(match, input), "$");
    const std::string binary("x\0$1", 4);
    expect_text(parse_template(binary).expand(match, input),
                std::string("x\0a", 3));

    expect_error("abc$", ReplacementTemplateErrorCode::invalid_template, 3);
    expect_error("$$x$q", ReplacementTemplateErrorCode::invalid_template, 3);
    expect_error("\xc3\xa9${}", ReplacementTemplateErrorCode::invalid_capture_reference, 2);
    expect_error("${bad", ReplacementTemplateErrorCode::invalid_capture_reference, 0);
    expect_error("${missing}", ReplacementTemplateErrorCode::invalid_capture_reference, 0);
    expect_error("x$999999999999999999999999999999999999999999999999999999",
                 ReplacementTemplateErrorCode::capture_index_overflow, 1);

    const TextView view = checked_view(input);
    expect_expand_error(parse_template("x$4").expand(match, view.utf8()),
                        ReplacementTemplateErrorCode::capture_out_of_range, 1);
    expect_expand_error(parse_template("x$3").expand(match, view.utf8(), 20, MissingCapturePolicy::error),
                        ReplacementTemplateErrorCode::unmatched_capture, 1);
    std::size_t max_bytes = 3;
    expect_text(parse_template("$0").expand(match, view.utf8(), max_bytes), "abc");
    expect_expand_error(parse_template("$0$1").expand(match, view.utf8(), max_bytes),
                        ReplacementTemplateErrorCode::output_limit, 2);
    max_bytes = 0;
    expect_text(parse_template("$3").expand(match, view.utf8(), max_bytes), "");
    expect_expand_error(parse_template("x").expand(match, view.utf8(), max_bytes),
                        ReplacementTemplateErrorCode::output_limit, 0);

    match.groups[0] = {5, 4, true};
    expect_expand_error(parse_template("$1").expand(match, view.utf8()),
                        ReplacementTemplateErrorCode::invalid_match, 0);
    match.groups[0] = {0, 99, true};
    expect_expand_error(parse_template("$1").expand(match, view.utf8()),
                        ReplacementTemplateErrorCode::invalid_match, 0);
}
} // namespace

int main() {
    test_replacement_templates();
}
