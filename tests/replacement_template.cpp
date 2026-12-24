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
    auto result = ReplacementTemplate::parse(checked_view(source));
    assert(std::holds_alternative<ReplacementTemplate>(result));
    return std::get<ReplacementTemplate>(std::move(result));
}

void expect_error(const std::string& source, ReplacementErrorCode code, std::size_t offset) {
    auto result = ReplacementTemplate::parse(checked_view(source));
    assert(std::holds_alternative<ReplacementError>(result));
    const auto& error = std::get<ReplacementError>(result);
    assert(error.code == code && error.offset == offset);
}

void expect_text(const ReplacementTemplate::ExpandResult& result, const std::string& expected) {
    assert(std::holds_alternative<std::string>(result));
    assert(std::get<std::string>(result) == expected);
}

void expect_expand_error(const ReplacementTemplate::ExpandResult& result,
                         ReplacementErrorCode code, std::size_t offset) {
    assert(std::holds_alternative<ReplacementError>(result));
    const auto& error = std::get<ReplacementError>(result);
    assert(error.code == code && error.offset == offset);
}

void test_replacement_templates() {
    // UTF-8 bytes and embedded NUL are treated as bytes throughout.
    const std::string input("\xc3\xa9\0abc", 6);
    RegexMatch match;
    match.whole = {3, 6, true};
    match.groups = {{3, 4, true}, {4, 6, true}, {0, 0, false}};
    auto replacement = parse_template("$$:$2/$1/$0/$3");
    expect_text(replacement.expand(checked_view(input), match), "$:bc/a/abc/");

    // Parsing owns its literals even when the original source is destroyed.
    auto owned = [] { std::string source = "prefix-$1"; return parse_template(source); }();
    expect_text(owned.expand(checked_view(input), match), "prefix-a");
    expect_text(parse_template("").expand(checked_view(input), match), "");
    expect_text(parse_template("$$").expand(checked_view(input), match), "$");
    const std::string binary("x\0$1", 4);
    expect_text(parse_template(binary).expand(checked_view(input), match),
                std::string("x\0a", 3));

    expect_error("abc$", ReplacementErrorCode::invalid_reference, 3);
    expect_error("$$x$q", ReplacementErrorCode::invalid_reference, 3);
    expect_error("\xc3\xa9${}", ReplacementErrorCode::invalid_reference, 2);
    expect_error("${bad", ReplacementErrorCode::invalid_reference, 0);
    expect_error("${missing}", ReplacementErrorCode::unknown_name, 0);
    expect_error("x$999999999999999999999999999999999999999999999999999999",
                 ReplacementErrorCode::index_overflow, 1);

    const TextView view = checked_view(input);
    expect_expand_error(parse_template("x$4").expand(view, match),
                        ReplacementErrorCode::invalid_reference, 1);
    ReplacementOptions strict;
    strict.unmatched = UnmatchedCapturePolicy::error;
    expect_expand_error(parse_template("x$3").expand(view, match, strict),
                        ReplacementErrorCode::unmatched_capture, 1);
    ReplacementOptions limited;
    limited.max_output_bytes = 3;
    expect_text(parse_template("$0").expand(view, match, limited), "abc");
    expect_expand_error(parse_template("$0$1").expand(view, match, limited),
                        ReplacementErrorCode::output_limit, 2);
    limited.max_output_bytes = 0;
    expect_text(parse_template("$3").expand(view, match, limited), "");
    expect_expand_error(parse_template("x").expand(view, match, limited),
                        ReplacementErrorCode::output_limit, 0);

    match.groups[0] = {5, 4, true};
    expect_expand_error(parse_template("$1").expand(view, match),
                        ReplacementErrorCode::invalid_range, 0);
    match.groups[0] = {0, 99, true};
    expect_expand_error(parse_template("$1").expand(view, match),
                        ReplacementErrorCode::invalid_range, 0);
}
} // namespace

int main() {
    test_replacement_templates();
}
