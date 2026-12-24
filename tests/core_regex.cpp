// SPDX-License-Identifier: Apache-2.0
#include <cx/regex.hpp>
#include <stdexcept>
#include <string_view>

namespace {
cx::TextView text(std::string_view value) {
    auto result = cx::TextView::check(value);
    if (!result) throw std::runtime_error("invalid unit-test text");
    return *result;
}
void require(bool condition, const char *message) {
    if (!condition) throw std::runtime_error(message);
}
cx::Regex pattern(std::string_view value, cx::RegexOptions options = {}) {
    auto result = cx::Regex::compile(text(value), options);
    if (!result) throw std::runtime_error("unit-test pattern did not compile");
    return std::move(*result);
}
}

int main() {
    auto assignments = pattern("([a-z]+)=([0-9]+)");
    auto match = assignments.search(text("x alpha=12 beta=34"));
    require(match && match->has_value(), "search finds an assignment");
    require((**match).whole.begin == 2 && (**match).whole.end == 10, "offsets refer to original input");
    require((**match).groups.size() == 2, "groups exclude the whole match");
    require((**match).groups[0].begin == 2 && (**match).groups[0].end == 7, "first capture");
    require((**match).groups[1].begin == 8 && (**match).groups[1].end == 10, "second capture");
    auto not_full = assignments.full_match(text("before alpha=12"));
    require(not_full && !not_full->has_value(), "a normal mismatch is a successful empty result");
    auto all = assignments.find_all(text("alpha=12 beta=34"));
    require(all && all->size() == 2, "find_all returns both assignments");
    auto replaced = assignments.replace(text("alpha=12 beta=34"), text("$2:$1"));
    require(replaced && *replaced == "12:alpha 34:beta", "replacement uses captured groups");
    auto limited_replace = assignments.replace(text("alpha=12 beta=34"), text("x"), 1);
    require(limited_replace && *limited_replace == "x beta=34", "replacement count preserves suffix");
    auto optional = pattern("(a)?b").full_match(text("b"));
    require(optional && optional->has_value() && !(**optional).groups[0].matched,
            "an unmatched optional capture stays distinct from empty capture");
    auto empty = pattern("").find_all(text("ab"));
    require(empty && empty->size() == 3, "empty matches progress through input and terminate");
    auto split = pattern(",").split(text("a,b"));
    require(split && split->size() == 2 && (*split)[0] == "a" && (*split)[1] == "b", "split fields");
    auto byte_offset = pattern("a").search(text("\xc3\xa9" "a"));
    require(byte_offset && byte_offset->has_value() && (**byte_offset).whole.begin == 2,
            "UTF-8 offsets are measured in bytes");
    const char embedded[] = {'a', '\0', 'b'};
    auto nul = pattern("b").search(text(std::string_view(embedded, 3)));
    require(nul && nul->has_value() && (**nul).whole.begin == 2, "embedded NUL does not truncate input");
    cx::RegexOptions insensitive;
    insensitive.ignore_case = true;
    auto folded = pattern("alpha", insensitive).full_match(text("ALPHA"));
    require(folded && folded->has_value(), "ignore-case option");
    auto invalid = cx::Regex::compile(text("("));
    require(!invalid, "malformed pattern returns an error");
    cx::RegexOptions pattern_limit;
    pattern_limit.max_pattern_bytes = 2;
    auto too_long = cx::Regex::compile(text("abc"), pattern_limit);
    require(!too_long && too_long.error().code == cx::RegexErrorCode::pattern_limit, "pattern byte budget");
    cx::RegexOptions input_limit;
    input_limit.max_input_bytes = 2;
    auto too_much_input = pattern("a", input_limit).search(text("abc"));
    require(!too_much_input && too_much_input.error().code == cx::RegexErrorCode::input_limit, "input byte budget");
    auto invalid_start = pattern("a").search(text("a"), 2);
    require(!invalid_start && invalid_start.error().code == cx::RegexErrorCode::invalid_range, "invalid start offset");
    cx::RegexOptions match_limit;
    match_limit.max_matches = 1;
    auto too_many = pattern("a", match_limit).find_all(text("aa"));
    require(!too_many && too_many.error().code == cx::RegexErrorCode::match_limit, "match count budget");
    cx::RegexOptions output_limit;
    output_limit.max_output_bytes = 2;
    auto too_big = pattern("a", output_limit).replace(text("a"), text("xxxx"));
    require(!too_big && too_big.error().code == cx::RegexErrorCode::output_limit, "replacement output budget");
}
