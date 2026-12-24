// SPDX-License-Identifier: Apache-2.0
#include <cx/regex/linear_ops.hpp>

#include <cassert>
#include <stop_token>
#include <string>
#include <vector>

int main() {
    using namespace cx;
    using Code = LinearRegexOpsErrorCode;

    auto anchor = LinearRegex::compile("^");
    assert(anchor);
    auto anchored = linear_regex_find_all(*anchor, "abc");
    assert(anchored && anchored->size() == 1);
    assert((*anchored)[0].begin == 0 && (*anchored)[0].end == 0);

    auto end = LinearRegex::compile("$");
    assert(end);
    auto at_end = linear_regex_find_all(*end, "abc");
    assert(at_end && at_end->size() == 1);
    assert((*at_end)[0].begin == 3 && (*at_end)[0].end == 3);

    auto empty = LinearRegex::compile("");
    assert(empty);
    const std::string bytes("\xC3\xA9", 2);
    auto positions = linear_regex_find_all(*empty, bytes);
    assert(positions && positions->size() == 3);
    for (std::size_t i = 0; i < positions->size(); ++i) {
        assert((*positions)[i].begin == i && (*positions)[i].end == i);
    }
    auto parts = linear_regex_split(*empty, "ab");
    assert(parts && (*parts == std::vector<std::string>{"", "a", "b", ""}));
    auto inserted = linear_regex_replace(*empty, "ab", {"-", false});
    assert(inserted && *inserted == "-a-b-");
    auto empty_input = linear_regex_split(*empty, "");
    assert(empty_input && (*empty_input == std::vector<std::string>{"", ""}));

    auto letters = LinearRegex::compile("a+");
    assert(letters);
    auto matches = linear_regex_find_all(*letters, "xaa ya");
    assert(matches && matches->size() == 2);
    assert((*matches)[0].begin == 1 && (*matches)[0].end == 3);
    assert((*matches)[1].begin == 5 && (*matches)[1].end == 6);
    auto replaced = linear_regex_replace(*letters, "xaa ya", {"$1:", true});
    assert(replaced && *replaced == "x$1:aa y$1:a");
    auto literal = linear_regex_replace(*letters, "aa", {"$&", false});
    assert(literal && *literal == "$&");

    std::stop_source source;
    source.request_stop();
    auto cancelled = linear_regex_find_all(*letters, "aaa", {}, source.get_token());
    assert(!cancelled && cancelled.error().code == Code::cancelled);
    auto cancelled_split = linear_regex_split(*letters, "", {}, source.get_token());
    assert(!cancelled_split && cancelled_split.error().code == Code::cancelled);
    auto cancelled_replace = linear_regex_replace(*letters, "", {}, {}, source.get_token());
    assert(!cancelled_replace && cancelled_replace.error().code == Code::cancelled);

    LinearRegexOpsOptions limits;
    limits.max_matches = 1;
    auto too_many = linear_regex_find_all(*letters, "a a", limits);
    assert(!too_many && too_many.error().code == Code::match_limit && too_many.error().offset == 2);
    auto too_many_parts = linear_regex_split(*letters, "a a", limits);
    assert(!too_many_parts && too_many_parts.error().code == Code::match_limit);
    auto too_many_replacements = linear_regex_replace(*letters, "a a", {}, limits);
    assert(!too_many_replacements && too_many_replacements.error().code == Code::match_limit);
    limits.max_matches = 0;
    auto none = linear_regex_find_all(*letters, "xyz", limits);
    assert(none && none->empty());
    auto zero = linear_regex_find_all(*letters, "a", limits);
    assert(!zero && zero.error().code == Code::match_limit);

    limits.max_matches = 10;
    limits.max_output_bytes = 2;
    auto split_limit = linear_regex_split(*letters, "xayz", limits);
    assert(!split_limit && split_limit.error().code == Code::output_limit);
    auto replace_limit = linear_regex_replace(*letters, "aa", {"x", true}, limits);
    assert(!replace_limit && replace_limit.error().code == Code::output_limit);
    auto suffix_limit = linear_regex_replace(*letters, "xyz", {}, limits);
    assert(!suffix_limit && suffix_limit.error().code == Code::output_limit);
    auto boundary = linear_regex_replace(*letters, "aa", {"xy", false}, limits);
    assert(boundary && *boundary == "xy");

    LinearRegexOptions engine_options;
    engine_options.max_input_bytes = 1;
    auto bounded = LinearRegex::compile("a", engine_options);
    assert(bounded);
    auto engine_failure = linear_regex_find_all(*bounded, "aa");
    assert(!engine_failure && engine_failure.error().code == Code::engine_error);
    assert(engine_failure.error().engine_error);
    assert(engine_failure.error().engine_error->code == LinearRegexErrorCode::input_limit);
    assert(engine_failure.error().offset == 1);
}
