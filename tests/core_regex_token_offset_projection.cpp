// SPDX-License-Identifier: Apache-2.0
#include <cx/regex/token_offset_projection.hpp>

#include <array>
#include <cassert>
#include <string>
#include <variant>

// Source-only tests. The parent test runner may invoke this function.
void test_core_regex_token_offset_projection() {
    using namespace cx;
    {
        std::string source = ",abc,def,";
        const std::array patterns{TokenPattern{"word", "[a-z]+"}, TokenPattern{"comma", ","}};
        auto compiled = RegexTokenizer::compile(patterns);
        assert(std::holds_alternative<RegexTokenizer>(compiled));
        auto projected = TokenOffsetProjection::tokenize(std::get<RegexTokenizer>(compiled), source);
        assert(projected);
        source.clear();
        assert(projected->source() == ",abc,def,");
        assert(projected->tokens().size() == 5);
        assert(projected->gaps().empty());
        assert(projected->token_text(1) == "abc");
        assert(projected->tokens()[3].token.whole.begin == 5);
    }
    {
        // Project a selected token list to represent delimiters as gaps.
        const TokenList tokens{
            {"word", 0, {1, 4, true}, {{1, 4, true}, {0, 0, false}, {4, 4, true}}},
            {"word", 0, {5, 8, true}, {}}
        };
        auto p = TokenOffsetProjection::project(",abc,def,", tokens);
        assert(p && p->gaps().size() == 3);
        assert(p->text(p->gaps()[0]) == ",");
        assert(p->text(p->gaps()[1]) == ",");
        assert(p->text(p->gaps()[2]) == ",");
        assert(p->capture_text(0, 0) == "abc");
        assert(p->capture_text(0, 1) == "abc");
        assert(!p->capture_text(0, 2));
        assert(p->capture_text(0, 3) == "");
        assert(!p->capture_text(0, 4));
        assert(!p->token_text(2));
    }
    {
        const TokenList tokens{
            {"empty", 0, {0, 0, true}, {}},
            {"word", 1, {1, 2, true}, {}},
            {"empty", 0, {2, 2, true}, {}}
        };
        auto keep = TokenOffsetProjection::project(",x,", tokens, EmptyTokenPolicy::keep);
        auto skip = TokenOffsetProjection::project(",x,", tokens, EmptyTokenPolicy::skip);
        auto reject = TokenOffsetProjection::project(",x,", tokens, EmptyTokenPolicy::reject);
        assert(keep && keep->tokens().size() == 3);
        assert(keep->token_text(0) == "");
        assert(skip && skip->tokens().size() == 1);
        assert(skip->tokens()[0].source_index == 1);
        assert(skip->gaps().size() == 2);
        assert(!reject && reject.error().code == TokenOffsetErrorCode::empty_token);
        assert(reject.error().token_index == 0);
    }
    {
        // UTF-8 bytes for é and 中, independent of the source file encoding.
        const std::string source = "[\xc3\xa9\xe4\xb8\xad]";
        const TokenList tokens{{"unicode", 0, {1, 6, true}, {{1, 3, true}, {3, 6, true}}}};
        auto p = TokenOffsetProjection::project(source, tokens);
        assert(p && p->gaps().size() == 2);
        assert(p->capture_text(0, 1) == "\xc3\xa9");
        assert(p->capture_text(0, 2) == "\xe4\xb8\xad");
        assert(!p->text({2, 3}));
        auto bad = tokens;
        bad[0].groups[0].end = 2;
        auto invalid = TokenOffsetProjection::project(source, bad);
        assert(!invalid && invalid.error().code == TokenOffsetErrorCode::invalid_utf8_boundary);
        assert(invalid.error().capture_index == 1);
        auto malformed = TokenOffsetProjection::project(std::string_view("\xc0\xaf", 2), {});
        assert(!malformed && malformed.error().code == TokenOffsetErrorCode::invalid_utf8);
    }
    {
        const TokenList overlapping{
            {"a", 0, {0, 2, true}, {}}, {"b", 1, {1, 3, true}, {}}
        };
        auto p = TokenOffsetProjection::project("abc", overlapping);
        assert(!p && p.error().code == TokenOffsetErrorCode::unordered_tokens);
        auto empty = TokenOffsetProjection::project("abc", {});
        assert(empty && empty->gaps().size() == 1 && empty->text(empty->gaps()[0]) == "abc");
        const std::array patterns{TokenPattern{"word", "[a-z]+"}};
        auto compiled = RegexTokenizer::compile(patterns);
        assert(std::holds_alternative<RegexTokenizer>(compiled));
        auto failure = TokenOffsetProjection::tokenize(std::get<RegexTokenizer>(compiled), "!");
        assert(!failure && failure.error().code == TokenOffsetErrorCode::tokenize_error);
        assert(failure.error().tokenizer_error);
    }
}

int main() { test_core_regex_token_offset_projection(); }
