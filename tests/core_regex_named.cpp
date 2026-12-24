// SPDX-License-Identifier: Apache-2.0

#include <cx/regex/named.hpp>

#include <cassert>
#include <string_view>

namespace {
using namespace cx;

TextView text(std::string_view value) {
    auto checked = TextView::check(value);
    assert(checked);
    return *checked;
}

void nested_named_groups_keep_numbering_and_participation() {
    auto regex = NamedRegex::compile(text("(?<outer>a(?<inner>b)?)(c)"));
    assert(regex);
    auto match = regex->full_match(text("abc"));
    assert(match && match->has_value());
    const RegexMatch& result = **match;
    assert(result.groups.size() == 3);
    assert(result.groups[0].matched && result.groups[0].begin == 0 && result.groups[0].end == 2);
    assert(result.groups[1].matched && result.groups[1].begin == 1 && result.groups[1].end == 2);
    assert(result.groups[2].matched && result.groups[2].begin == 2 && result.groups[2].end == 3);
    assert(regex->group_index("outer") == 1);
    assert(regex->group_index("inner") == 2);
    assert(regex->capture(result, "inner")->begin == 1);

    auto absent = regex->full_match(text("ac"));
    assert(absent && absent->has_value());
    assert(!regex->capture(**absent, "inner"));
}

void escaped_class_and_assertion_syntax_is_preserved() {
    auto regex = NamedRegex::compile(text(R"(\(\?\<fake\>\)[(?<literal>\]])(?=x)(?:x))"));
    assert(regex);
    auto found = regex->search(text("(?<fake>)[x"));
    assert(found && found->has_value());
    assert(regex->capture(**found, "literal")->matched);
}

void invalid_names_and_unsupported_constructs_report_errors() {
    for (std::string_view pattern : {"(?<x>a)(?<x>b)", "(?<1x>a)", "(?<x-y>a)",
                                     "(?<=a)b", "(?<!a)b", "\\k<x>"}) {
        auto regex = NamedRegex::compile(text(pattern));
        assert(!regex);
        assert(regex.error().code == RegexErrorCode::invalid_pattern);
        assert(regex.error().has_offset);
    }
}

void ordinary_numeric_matching_remains_available() {
    auto regex = NamedRegex::compile(text("(?<word>[a-z]+)-(\\d+)"));
    assert(regex);
    auto match = regex->full_match(text("abc-42"));
    assert(match && match->has_value());
    const RegexMatch& result = **match;
    assert(result.groups.size() == 2);
    assert(result.groups[1].matched && result.groups[1].begin == 4 && result.groups[1].end == 6);
}

} // namespace

int main() {
    nested_named_groups_keep_numbering_and_participation();
    escaped_class_and_assertion_syntax_is_preserved();
    invalid_names_and_unsupported_constructs_report_errors();
    ordinary_numeric_matching_remains_available();
}
