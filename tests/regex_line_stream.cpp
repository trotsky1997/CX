// SPDX-License-Identifier: Apache-2.0
#include <cx/regex/line_stream.hpp>

#include <cassert>
#include <cstddef>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace {

cx::Bytes bytes(std::string_view value) {
    return std::as_bytes(std::span(value.data(), value.size()));
}

cx::Regex compile(std::string_view pattern) {
    auto result = cx::Regex::compile(*cx::TextView::check(pattern));
    assert(result);
    return std::move(*result);
}

void split_lines_and_own_matches() {
    cx::RegexLineStream stream(compile("(cat)"), 128);
    std::string first = "ca";
    auto a = stream.push(bytes(first));
    assert(a && a->empty());

    std::string second = "t\r";
    auto b = stream.push(bytes(second));
    assert(b && b->empty());

    std::string third = "\ncat\nno";
    auto c = stream.push(bytes(third));
    assert(c && c->size() == 2);
    assert((*c)[0].line_number == 0 && (*c)[1].line_number == 1);
    assert((*c)[1].whole.begin == 5 && (*c)[1].whole.end == 8);
    assert((*c)[0].whole.text == "cat");
    assert((*c)[0].whole.begin == 0 && (*c)[0].whole.end == 3);
    assert((*c)[0].groups.size() == 1);
    assert((*c)[0].groups[0].text == "cat");
    assert((*c)[0].groups[0].begin == 0 && (*c)[0].groups[0].end == 3);

    // Match data owns its text and remains valid after the caller's chunks go away.
    first.clear();
    second.clear();
    third.clear();
    assert((*c)[0].whole.text == "cat");

    auto last = stream.finish();
    assert(last && last->empty()); // final line "no" has no match
}

void final_unterminated_line_and_no_cross_line_match() {
    cx::RegexLineStream stream(compile("alpha.*omega"), 128);
    std::string chunk = "alpha\nomega";
    auto pushed = stream.push(bytes(chunk));
    assert(pushed && pushed->empty());
    auto finished = stream.finish();
    assert(finished && finished->empty());
}

void utf8_may_be_split_between_chunks() {
    cx::RegexLineStream stream(compile("é"), 128);
    const std::string lead("\xC3", 1);
    const std::string tail("\xA9\n", 2);
    auto first = stream.push(bytes(lead));
    assert(first && first->empty());
    auto second = stream.push(bytes(tail));
    assert(second && second->size() == 1);
    assert((*second)[0].whole.text == "é");
    assert((*second)[0].whole.begin == 0 && (*second)[0].whole.end == 2);
}

void line_limit_and_finished_state_are_reported() {
    cx::RegexLineStream stream(compile("x"), 2);
    std::string too_long = "abc";
    auto rejected = stream.push(bytes(too_long));
    assert(!rejected);
    assert(rejected.error().code == cx::RegexLineStreamErrorCode::line_error);

    auto retry=stream.finish(); assert(!retry && retry.error().line_error==rejected.error().line_error);

    cx::RegexLineStream done(compile("x"), 8);
    auto end = done.finish();
    assert(end && end->empty());
    auto after = done.push(bytes(too_long));
    assert(!after);
    assert(after.error().code == cx::RegexLineStreamErrorCode::already_finished);
}

} // namespace

int main() {
    split_lines_and_own_matches();
    final_unterminated_line_and_no_cross_line_match();
    utf8_may_be_split_between_chunks();
    line_limit_and_finished_state_are_reported();
}
