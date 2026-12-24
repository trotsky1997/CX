// SPDX-License-Identifier: Apache-2.0
#include <cx/regex/tokenize.hpp>

#include <array>
#include <cstdlib>
#include <iostream>
#include <string>
#include <utility>
#include <variant>

namespace {

void require(bool condition, const char* message) {
    if (!condition) {
        std::cerr << "Test failed: " << message << '\n';
        std::exit(1);
    }
}

cx::RegexTokenizer build(std::span<const cx::TokenPattern> patterns,
                         cx::TokenizeLimits limits = {}) {
    auto compiled = cx::RegexTokenizer::compile(patterns, limits);
    require(std::holds_alternative<cx::RegexTokenizer>(compiled), "compile succeeds");
    return std::move(std::get<cx::RegexTokenizer>(compiled));
}

void expect_error(const cx::TokenizeResult& result, cx::TokenizeErrorCode code,
                  std::size_t offset) {
    require(std::holds_alternative<cx::TokenizeError>(result), "expected error");
    const auto& error = std::get<cx::TokenizeError>(result);
    require(error.code == code && error.offset == offset, "error code and offset");
}

void longest_and_priority() {
    const std::array patterns{
        cx::TokenPattern{"short", "a"},
        cx::TokenPattern{"alternative", "a|ab"},
        cx::TokenPattern{"tie", "ab"},
        cx::TokenPattern{"space", " +"}
    };
    auto lexer = build(patterns);
    auto result = lexer.tokenize("ab a");
    require(std::holds_alternative<cx::TokenList>(result), "tokenize succeeds");
    const auto& tokens = std::get<cx::TokenList>(result);
    require(tokens.size() == 3, "three tokens");
    require(tokens[0].name == "alternative" && tokens[0].pattern_index == 1,
            "longest alternative and ordered tie");
    require(tokens[0].whole.matched && tokens[0].whole.begin == 0 &&
            tokens[0].whole.end == 2, "first range");
    require(tokens[1].name == "space" && tokens[1].whole.begin == 2 &&
            tokens[1].whole.end == 3, "space range");
    require(tokens[2].name == "short" && tokens[2].whole.begin == 3 &&
            tokens[2].whole.end == 4, "last range");
}

void captures_and_lifetime() {
    auto lexer = [] {
        std::string name = "word";
        std::string pattern = "([a-z]+)([0-9]+)?";
        const std::array specs{cx::TokenPattern{name, pattern},
                               cx::TokenPattern{"space", " +"}};
        return build(specs);
    }();
    cx::TokenList tokens;
    {
        std::string input = "abc12 def";
        auto result = lexer.tokenize(input);
        require(std::holds_alternative<cx::TokenList>(result), "capture tokenize");
        tokens = std::move(std::get<cx::TokenList>(result));
    }
    require(tokens.size() == 3 && tokens[2].name == "word", "owned names");
    require(tokens[0].groups.size() == 2 && tokens[2].groups.size() == 2,
            "stable group count");
    require(tokens[0].groups[0].matched && tokens[0].groups[0].begin == 0 &&
            tokens[0].groups[0].end == 3, "first group");
    require(tokens[0].groups[1].matched && tokens[0].groups[1].begin == 3 &&
            tokens[0].groups[1].end == 5, "second group");
    require(tokens[2].groups[0].matched && tokens[2].groups[0].begin == 6 &&
            tokens[2].groups[0].end == 9, "absolute group offsets");
    require(!tokens[2].groups[1].matched, "optional unmatched group");
}

void errors_and_limits() {
    const std::array patterns{cx::TokenPattern{"a", "a"},
                              cx::TokenPattern{"empty", "b*"}};
    auto lexer = build(patterns);
    expect_error(lexer.tokenize("a!"), cx::TokenizeErrorCode::zero_length, 1);
    auto one = build(std::span<const cx::TokenPattern>(patterns.data(), 1));
    expect_error(one.tokenize("a!"), cx::TokenizeErrorCode::no_match, 1);
    auto empty = one.tokenize("");
    require(std::holds_alternative<cx::TokenList>(empty) &&
            std::get<cx::TokenList>(empty).empty(), "empty input");
    cx::TokenizeLimits limits;
    limits.max_tokens = 1;
    auto bounded = build(std::span<const cx::TokenPattern>(patterns.data(), 1), limits);
    expect_error(bounded.tokenize("aa"), cx::TokenizeErrorCode::token_limit, 1);
    limits.max_input_bytes = 1;
    auto small = build(patterns, limits);
    expect_error(small.tokenize("aa"), cx::TokenizeErrorCode::input_limit, 0);
    limits.max_match_attempts = 0;
    auto no_attempts = build(patterns, limits);
    expect_error(no_attempts.tokenize("a"), cx::TokenizeErrorCode::attempt_limit, 0);
}

void compile_errors() {
    const std::array duplicate{cx::TokenPattern{"same", "a"},
                               cx::TokenPattern{"same", "b"}};
    auto result = cx::RegexTokenizer::compile(duplicate);
    require(std::holds_alternative<cx::TokenizeError>(result), "duplicate rejected");
    const auto& error = std::get<cx::TokenizeError>(result);
    require(error.code == cx::TokenizeErrorCode::duplicate_name &&
            error.has_pattern_index && error.pattern_index == 1, "duplicate index");
    const std::array invalid{cx::TokenPattern{"broken", "("}};
    auto bad = cx::RegexTokenizer::compile(invalid);
    require(std::holds_alternative<cx::TokenizeError>(bad) &&
            std::get<cx::TokenizeError>(bad).code == cx::TokenizeErrorCode::compile_error,
            "invalid regex rejected");
    auto none = cx::RegexTokenizer::compile({});
    require(std::holds_alternative<cx::TokenizeError>(none) &&
            std::get<cx::TokenizeError>(none).code == cx::TokenizeErrorCode::empty_patterns,
            "empty pattern list rejected");
    const std::array unnamed{cx::TokenPattern{"", "a"}};
    auto no_name = cx::RegexTokenizer::compile(unnamed);
    require(std::holds_alternative<cx::TokenizeError>(no_name) &&
            std::get<cx::TokenizeError>(no_name).code == cx::TokenizeErrorCode::invalid_name,
            "empty name rejected");
}

} // namespace

int main() {
    longest_and_priority();
    captures_and_lifetime();
    errors_and_limits();
    compile_errors();
    return 0;
}
