#include "../support/cx/regex/linear.hpp"
#include <cassert>
#include <string>
#include <string_view>

namespace {
using namespace std::literals;
using cx::LinearRegex;
using cx::LinearRegexErrorCode;

void full(std::string_view pattern, std::string_view input, bool matches) {
    auto re = LinearRegex::compile(pattern);
    assert(re);
    auto result = re->full_match(input);
    assert(result && result->has_value() == matches);
    if (matches) {
        assert((**result).begin == 0);
        assert((**result).end == input.size());
    }
}
void error(std::string_view pattern, LinearRegexErrorCode code, std::size_t offset) {
    auto re = LinearRegex::compile(pattern);
    assert(!re);
    assert(re.error().code == code);
    assert(re.error().offset == offset);
}
void search(std::string_view pattern, std::string_view input,
            std::size_t begin, std::size_t end) {
    auto re = LinearRegex::compile(pattern);
    assert(re);
    auto result = re->search(input);
    assert(result && result->has_value());
    assert((**result).begin == begin && (**result).end == end);
}
}

int main() {
    full("a{0}", "", true);
    full("a{0}", "a", false);
    full("ab{0}c", "ac", true);
    full("(ab|cd){2}", "abcd", true);
    full("(ab|cd){2}", "cdcd", true);
    full("(ab|cd){2}", "ab", false);
    full("(a{2}|b){2}c", "aabbc", false);
    full("(a{2}|b){2}c", "aabb", false);
    full("(a{2}|b){2}c", "aabc", true);
    full("(a{2}|b){2}c", "bbc", true);
    full("[a-c]{2,4}x", "abx", true);
    full("[a-c]{2,4}x", "abcx", true);
    full("[a-c]{2,4}x", "abccx", true);
    full("[a-c]{2,4}x", "ax", false);
    full("[a-c]{2,4}x", "abcccx", false);
    full("a{0,3}b", "b", true);
    full("a{0,3}b", "aaab", true);
    full("a{0,3}b", "aaaab", false);
    full("(ab){0,}c", "c", true);
    full("(ab){0,}c", "abababc", true);
    full("(ab){2,}c", "abc", false);
    full("(ab){2,}c", "abababc", true);
    full("^a{2}$", "aa", true);
    full("^a{2}$", "aaa", false);
    full("\\{{2}\\}", "{{}", true);
    full("[{}]{2}", "{}", true);
    full("(a?){3}", "aa", true);
    full("(a|){0,}b", "aaab", true);
    full(".{2}", "\0\xff"sv, true);
    full("\\d{2,3}", "123", true);
    search("a{2,4}", "zaaaaaz", 1, 5);
    search("(ab|aba){1,2}", "zababa!", 1, 6);
    search("a{0,2}", "baa", 0, 0);

    cx::LinearRegexOptions folded;
    folded.ignore_case = true;
    auto insensitive = LinearRegex::compile("[a-c]{2}", folded);
    assert(insensitive);
    auto matched = insensitive->full_match("Ab");
    assert(matched && matched->has_value());

    using E = LinearRegexErrorCode;
    error("{2}", E::invalid_pattern, 0);
    error("a{}", E::invalid_pattern, 2);
    error("a{,2}", E::invalid_pattern, 2);
    error("a{2", E::invalid_pattern, 3);
    error("a{2,", E::invalid_pattern, 4);
    error("a{2,x}", E::invalid_pattern, 4);
    error("a{2,3x}", E::invalid_pattern, 5);
    error("a{4,2}", E::invalid_range, 4);
    error("a{2}?", E::unsupported, 4);
    error("a{1,3}?", E::unsupported, 6);
    error("a{1}{2}", E::invalid_pattern, 4);
    error("a**", E::invalid_pattern, 2);
    error("a*?", E::unsupported, 2);
    error("a{9999999999999999999999999999999999999999}", E::invalid_pattern,
          2 + std::to_string(static_cast<unsigned long long>(
              std::numeric_limits<std::size_t>::max())).size() - 1);

    cx::LinearRegexOptions limited;
    limited.max_states = 8;
    auto too_many = LinearRegex::compile("(ab){1000000}", limited);
    assert(!too_many && too_many.error().code == E::state_limit);
    assert(too_many.error().offset == 4);
    auto nested = LinearRegex::compile("(a{4}){4}", limited);
    assert(!nested && nested.error().code == E::state_limit);
    limited.max_states = 1;
    auto no_accept = LinearRegex::compile("a{0}", limited);
    assert(!no_accept && no_accept.error().code == E::state_limit);
    limited.max_pattern_bytes = 3;
    auto long_pattern = LinearRegex::compile("a{20}", limited);
    assert(!long_pattern && long_pattern.error().code == E::pattern_limit);
    assert(long_pattern.error().offset == 3);
}
