// SPDX-License-Identifier: Apache-2.0
#include <cx/test/detail/named_case_glob.hpp>
#include <cassert>

int main() {
    using cx::test::detail::named_case_glob_matches;
    assert(named_case_glob_matches("*", "*value"));
    assert(named_case_glob_matches("suite*end", "suite*middleend"));
    assert(named_case_glob_matches("*?end", "*middleend"));
    assert(named_case_glob_matches("a**b", "a***b"));
    assert(named_case_glob_matches("**", ""));
    assert(named_case_glob_matches("", ""));
    assert(!named_case_glob_matches("?", ""));
    assert(!named_case_glob_matches("a?b", "a**b"));
    assert(named_case_glob_matches("a?b", "a*b"));
    assert(named_case_glob_matches("x.[y]", "x.[y]"));
    assert(!named_case_glob_matches("x.[y]", "xay"));
    assert(!named_case_glob_matches("*end", "*ending"));
    assert(!named_case_glob_matches("a", "ab"));
    // A failed candidate suffix must retry the last wildcard and may not
    // accept an otherwise matching substring with trailing or leading bytes.
    assert(named_case_glob_matches("a*bc*end", "abcXbcYendZend"));
    assert(named_case_glob_matches("a*bc*end", "abcend"));
    assert(!named_case_glob_matches("a*bc*end", "xabcend"));
    assert(!named_case_glob_matches("a*bc*end", "abcendx"));
    assert(!named_case_glob_matches("a*bc*end", "aXXendbc"));
    // Backslash is ordinary punctuation, not a glob escape.
    assert(named_case_glob_matches(R"(a\*)", R"(a\suffix)"));
    assert(!named_case_glob_matches(R"(a\*)", "a*"));
    assert(named_case_glob_matches("**?**?", "12"));
    assert(!named_case_glob_matches("**?**?", "1"));
}
