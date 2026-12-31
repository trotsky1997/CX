#include "support/cx/regex/linear.hpp"

#include <cstdlib>
#include <iostream>
#include <string_view>
#include <stop_token>
#include <regex>

namespace {
int fail(int code, std::string_view message) {
    std::cerr << "failure " << code << ": " << message << '\n';
    return code;
}

bool is_error(const auto& result, cx::LinearRegexErrorCode code) {
    return !result && result.error().code == code;
}

bool is_match(const auto& result, std::size_t begin, std::size_t end) {
    return result && result->has_value() && (*result)->begin == begin && (*result)->end == end;
}

bool is_no_match(const auto& result) {
    return result && !result->has_value();
}
}

int main() {
    using cx::LinearRegex;
    using cx::LinearRegexErrorCode;
    using cx::LinearRegexOptions;

    auto literal = LinearRegex::compile("cat");
    if (!literal || !is_match(literal->search("xxcat!"), 2, 5) ||
        !is_match(literal->full_match("cat"), 0, 3) ||
        !is_no_match(literal->full_match("a cat")))
        return fail(1, "literal compile, search, or full_match");

    auto bytes = LinearRegex::compile(".");
    if (!bytes || !is_match(bytes->search("\xC3\xA9"), 0, 1) ||
        !is_match(bytes->search("x\xC3\xA9", 1), 1, 2))
        return fail(2, "matching and offsets are byte-oriented");

    auto empty = LinearRegex::compile("");
    auto empty_branch = LinearRegex::compile("a|");
    // The empty branch matches at the same origin as 'a'. Check the
    // selected extent independently and exercise the empty-only case.
    std::cmatch reference;
    if (!std::regex_search("abc", reference, std::regex("a|")) ||
        reference.position() != 0 || reference.length() != 1 ||
        !empty || !is_match(empty->search("abc"), 0, 0) ||
        !is_match(empty->full_match(""), 0, 0) ||
        !empty_branch || !is_match(empty_branch->search("abc"), 0, 1) ||
        !is_match(empty_branch->search("zzz"), 0, 0))
        return fail(3, "empty pattern or branch");

    auto longest = LinearRegex::compile("a|aa");
    if (!longest || !is_match(longest->search("zaab"), 1, 3))
        return fail(4, "alternation chooses leftmost then longest");

    auto quantifiers = LinearRegex::compile("ab*c+d?");
    if (!quantifiers || !is_match(quantifiers->full_match("accc"), 0, 4) ||
        !is_match(quantifiers->full_match("abbbcccd"), 0, 8) ||
        !is_no_match(quantifiers->full_match("ab")))
        return fail(5, "zero-or-more, one-or-more, and optional quantifiers");

    auto classes = LinearRegex::compile("[a-cx-z]+[^0-9]");
    if (!classes || !is_match(classes->full_match("abcyz!"), 0, 6) ||
        !is_no_match(classes->full_match("abc7")) ||
        !is_no_match(classes->full_match("ad!")))
        return fail(6, "classes, negation, and ranges");

    LinearRegexOptions insensitive;
    insensitive.ignore_case = true;
    auto folded = LinearRegex::compile("[a-z]+", insensitive);
    if (!folded || !is_match(folded->full_match("AbZ"), 0, 3) ||
        !is_no_match(folded->full_match("A_")))
        return fail(7, "ASCII ignore-case matching");

    LinearRegexOptions multiline;
    multiline.multiline = true;
    auto line = LinearRegex::compile("^cat$", multiline);
    if (!line || !is_match(line->search("dog\ncat\nfox"), 4, 7) ||
        !is_no_match(line->search("xcatx")))
        return fail(8, "multiline anchors");

    auto no_newline_dot = LinearRegex::compile(".");
    LinearRegexOptions dotall;
    dotall.dot_matches_newline = true;
    auto newline_dot = LinearRegex::compile(".", dotall);
    if (!no_newline_dot || !newline_dot ||
        !is_no_match(no_newline_dot->full_match("\n")) ||
        !is_match(newline_dot->full_match("\n"), 0, 1))
        return fail(9, "dot newline option");

    auto malformed = LinearRegex::compile("[abc");
    auto trailing_escape = LinearRegex::compile("\\");
    auto dangling_quantifier = LinearRegex::compile("*");
    if (!is_error(malformed, LinearRegexErrorCode::invalid_pattern) ||
        !is_error(trailing_escape, LinearRegexErrorCode::invalid_pattern) ||
        !is_error(dangling_quantifier, LinearRegexErrorCode::invalid_pattern))
        return fail(10, "invalid pattern errors");

    auto backref = LinearRegex::compile("(a)\\1");
    auto lookahead = LinearRegex::compile("(?=a)a");
    auto lookbehind = LinearRegex::compile("(?<=a)b");
    auto counted_repeat = LinearRegex::compile("a{2}");
    if (!is_error(backref, LinearRegexErrorCode::unsupported) ||
        !is_error(lookahead, LinearRegexErrorCode::unsupported) ||
        !is_error(lookbehind, LinearRegexErrorCode::unsupported) ||
        !is_error(LinearRegex::compile("a{2}?"), LinearRegexErrorCode::unsupported) ||
        !counted_repeat || !std::regex_match("aa", std::regex("a{2}")) ||
        std::regex_match("a", std::regex("a{2}")) ||
        !is_match(counted_repeat->full_match("aa"), 0, 2) ||
        !is_no_match(counted_repeat->full_match("a")))
        return fail(11, "backreferences, lookaround, counted and lazy repetition");

    LinearRegexOptions pattern_limited;
    pattern_limited.max_pattern_bytes = 2;
    if (!is_error(LinearRegex::compile("abc", pattern_limited),
                  LinearRegexErrorCode::pattern_limit))
        return fail(12, "pattern byte limit");

    LinearRegexOptions state_limited;
    state_limited.max_states = 1;
    if (!is_error(LinearRegex::compile("a", state_limited),
                  LinearRegexErrorCode::state_limit))
        return fail(13, "compiled state limit");

    LinearRegexOptions input_limited;
    input_limited.max_input_bytes = 2;
    auto bounded_input = LinearRegex::compile("a", input_limited);
    if (!bounded_input || !is_error(bounded_input->search("abc"),
                                    LinearRegexErrorCode::input_limit))
        return fail(14, "input byte limit");

    LinearRegexOptions step_limited;
    step_limited.max_steps = 1;
    auto bounded_steps = LinearRegex::compile("a", step_limited);
    if (!bounded_steps || !is_error(bounded_steps->search("a"),
                                    LinearRegexErrorCode::step_limit))
        return fail(15, "execution step limit");

    auto cancellable = LinearRegex::compile("a*");
    std::stop_source stopped;
    stopped.request_stop();
    if (!cancellable || !is_error(cancellable->search("aaa", 0, stopped.get_token()),
                                  LinearRegexErrorCode::cancelled))
        return fail(16, "pre-cancelled search");

    LinearRegexOptions small_budget;
    small_budget.max_steps = 128;
    small_budget.max_input_bytes = 64;
    auto ambiguous = LinearRegex::compile("(a+)+b", small_budget);
    if (!ambiguous || !is_error(ambiguous->search("aaaaaaaaaaaaaaaa", 0),
                                LinearRegexErrorCode::step_limit))
        return fail(17, "nested ambiguous repetition stays within configured work budget");

    auto invalid_start = LinearRegex::compile("a");
    if (!invalid_start || !is_error(invalid_start->search("a", 2),
                                    LinearRegexErrorCode::invalid_range))
        return fail(18, "search start outside input");

    return 0;
}
