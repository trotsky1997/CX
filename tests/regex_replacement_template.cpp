// SPDX-License-Identifier: Apache-2.0
#include <cx/regex.hpp>

#include <cassert>
#include <string_view>
#include <variant>

namespace cx::tests {

void regex_replacement_template_source_cases() {
    auto source = TextView::check("<$&> $$ $1 ${2}");
    assert(source);
    auto parsed = ReplacementTemplate::compile(*source);
    assert(parsed);

    RegexMatch match;
    match.whole = RegexCapture{1, 4, true};
    match.groups = {RegexCapture{1, 1, true}, RegexCapture{2, 4, true}};
    auto expanded = parsed->expand(match, "xabcY", 64);
    assert(expanded);
    assert(*expanded == "<abc> $  bc");

    RegexMatch empty_capture;
    empty_capture.whole = RegexCapture{0, 0, true};
    empty_capture.groups = {RegexCapture{0, 0, true}, RegexCapture{0, 0, false}};
    auto empty_template_source = TextView::check("$1|$2");
    assert(empty_template_source);
    auto empty_template = ReplacementTemplate::compile(*empty_template_source);
    assert(empty_template);
    auto empty_result = empty_template->expand(empty_capture, "", 8);
    assert(empty_result && *empty_result == "|");
    auto strict = empty_template->expand(empty_capture, "", 8, MissingCapturePolicy::error);
    assert(!strict && strict.error().code == ReplacementTemplateErrorCode::unmatched_capture);

    auto bad_source = TextView::check("${name}");
    assert(bad_source);
    auto bad = ReplacementTemplate::compile(*bad_source);
    assert(!bad && bad.error().code == ReplacementTemplateErrorCode::invalid_capture_reference);

    auto names=NamedRegex::compile(*TextView::check("(?<id>[0-9]+)(?<tag>x)?")); assert(names);
    auto named=ReplacementTemplate::compile(*TextView::check("$<id>:${tag}:$$"), &*names);
    assert(named); auto owned=replace_template(names->positional(), *TextView::check("2 42x"), *named);
    assert(owned && *owned=="2::$ 42:x:$");
    auto unknown=ReplacementTemplate::compile(*TextView::check("x$<missing>"), &*names);
    assert(!unknown && unknown.error().offset==1);
    auto bounded = parsed->expand(match, "xabcY", 3);
    assert(!bounded && bounded.error().code == ReplacementTemplateErrorCode::output_limit);
}

void regex_replacement_search_cases() {
    const auto pattern = TextView::check("(key)=([a-z]+)");
    const auto format = TextView::check("${2}:$1");
    const auto input = TextView::check("before key=value after key=word!");
    assert(pattern && format && input);
    auto regex = Regex::compile(*pattern);
    auto replacement = ReplacementTemplate::compile(*format);
    assert(regex && replacement);
    auto output = replace_template(*regex, *input, *replacement);
    assert(output && *output == "before value:key after word:key!");
    auto first_only = replace_template(*regex, *input, *replacement, 1);
    assert(first_only && *first_only == "before value:key after key=word!");
    const auto no_match = TextView::check("unchanged");
    auto unchanged = replace_template(*regex, *no_match, *replacement);
    assert(unchanged && *unchanged == "unchanged");

    auto optional = Regex::compile(*TextView::check("(a)?b"));
    auto first_group = ReplacementTemplate::compile(*TextView::check("$1"));
    auto absent = replace_template(*optional, *TextView::check("b"), *first_group,
                                  0, MissingCapturePolicy::error);
    assert(!absent && std::holds_alternative<ReplacementTemplateError>(absent.error()));
    assert(std::get<ReplacementTemplateError>(absent.error()).code ==
           ReplacementTemplateErrorCode::unmatched_capture);

    auto empty = Regex::compile(*TextView::check(""));
    auto separator = ReplacementTemplate::compile(*TextView::check("|"));
    auto unicode = TextView::check("\xc3\xa9\xf0\x9f\x98\x80");
    auto separated = replace_template(*empty, *unicode, *separator);
    assert(separated && *separated == "|\xc3\xa9|\xf0\x9f\x98\x80|");

    RegexOptions limits;
    limits.max_matches = 1;
    auto bounded = Regex::compile(*TextView::check("a"), limits);
    auto too_many = replace_template(*bounded, *TextView::check("aa"), *separator);
    assert(!too_many && std::holds_alternative<RegexError>(too_many.error()));
    assert(std::get<RegexError>(too_many.error()).code == RegexErrorCode::match_limit);
    limits.max_matches = 4;
    limits.max_output_bytes = 2;
    auto output_bounded = Regex::compile(*TextView::check("a"), limits);
    auto too_long = replace_template(*output_bounded, *TextView::check("abc"), *separator);
    assert(!too_long && std::holds_alternative<RegexError>(too_long.error()));
    assert(std::get<RegexError>(too_long.error()).code == RegexErrorCode::output_limit);
}

} // namespace cx::tests

int main() {
    cx::tests::regex_replacement_template_source_cases();
    cx::tests::regex_replacement_search_cases();
}
