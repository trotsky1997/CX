#include "cxlint.hpp"

#include <cassert>
#include <cstddef>
#include <string_view>

using cx::lint::TokenKind;

namespace {

void expect(const cx::lint::Lexed& lexed, std::size_t index, TokenKind kind,
            std::size_t offset, std::string_view text) {
    assert(index < lexed.tokens.size());
    const auto& token = lexed.tokens[index];
    assert(token.kind == kind);
    assert(token.offset == offset);
    assert(token.text == text);
}

void test_offsets_and_whitespace() {
    constexpr std::string_view source = " \talpha\r\n  + 42";
    const auto out = cx::lint::lex(source);
    assert(!out.error);
    assert(out.tokens.size() == 3);
    expect(out, 0, TokenKind::identifier, 2, "alpha");
    expect(out, 1, TokenKind::punctuation, 11, "+");
    expect(out, 2, TokenKind::number, 13, "42");
}

void test_directives_and_continuations() {
    constexpr std::string_view source = "  #define VALUE(a) \\\n (a) + 1\nname\n#not-a-directive\n";
    const auto out = cx::lint::lex(source);
    assert(!out.error);
    assert(out.tokens.size() == 3);
    expect(out, 0, TokenKind::directive, 2, "#define VALUE(a) \\\n (a) + 1");
    expect(out, 1, TokenKind::identifier, source.find("name"), "name");
    expect(out, 2, TokenKind::directive, source.find("#not-a-directive"), "#not-a-directive");
}

void test_comments() {
    constexpr std::string_view source = "x // hi\\\ncontinued\ny /* block\ncomment */ z";
    const auto out = cx::lint::lex(source);
    assert(!out.error);
    assert(out.tokens.size() == 5);
    expect(out, 0, TokenKind::identifier, 0, "x");
    expect(out, 1, TokenKind::comment, 2, "// hi\\\ncontinued");
    expect(out, 2, TokenKind::identifier, source.find("y /*"), "y");
    expect(out, 3, TokenKind::comment, source.find("/*"), "/* block\ncomment */");
    expect(out, 4, TokenKind::identifier, source.rfind("z"), "z");
}

void test_literals() {
    constexpr std::string_view source = "\"a\\\"b\" u8'c' L\"wide\" R\"tag(raw\\ntext)tag\" u8R\"x(body)x\"";
    const auto out = cx::lint::lex(source);
    assert(!out.error);
    assert(out.tokens.size() == 5);
    expect(out, 0, TokenKind::literal, 0, "\"a\\\"b\"");
    expect(out, 1, TokenKind::literal, 7, "u8'c'");
    expect(out, 2, TokenKind::literal, source.find("L\""), "L\"wide\"");
    expect(out, 3, TokenKind::literal, source.find("R\"tag"), "R\"tag(raw\\ntext)tag\"");
    expect(out, 4, TokenKind::literal, source.find("u8R"), "u8R\"x(body)x\"");
}

void test_malformed() {
    const auto string_error = cx::lint::lex("ok \"bad\nnext");
    assert(string_error.error);
    assert(string_error.error->offset == 3);
    assert(string_error.error->rule == "lex.malformed-literal");

    const auto comment_error = cx::lint::lex("/* no close");
    assert(comment_error.error);
    assert(comment_error.error->offset == 0);
    assert(comment_error.error->rule == "lex.unterminated-comment");

    const auto raw_error = cx::lint::lex("R\"long-delimiter-name(over");
    assert(raw_error.error);
    assert(raw_error.error->offset == 0);
}

void test_utf8_numbers_and_operators() {
    constexpr std::string_view source = "na\xC3\xAFve 0x1.fp+2 1'000 <=> ->* >>= ## %:%:";
    const auto out = cx::lint::lex(source);
    assert(!out.error);
    assert(out.tokens.size() == 8);
    expect(out, 0, TokenKind::identifier, 0, "na\xC3\xAFve");
    expect(out, 1, TokenKind::number, source.find("0x1"), "0x1.fp+2");
    expect(out, 2, TokenKind::number, source.find("1'000"), "1'000");
    expect(out, 3, TokenKind::punctuation, source.find("<=>"), "<=>");
    expect(out, 4, TokenKind::punctuation, source.find("->*"), "->*");
    expect(out, 5, TokenKind::punctuation, source.find(">>="), ">>=");
    expect(out, 6, TokenKind::punctuation, source.find("##"), "##");
    expect(out, 7, TokenKind::punctuation, source.find("%:%:"), "%:%:");
}

void test_delimiters_in_ordinary_source() {
    constexpr std::string_view source = "int n = 2; f(n, 3);";
    const auto out = cx::lint::lex(source);
    assert(!out.error && out.tokens.size() == 12);
    expect(out, 2, TokenKind::punctuation, source.find('='), "=");
    expect(out, 4, TokenKind::punctuation, source.find(';'), ";");
    expect(out, 8, TokenKind::punctuation, source.find(','), ",");
}

} // namespace

int main() {
    test_offsets_and_whitespace();
    test_directives_and_continuations();
    test_comments();
    test_literals();
    test_malformed();
    test_utf8_numbers_and_operators();
    test_delimiters_in_ordinary_source();
}
