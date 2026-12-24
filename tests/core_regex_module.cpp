// SPDX-License-Identifier: Apache-2.0
import cx.core;
import cx.regex;

#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>

namespace {
cx::TextView text(std::string_view value) {
    auto checked = cx::TextView::check(value);
    if (!checked) throw std::runtime_error("invalid unit-test text");
    return *checked;
}

void require(bool condition, const char *message) {
    if (!condition) throw std::runtime_error(message);
}
}

int main() {
    auto compiled = cx::Regex::compile(text("([a-z]+)=([0-9]+)"));
    require(static_cast<bool>(compiled), "module compile accepts a valid text pattern");
    cx::Regex assignments = std::move(*compiled);

    auto found = assignments.search(text("item alpha=42"));
    require(found && found->has_value(), "module search finds a match");
    const auto &match = **found;
    require(match.whole.begin == 5 && match.whole.end == 13, "match uses original byte offsets");
    require(match.groups.size() == 2, "captures are available through the module interface");
    require(match.groups[0].begin == 5 && match.groups[0].end == 10 && match.groups[0].matched,
            "first capture bounds");
    require(match.groups[1].begin == 11 && match.groups[1].end == 13 && match.groups[1].matched,
            "second capture bounds");

    auto replacement = assignments.replace(text("alpha=42 beta=7"), text("$2:$1"));
    require(replacement && *replacement == "42:alpha 7:beta", "module replacement expands captures");
    auto mismatch = assignments.full_match(text("prefix alpha=42"));
    require(mismatch && !mismatch->has_value(), "ordinary mismatch remains a successful empty result");

    auto malformed = cx::Regex::compile(text("("));
    require(!malformed && malformed.error().code == cx::RegexErrorCode::invalid_pattern,
            "compile error propagates through Result");

    cx::RegexOptions limited;
    limited.max_input_bytes = 2;
    auto valid_pattern = cx::Regex::compile(text("x"), limited);
    require(static_cast<bool>(valid_pattern), "limited pattern compiles");
    auto oversized = valid_pattern->search(text("xxx"));
    require(!oversized && oversized.error().code == cx::RegexErrorCode::input_limit,
            "search resource error propagates through Result");
}
