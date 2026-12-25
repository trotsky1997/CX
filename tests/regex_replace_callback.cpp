// SPDX-License-Identifier: Apache-2.0
#include <cx/regex/replace_callback.hpp>

#include <cassert>
#include <string>
#include <vector>

int main() {
    using namespace cx;

    auto compiled = Regex::compile(*TextView::check("([a-z]+)-(\\d+)"));
    assert(compiled);
    Regex regex = std::move(compiled.value());

    std::vector<std::string> seen;
    auto replaced = regex_replace_callback(
        regex, *TextView::check("cat-12 dog-7"),
        [&](TextView whole, const std::vector<TextView>& captures)
            -> Result<std::string, std::string> {
            assert(captures.size() == 3);
            seen.emplace_back(whole.utf8());
            const std::string animal(captures[1].utf8());
            const std::string number(captures[2].utf8());
            return number + ":" + animal;
        });
    assert(replaced);
    assert(replaced.value() == "12:cat 7:dog");
    assert((seen == std::vector<std::string>{"cat-12", "dog-7"}));

    auto empty_compiled = Regex::compile(*TextView::check(""));
    assert(empty_compiled);
    Regex empty_regex = std::move(empty_compiled.value());
    std::size_t empty_calls = 0;
    auto empty_replaced = regex_replace_callback(
        empty_regex, *TextView::check("ab"),
        [&](TextView, const std::vector<TextView>&)
            -> Result<std::string, std::string> {
            ++empty_calls;
            return std::string("_");
        });
    assert(empty_replaced);
    assert(empty_replaced.value() == "_a_b_");
    assert(empty_calls == 3);

    auto callback_error = regex_replace_callback(
        regex, *TextView::check("cat-12"),
        [](TextView, const std::vector<TextView>&)
            -> Result<std::string, std::string> {
            return std::unexpected(std::string("callback failed"));
        });
    assert(!callback_error && callback_error.error().kind==RegexReplaceCallbackError::Kind::callback_error);
    assert(callback_error.error().callback_error=="callback failed");
    return 0;
}
